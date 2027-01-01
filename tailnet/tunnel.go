// SPDX-License-Identifier: GPL-3.0-only

//go:build tailnet

package main

import (
	"context"
	"net/netip"
	"os/exec"
	"slices"
	"sort"
	"strings"
	"sync"
	"time"

	"github.com/tailscale/wireguard-go/tun"
	"tailscale.com/client/local"
	"tailscale.com/ipn"
	"tailscale.com/ipn/ipnstate"
	"tailscale.com/net/tsaddr"
	"tailscale.com/tsconst"
	"tailscale.com/tsnet"
)

const (
	ifName = "mesh0"
	// Tailscale's own, for what any way between two devices carries
	mtu    = 1280
	answer = 2 * time.Second
	// To tell the server that this device leaves, from a start of the library
	// a moment before too. ZyperOS waits longer (src/meshd.c, LEAVE_MS).
	leave = 20 * time.Second
)

// tunnel is Tailscale's library on a network interface of ours. It carries
// the player's devices only: each has a route of its own, and the default
// route, the name server and the firewall stay as they are, which is why no
// router of the library's is in the build.
type tunnel struct {
	dir, name string
	news      chan<- struct{}
	open      func() (tun.Device, error)
	ip        func(args ...string) bool

	srv    *tsnet.Server
	lc     *local.Client
	cancel context.CancelFunc
	addr   netip.Addr
	ways   []string // the devices' addresses that go to the interface

	mu      sync.Mutex
	link    string
	refused bool
	no      bool // the same with no key
	joined  bool // a sign-in is done since the start
}

func openTun() (tun.Device, error) { return tun.CreateTUN(ifName, mtu) }

func ip(args ...string) bool { return exec.Command("ip", args...).Run() == nil }

func (t *tunnel) Start(server, key string) error {
	t.Close()
	t.mu.Lock()
	t.link, t.refused, t.no, t.joined = "", false, false, false
	t.mu.Unlock()
	dev, err := t.open()
	if err != nil {
		return err
	}
	quiet := func(string, ...any) {} // its lines have names and addresses
	srv := &tsnet.Server{Dir: t.dir, Hostname: t.name, Tun: dev, ControlURL: server, AuthKey: key, Logf: quiet, UserLogf: quiet}
	if err := srv.Start(); err != nil {
		if dev != nil {
			_ = dev.Close()
		}
		return err
	}
	lc, err := srv.LocalClient()
	if err != nil {
		_ = srv.Close()
		return err
	}
	ctx, cancel := context.WithCancel(context.Background())
	t.srv, t.lc, t.cancel = srv, lc, cancel
	go t.listen(ctx, lc, key != "")
	return nil
}

func (t *tunnel) listen(ctx context.Context, lc *local.Client, key bool) {
	// The library closes a watch that fell behind
	for ctx.Err() == nil {
		t.watch(ctx, lc, key)
		select {
		case <-ctx.Done():
		case <-time.After(time.Second):
		}
	}
}

func (t *tunnel) watch(ctx context.Context, lc *local.Client, key bool) {
	w, err := lc.WatchIPNBus(ctx, ipn.NotifyInitialState|ipn.NotifyPeerChanges|ipn.NotifyNoNetMap)
	if err != nil {
		return
	}
	defer w.Close()
	for {
		n, err := w.Next()
		if err != nil {
			return
		}
		t.mu.Lock()
		if ctx.Err() != nil {
			// A start since has its own
			t.mu.Unlock()
			return
		}
		if n.LoginFinished != nil || n.State != nil && *n.State == ipn.Running {
			t.joined, t.no = true, false
		}
		if n.BrowseToURL != nil {
			t.link, t.no = *n.BrowseToURL, false
		}
		if n.ErrMessage != nil && refusal(*n.ErrMessage, t.joined) {
			t.refused, t.no = key, !key
		}
		t.mu.Unlock()
		select {
		case t.news <- struct{}{}:
		default:
		}
	}
}

func (t *tunnel) Look() look {
	ctx, cancel := context.WithTimeout(context.Background(), answer)
	defer cancel()
	t.mu.Lock()
	l := look{Link: t.link, Refused: t.refused, No: t.no, Through: t.joined}
	t.mu.Unlock()
	if h, ok := t.srv.Sys().HealthTracker.GetOK(); ok {
		_, l.Removed = h.CurrentState().Warnings[tsconst.HealthWarnableNodeRemoved]
	}
	st, err := t.lc.Status(ctx)
	if err != nil {
		return l
	}
	l.State = st.BackendState
	if st.Self != nil {
		l.Me = me{Name: name(st.Self), Addr: address(st.Self)}
		l.Silent = !st.Self.Online
	}
	if st.CurrentTailnet != nil {
		l.Account = st.CurrentTailnet.Name
		l.Net = st.CurrentTailnet.MagicDNSSuffix
	}
	var ways []string
	for _, p := range st.Peer {
		if address(p) == "" || rented(p) {
			continue
		}
		// One this device is shared with is not the player's, but is answered
		ways = append(ways, address(p))
		if p.ShareeNode {
			continue
		}
		d := device{Name: name(p), Addr: address(p), OS: strings.ToLower(p.OS), Online: p.Online}
		if n := network(p); !strings.EqualFold(n, l.Net) {
			d.Net = n // shared from another network, where it has its name
		}
		if !p.Online && !p.LastSeen.IsZero() {
			d.Seen = p.LastSeen.Unix()
		}
		l.Devices = append(l.Devices, d)
	}
	sort.Slice(l.Devices, func(i, j int) bool {
		a, b := l.Devices[i], l.Devices[j]
		return a.Name < b.Name || a.Name == b.Name && a.Addr < b.Addr
	})
	l.NoWay = l.State == "Running" && t.srv.Tun != nil && !t.carry(l.Me.Addr, ways)
	return l
}

// carry gives the interface this device's address, once, and each other
// device's address its way there. Not the whole range they are from: a
// network's name server or gateway may be in it too.
func (t *tunnel) carry(addr string, devices []string) bool {
	a, err := netip.ParseAddr(addr)
	if err != nil {
		return false
	}
	if a != t.addr {
		if t.addr.IsValid() {
			t.ip("addr", "flush", "dev", ifName) // its routes go too
		}
		t.addr, t.ways = netip.Addr{}, nil
		if !t.ip("addr", "add", addr+"/32", "dev", ifName) || !t.ip("link", "set", ifName, "up") {
			return false
		}
		t.addr = a
	}
	t.ways = slices.DeleteFunc(t.ways, func(d string) bool {
		gone := !slices.Contains(devices, d)
		if gone {
			t.ip("route", "del", d+"/32", "dev", ifName)
		}
		return gone
	})
	for _, d := range devices {
		if slices.Contains(t.ways, d) {
			continue
		}
		if !t.ip("route", "replace", d+"/32", "dev", ifName) {
			return false
		}
		t.ways = append(t.ways, d)
	}
	return true
}

func (t *tunnel) Login() {
	ctx, cancel := context.WithTimeout(context.Background(), answer)
	defer cancel()
	_ = t.lc.StartLoginInteractive(ctx)
}

func (t *tunnel) Logout() {
	ctx, cancel := context.WithTimeout(context.Background(), leave)
	defer cancel()
	_ = t.lc.Logout(ctx)
}

func (t *tunnel) Close() {
	if t.srv == nil {
		return
	}
	t.cancel()
	_ = t.srv.Close()
	t.srv, t.lc, t.addr, t.ways = nil, nil, netip.Addr{}, nil
}

// address is the device's on the network. It becomes a route, so a server that
// answers with any other must not take what is the Wi-Fi's.
func address(p *ipnstate.PeerStatus) string {
	for _, a := range p.TailscaleIPs {
		if tsaddr.CGNATRange().Contains(a) {
			return a.String()
		}
	}
	return ""
}

// rented is whether it is one of the hundreds of Mullvad's servers that a
// network with that add-on has among its devices: ways to the internet, which
// this handheld does not take. Tailscale's own list leaves them out too.
func rented(p *ipnstate.PeerStatus) bool {
	return p.ExitNodeOption && strings.HasSuffix(p.DNSName, ".mullvad.ts.net.")
}

// network is what follows the device's own in its DNS name: another network's
// for one that is shared from there, whose first part can be the same as that
// of a device of the player's
func network(p *ipnstate.PeerStatus) string {
	_, n, _ := strings.Cut(p.DNSName, ".")
	return strings.TrimSuffix(n, ".")
}

// name is the device's on the network, the first part of its DNS name, which
// the player can change, or what it calls itself
func name(p *ipnstate.PeerStatus) string {
	if n, _, _ := strings.Cut(p.DNSName, "."); n != "" {
		return n
	}
	return p.HostName
}

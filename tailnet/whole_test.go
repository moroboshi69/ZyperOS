// SPDX-License-Identifier: GPL-3.0-only

//go:build tailnet

package main

import (
	"errors"
	"net"
	"net/http"
	"net/http/httptest"
	"net/netip"
	"os"
	"slices"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"encoding/json"

	"github.com/tailscale/wireguard-go/tun"
	"tailscale.com/ipn/ipnstate"
	"tailscale.com/net/tstun"
	"tailscale.com/tstest/integration"
	"tailscale.com/tstest/integration/testcontrol"
	"tailscale.com/types/logger"
)

// The program and Tailscale's library against Tailscale's own test server,
// with no interface of the system's (a computer's test needs no root).

type whole struct {
	t    *testing.T
	c    *testcontrol.Server
	conn net.Conn
	in   *json.Decoder
	over chan bool
}

// cuts is the server's listener, and can end every connection it took. The
// library's own becomes another protocol's, which httptest no longer closes.
type cuts struct {
	net.Listener
	mu  sync.Mutex
	all []net.Conn
}

func (l *cuts) Accept() (net.Conn, error) {
	c, err := l.Listener.Accept()
	if err == nil {
		l.mu.Lock()
		l.all = append(l.all, c)
		l.mu.Unlock()
	}
	return c, err
}

func (l *cuts) cut() {
	l.mu.Lock()
	defer l.mu.Unlock()
	for _, c := range l.all {
		_ = c.Close()
	}
	l.all = nil
}

func control(t *testing.T, key string) *testcontrol.Server {
	c := &testcontrol.Server{DERPMap: integration.RunDERPAndSTUN(t, logger.Discard, "127.0.0.1"),
		RequireAuth: key == "", RequireAuthKey: key, AllNodesSameUser: true, MagicDNSDomain: "t.net", Logf: logger.Discard}
	c.HTTPTestServer = httptest.NewUnstartedServer(c)
	c.HTTPTestServer.Listener = &cuts{Listener: c.HTTPTestServer.Listener}
	c.HTTPTestServer.Start()
	t.Cleanup(c.HTTPTestServer.Close)
	return c
}

func begin(t *testing.T, c *testcontrol.Server, dir, name string) *whole {
	return beginOn(t, c, dir, name, ip, func() (tun.Device, error) { return nil, nil })
}

func beginOn(t *testing.T, c *testcontrol.Server, dir, name string, ip func(...string) bool, open func() (tun.Device, error)) *whole {
	here, there := net.Pipe()
	news := make(chan struct{}, 1)
	w := &whole{t: t, c: c, conn: here, in: json.NewDecoder(here), over: make(chan bool)}
	tn := &tunnel{dir: dir, name: name, news: news, ip: ip, open: open}
	go func() { run(there, dir, tn, news); close(w.over) }()
	t.Cleanup(func() { here.Close(); w.end() })
	return w
}

func (w *whole) end() {
	select {
	case <-w.over:
	case <-time.After(15 * time.Second):
		w.t.Error("it does not end")
	}
}

func (w *whole) say(s string) { _, _ = w.conn.Write([]byte(s + "\n")) }

func (w *whole) until(what string, ok func(status) bool) status {
	w.t.Helper()
	var last status
	_ = w.conn.SetReadDeadline(time.Now().Add(30 * time.Second))
	for {
		var s status
		if err := w.in.Decode(&s); err != nil {
			w.t.Fatalf("%s: %v, last %+v", what, err, last)
		}
		if last = s; ok(s) {
			return s
		}
	}
}

func is(st state) func(status) bool { return func(s status) bool { return s.State == st } }

// expiry is when the sign-in of the devices named pixel-2 runs out
func expiry(c *testcontrol.Server, at time.Time) {
	for _, n := range c.AllNodes() {
		if strings.HasPrefix(n.Name, "pixel-2.") {
			n.KeyExpiry = at
			c.UpdateNode(n)
		}
	}
}

func (w *whole) phone() {
	w.t.Helper()
	w.say(`{"do":"link","server":"` + w.c.BaseURL() + `"}`)
	s := w.until("a link", is(link))
	// a new sign-in is a new time, which this server copies from the last
	expiry(w.c, time.Time{})
	if !strings.HasPrefix(s.Link, w.c.BaseURL()+"/auth/") || !w.c.CompleteAuth(s.Link) {
		w.t.Fatal(s.Link)
	}
}

// The network's own name server or gateway may be in the range the devices'
// addresses are from
func TestOnlyTheDevicesGoThroughTheTunnel(t *testing.T) {
	var said []string
	broken := false
	tn := &tunnel{ip: func(args ...string) bool {
		said = append(said, strings.Join(args, " "))
		return !broken
	}}
	want := func(what string, lines ...string) {
		t.Helper()
		slices.Sort(said)
		if !slices.Equal(said, lines) {
			t.Fatalf("%s: %q", what, said)
		}
		said = nil
	}
	if !tn.carry("100.64.0.2", []string{"100.64.0.7", "100.64.0.8"}) {
		t.Fatal("not carried")
	}
	want("the first time", "addr add 100.64.0.2/32 dev mesh0", "link set mesh0 up",
		"route replace 100.64.0.7/32 dev mesh0", "route replace 100.64.0.8/32 dev mesh0")
	tn.carry("100.64.0.2", []string{"100.64.0.7", "100.64.0.8"})
	want("the same again")
	tn.carry("100.64.0.2", []string{"100.64.0.8", "100.64.0.9"})
	want("one gone and one new", "route del 100.64.0.7/32 dev mesh0", "route replace 100.64.0.9/32 dev mesh0")
	tn.carry("100.64.0.3", []string{"100.64.0.8"})
	want("another address: the system took the old one's ways with it", "addr add 100.64.0.3/32 dev mesh0",
		"addr flush dev mesh0", "link set mesh0 up", "route replace 100.64.0.8/32 dev mesh0")
	broken = true
	if tn.carry("100.64.0.3", []string{"100.64.0.8", "100.64.0.9"}) {
		t.Fatal("a device with no way to it is said to be carried")
	}
	broken, said = false, nil
	tn.carry("100.64.0.3", []string{"100.64.0.8", "100.64.0.9"})
	want("tried again", "route replace 100.64.0.9/32 dev mesh0")
}

// The server's answer names what goes into the tunnel
func TestAnAddressOutsideTheRangeGoesNowhere(t *testing.T) {
	for in, want := range map[string]string{
		"100.64.0.1": "100.64.0.1", "100.127.255.254": "100.127.255.254",
		"192.168.1.1": "", "1.1.1.1": "", "100.63.255.255": "", "100.128.0.0": "", "fd7a:115c:a1e0::1": "",
	} {
		if got := address(&ipnstate.PeerStatus{TailscaleIPs: []netip.Addr{netip.MustParseAddr(in)}}); got != want {
			t.Errorf("%s: %q", in, got)
		}
	}
}

func TestLinkRestartEndAndSignOut(t *testing.T) {
	t.Parallel()
	c := control(t, "")
	other := begin(t, c, t.TempDir(), "den-pc")
	other.phone()
	other.until("the other one up", is(up))

	dir := t.TempDir()
	w := begin(t, c, dir, "pixel-2")
	w.phone()
	s := w.until("up, with the other device", func(s status) bool { return s.State == up && len(s.Devices) == 1 })
	if s.Me.Name != "pixel-2" || !strings.HasPrefix(s.Me.Addr, "100.") || s.Devices[0].Name != "den-pc" || s.Net != "t.net" || s.Devices[0].Net != "" {
		t.Fatalf("%+v", s)
	}
	w.conn.Close()
	w.end()

	w = begin(t, c, dir, "pixel-2")
	if again := w.until("up by itself", is(up)); again.Me != s.Me {
		t.Fatalf("%+v, was %+v", again.Me, s.Me)
	}
	expiry(c, time.Now().Add(-time.Minute))
	w.until("ended", is(ended))
	w.say(`{"do":"link","server":"` + c.BaseURL() + `"}`)
	w.until("a link nobody uses", is(link))
	w.say(`{"do":"cancel"}`)
	w.until("ended as before", is(ended))
	w.phone()
	w.until("up again", is(up))
	w.say(`{"do":"signout"}`)
	w.until("signed out", is(needToken))
	w.end()
	if files, _ := os.ReadDir(dir); len(files) != 0 {
		t.Fatal(files)
	}
}

func TestAKeyRefusedAndOneTaken(t *testing.T) {
	t.Parallel()
	c := control(t, keyForm+"good")
	w := begin(t, c, t.TempDir(), "pixel-2")
	w.say(`{"do":"token","token":"` + keyForm + `bad","server":"` + c.BaseURL() + `"}`)
	w.until("refused", func(s status) bool { return s.State == needToken && s.Why == whyToken })
	w.say(`{"do":"token","token":"` + keyForm + `good","server":"` + c.BaseURL() + `"}`)
	w.until("up", is(up))
}

// The server says no to a sign-in by link
func TestALinkRefused(t *testing.T) {
	t.Parallel()
	w := begin(t, control(t, keyForm+"good"), t.TempDir(), "pixel-2")
	w.say(`{"do":"link","server":"` + w.c.BaseURL() + `"}`)
	w.until("refused", func(s status) bool { return s.State == failed && s.Why == whyService })
}

// Taken off the network on another device, while it is connected and while it
// is not
func TestRemovedElsewhere(t *testing.T) {
	t.Parallel()
	removed := func(s status) bool { return s.State == needToken && s.Why == whyRemoved }
	var gone atomic.Bool
	c := control(t, "")
	c.MaybeRejectRequest = func(r *http.Request) (int, string, string) {
		if gone.Load() && strings.HasSuffix(r.URL.Path, "/machine/map") {
			return http.StatusNotFound, "", "node not found"
		}
		return 0, "", ""
	}
	dir := t.TempDir()
	w := begin(t, c, dir, "pixel-2")
	w.phone()
	w.until("up", is(up))
	gone.Store(true)
	c.HTTPTestServer.Listener.(*cuts).cut()
	w.until("removed while connected", removed)
	w.conn.Close()
	w.end()

	w = begin(t, c, dir, "pixel-2")
	w.until("removed while it was off", removed)
}

func TestSignOutWithNoInterface(t *testing.T) {
	t.Parallel()
	w := beginOn(t, nil, t.TempDir(), "pixel-2", ip, func() (tun.Device, error) { return nil, errors.New("no tun") })
	w.say(`{"do":"link","server":"http://127.0.0.1:9"}`)
	w.until("failed", func(s status) bool { return s.State == failed && s.Why == whyTunnel })
	w.say(`{"do":"signout"}`)
	w.until("signed out", is(needToken))
	w.end()
}

// The system takes no address for the interface
func TestSignedInWithNoWayIntoTheNetwork(t *testing.T) {
	t.Parallel()
	c := control(t, "")
	w := beginOn(t, c, t.TempDir(), "pixel-2", func(...string) bool { return false }, func() (tun.Device, error) { return tstun.NewFake(), nil })
	w.phone()
	w.until("failed", func(s status) bool { return s.State == failed && s.Why == whyTunnel })
}

func TestTheServersOfMullvadAreNoDevices(t *testing.T) {
	for _, c := range []struct {
		name string
		exit bool
		want bool
	}{
		{"se-sto-wg-001.mullvad.ts.net.", true, true},
		{"home.tail1a2b.ts.net.", true, false},
		{"mullvad.tail1a2b.ts.net.", false, false},
	} {
		if rented(&ipnstate.PeerStatus{DNSName: c.name, ExitNodeOption: c.exit}) != c.want {
			t.Error(c)
		}
	}
}

// Two devices can have the same first part, one of them of another network
func TestTheNetworkOfAName(t *testing.T) {
	for in, want := range map[string]string{
		"nas.tail1a2b.ts.net.": "tail1a2b.ts.net", "nas.tail9.ts.net": "tail9.ts.net", "nas.": "", "nas": "", "": "",
	} {
		if got := network(&ipnstate.PeerStatus{DNSName: in}); got != want {
			t.Errorf("%q: %q", in, got)
		}
	}
}

func TestNoAnswer(t *testing.T) {
	t.Parallel()
	w := begin(t, nil, t.TempDir(), "pixel-2")
	w.say(`{"do":"link","server":"http://127.0.0.1:9"}`)
	w.until("offline", func(s status) bool { return s.State == joining && s.Why == whyOffline })
}

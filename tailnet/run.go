// SPDX-License-Identifier: GPL-3.0-only

package main

import (
	"bufio"
	"bytes"
	"errors"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"syscall"
	"time"
)

// What Tailscale's library says of itself, and nothing it decides here
type look struct {
	State   string // ipn.State's name
	Link    string // where a phone signs in
	Refused bool   // the auth key was
	No      bool   // the server's answer to a sign-in with none
	Removed bool   // this device is no longer on the player's network
	Through bool   // a sign-in is done, though the library may not run yet
	NoWay   bool   // it runs, and the system took no address or way of it
	Silent  bool   // it runs, and the server is not heard
	Account string // whose network it is, as the service names it
	Net     string // what its devices' names end in
	Me      me
	Devices []device
}

// The library (tunnel.go)
type backend interface {
	// Start joins with what is on the card, an auth key if there is one, at
	// the player's own server if there is one. Again, it starts over.
	Start(server, key string) error
	Look() look
	// Login asks for a link
	Login()
	// Logout takes this device off the network
	Logout()
	Close()
}

const (
	// With no answer for this long, the page says so
	silent = 20 * time.Second
	// Who is online comes by itself; when each was last seen does not
	tick = 60 * time.Second
	// ZyperOS keeps no more (src/meshline.h, MESH_DEVICES)
	maxDevices = 64

	// More than a sign-in writes
	signInRoom = 256 << 10

	// In the service's folder: that the player is signed in, which ZyperOS
	// reads too, and their own server
	signedFile = "signed-in"
	serverFile = "server"
)

type session struct {
	b       backend
	dir     string
	server  string
	key     string // an auth key, until it has done its work
	signed  bool   // it has been on the network, with what is on the card
	asked   bool   // the player signs in now
	linked  bool   // and a link was asked for
	started bool
	stopped bool // the player stopped a new sign-in, and the one before had ended
	since   time.Time
	heard   time.Time // the server last was, while it runs
	broken  bool
	lost    bool // their own server's address cannot be read
	refused bool
	done    bool
	room    func(dir string) error
	waits   cmd // a sign-in there was no room for: nothing of it has begun
	noRoom  why // and why not
}

func newSession(b backend, dir string) *session {
	_, err := os.Stat(filepath.Join(dir, signedFile))
	s := &session{b: b, dir: dir, signed: err == nil, room: hasRoom}
	s.readServer()
	return s
}

// readServer reads the player's own server. One that cannot be read, or is
// empty, is lost: without it a start would ask Tailscale's.
func (s *session) readServer() {
	b, err := os.ReadFile(filepath.Join(s.dir, serverFile))
	s.server = string(b)
	s.lost = err == nil && len(b) == 0 || err != nil && !errors.Is(err, fs.ErrNotExist)
}

// hasRoom writes as much as a sign-in may, and takes it away again. The
// library says nothing when its own write fails: the new sign-in would be up,
// and gone at the next start.
func hasRoom(dir string) error {
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return err
	}
	f, err := os.CreateTemp(dir, "room")
	if err != nil {
		return err
	}
	_, err = f.Write(make([]byte, signInRoom))
	return errors.Join(err, f.Sync(), f.Close(), os.Remove(f.Name()))
}

// keep writes a file whole or not at all, and not again when it is the same:
// a start with the power cut in the middle leaves the one before
func keep(path string, b []byte) error {
	if was, err := os.ReadFile(path); err == nil && bytes.Equal(was, b) {
		return nil
	}
	f, err := os.OpenFile(path+".new", os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0o600)
	if err != nil {
		return err
	}
	_, err = f.Write(b)
	err = errors.Join(err, f.Sync(), f.Close())
	if err == nil {
		err = os.Rename(path+".new", path)
	}
	// Its name too: ZyperOS takes a sign-in with no signed-in for one that was
	// cut, and clears it
	if d, e := os.Open(filepath.Dir(path)); e == nil {
		_ = d.Sync()
		_ = d.Close()
	}
	return err
}

func (s *session) begin(now time.Time) {
	if s.signed {
		s.start("", now)
	}
}

func (s *session) start(key string, now time.Time) {
	s.since = now
	s.refused, s.stopped = false, false
	s.started, s.key = true, key
	// Its server first: without it the next start asks Tailscale's. The
	// folder went with the last sign-out.
	err := os.MkdirAll(s.dir, 0o700)
	if s.lost {
		s.readServer()
	}
	if err == nil && s.server != "" {
		err = keep(filepath.Join(s.dir, serverFile), []byte(s.server))
	}
	s.broken = err != nil || s.lost || s.b.Start(s.server, key) != nil
}

func (s *session) do(c cmd, now time.Time) {
	switch c.Do {
	case "link", "token":
		// Before anything of the sign-in there is goes
		s.waits, s.noRoom = cmd{}, ""
		if err := s.room(s.dir); err != nil {
			// One still open is not wanted either: its link would go on
			// behind the page
			s.halt(now)
			s.waits, s.noRoom = c, whyTunnel
			if errors.Is(err, syscall.ENOSPC) {
				s.noRoom = whyCard
			}
			break
		}
		if s.server != c.Server || s.lost {
			// Another server knows nothing of this device's key
			s.forget()
		}
		s.server = c.Server
		s.asked, s.linked = true, false
		s.start(c.Token, now)
	case "cancel":
		s.waits, s.noRoom = cmd{}, ""
		s.halt(now)
	case "refresh":
		if s.noRoom != "" {
			s.do(s.waits, now)
		} else if s.broken || s.started && s.b.Look().No {
			s.start(s.key, now)
		}
	case "signout":
		if s.stopped {
			// Only the library can take it off the player's network
			s.start("", now)
		}
		if s.started && !s.broken {
			s.b.Logout()
		}
		s.forget()
		s.done = true
	case "quit":
		if s.started {
			s.b.Close()
		}
		s.done = true
	}
}

// halt stops a sign-in the player no longer waits for. Closed, so that a phone
// that goes on with the link after all signs nothing in. One that was through
// before the stop has.
func (s *session) halt(now time.Time) {
	if s.look(now); !s.asked {
		return
	}
	if s.started && !s.broken && s.b.Look().Through {
		s.in()
		return
	}
	if s.asked = false; !s.signed {
		s.forget()
		return
	}
	s.b.Close()
	s.started, s.stopped = false, true
}

// forget leaves nothing of the sign-in on the card
func (s *session) forget() {
	if s.started {
		s.b.Close()
	}
	s.started, s.stopped, s.signed, s.lost, s.server, s.key = false, false, false, false, "", ""
	files, _ := os.ReadDir(s.dir)
	for _, f := range files {
		_ = os.RemoveAll(filepath.Join(s.dir, f.Name()))
	}
}

func (s *session) status(now time.Time) status {
	st := s.look(now)
	st.Server = s.server
	return st
}

func (s *session) look(now time.Time) status {
	if s.noRoom != "" && !s.done {
		return status{State: failed, Why: s.noRoom}
	}
	if s.stopped && !s.done {
		return status{State: ended}
	}
	if !s.started || s.done {
		return status{State: needToken}
	}
	if s.broken {
		return status{State: failed, Why: whyTunnel}
	}
	l := s.b.Look()
	st := status{State: joining, Account: l.Account, Net: l.Net, Me: l.Me, Devices: few(l.Devices)}
	if l.State != "Running" || !l.Silent {
		s.heard = now
	}
	if l.Refused {
		s.refused, s.key = true, ""
	}
	switch {
	case s.refused:
		return status{State: needToken, Why: whyToken}
	case l.State == "Running" && l.NoWay:
		// Tried again at each look; the server is not what is silent
		s.in()
		if now.Sub(s.since) >= silent {
			st.State, st.Why = failed, whyTunnel
		}
	case l.State == "Running":
		s.in()
		st.State = up
		if now.Sub(s.heard) >= silent {
			// The devices on the same Wi-Fi still connect
			st.Why = whyOffline
		}
	case l.State == "NeedsLogin" && l.Removed && s.signed && !s.asked:
		return status{State: needToken, Why: whyRemoved}
	case l.No:
		return status{State: failed, Why: whyService}
	case l.State == "NeedsLogin" && s.signed && !s.asked:
		st.State = ended
	case l.State == "NeedsLogin" && l.Link != "":
		return status{State: link, Link: l.Link}
	case l.State == "NeedsLogin" && s.signed && !s.linked:
		// The library asks by itself only for a device that is new
		s.linked = true
		s.b.Login()
	case l.State == "NeedsMachineAuth":
		s.in()
		st.Why = whyApprove
	case now.Sub(s.since) >= silent:
		st.Why = whyOffline
	}
	if st.State == up {
		s.since = now
	}
	return st
}

// in is the sign-in done
func (s *session) in() {
	if !s.signed {
		s.signed = keep(filepath.Join(s.dir, signedFile), nil) == nil
	}
	s.asked, s.key = false, ""
}

// few is as many devices as ZyperOS shows, those online before the others,
// in the order they came
func few(all []device) []device {
	left := maxDevices
	if len(all) <= left {
		return all
	}
	keep := make([]bool, len(all))
	for _, online := range []bool{true, false} {
		for i, d := range all {
			if d.Online == online && left > 0 {
				keep[i] = true
				left--
			}
		}
	}
	var out []device
	for i, d := range all {
		if keep[i] {
			out = append(out, d)
		}
	}
	return out
}

// refusal is whether an error of the library's is the server's no to a
// sign-in: not one that comes after it was done, not the server's "later",
// which the library waits for itself, and not the library's own about this
// program
func refusal(say string, joined bool) bool {
	return !joined && !strings.Contains(say, "rate limited") && !strings.Contains(say, "consumer fell behind")
}

// run is the loop, until the player signs out or ZyperOS goes. news is the
// library's, for a new look at it.
func run(conn io.ReadWriter, dir string, b backend, news <-chan struct{}) {
	lines := make(chan string)
	go func() {
		in := bufio.NewScanner(conn)
		in.Buffer(make([]byte, 0, lineMax), 2*lineMax)
		for in.Scan() {
			lines <- in.Text()
		}
		close(lines)
	}()
	s := newSession(b, dir)
	s.begin(time.Now())
	said := ""
	for {
		st := s.status(time.Now())
		if line := st.line(); line != said {
			said = line
			_, _ = io.WriteString(conn, line+"\n")
		}
		if s.done {
			return
		}
		wait := tick
		if (st.State == joining || st.State == up && s.heard.Before(s.since)) && st.Why == "" || st.State == ended && time.Since(s.since) < silent {
			// In its first seconds the library does not say that this device
			// was removed
			wait = silent / 4
		}
		select {
		case line, ok := <-lines:
			if !ok {
				line = `{"do":"quit"}`
			}
			c := command(line)
			s.do(c, time.Now())
			if c.Do == "refresh" {
				// ZyperOS shows it joining since; the same as before is news
				said = ""
			}
		case <-news:
		case <-time.After(wait):
		}
	}
}

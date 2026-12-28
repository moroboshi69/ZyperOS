// SPDX-License-Identifier: GPL-3.0-only

package main

import (
	"encoding/json"
	"net/url"
	"strings"
)

// The lines between ZyperOS and this program, one JSON object a line, on the
// socket ZyperOS gave it: meshnet/proto.rs's, and a sign-in by link beside the
// one by token.

const lineMax = 4096

type cmd struct {
	Do string `json:"do"`
	// An auth key, for "token"
	Token string `json:"token"`
	// The player's own server (Headscale), for "token" and "link"; empty is
	// Tailscale's
	Server string `json:"server"`
}

// command reads a line; what is none is a cmd with no Do.
func command(line string) cmd {
	var c cmd
	if len(line) > lineMax || json.Unmarshal([]byte(line), &c) != nil {
		return cmd{}
	}
	switch c.Do {
	case "token":
		if c.Token == "" {
			return cmd{}
		}
	case "link", "cancel", "refresh", "network", "signout", "quit":
		c.Token = ""
	default:
		return cmd{}
	}
	if c.Server != "" && !isServer(c.Server) {
		return cmd{}
	}
	return c
}

func isServer(s string) bool {
	u, err := url.Parse(s)
	return err == nil && (u.Scheme == "https" || u.Scheme == "http") && u.Host != "" && u.User == nil
}

type state string

const (
	needToken state = "need_token" // signed out, or the auth key was refused
	link      state = "link"       // a phone signs in at Link
	joining   state = "joining"
	up        state = "up"
	ended     state = "ended" // the sign-in ran out: nothing connects until the next
	failed    state = "failed"
)

type why string

const (
	whyToken   why = "token"   // the auth key was refused
	whyOffline why = "offline" // no answer
	whyService why = "service" // it answered, and the answer was no
	whyRemoved why = "removed" // the player took this device off the network elsewhere
	whyApprove why = "approve" // the network's owner has to let this device in
	whyCard    why = "card"    // the card has no room for a new sign-in
	whyTunnel  why = "tunnel"  // the system gave no interface, or no way into it
)

type me struct {
	Name string `json:"name"`
	Addr string `json:"addr"`
}

type device struct {
	Name   string `json:"name"`
	Addr   string `json:"addr"`
	OS     string `json:"os"`
	Online bool   `json:"online"`
	Seen   int64  `json:"seen"`
	Net    string `json:"net,omitempty"` // the network its name is of, where that is another
}

type status struct {
	State   state    `json:"state"`
	Why     why      `json:"why"`
	Link    string   `json:"link,omitempty"`
	Server  string   `json:"server,omitempty"` // the player's own
	Account string   `json:"account,omitempty"`
	Net     string   `json:"net,omitempty"` // what its devices' names end in
	Me      me       `json:"self"`
	Devices []device `json:"devices"`
}

func (s status) line() string {
	if s.Devices == nil {
		s.Devices = []device{}
	}
	var b strings.Builder
	e := json.NewEncoder(&b)
	e.SetEscapeHTML(false) // a link's & as it is
	if e.Encode(s) != nil {
		return ""
	}
	return strings.TrimSuffix(b.String(), "\n")
}

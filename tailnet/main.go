// SPDX-License-Identifier: GPL-3.0-only

//go:build tailnet

// zyper-tailscale: Private Network's program for Tailscale (README.md).
package main

import (
	"flag"
	"io"
	"log"
	"net"
	"os"
)

func main() {
	socket := flag.String("socket", "", "where ZyperOS listens")
	dir := flag.String("dir", "", "the service's folder on the card")
	name := flag.String("name", "", "this handheld's name")
	flag.Parse()
	// ZyperOS's log is this program's stderr, and the library's own lines name
	// servers and devices
	log.SetOutput(io.Discard)

	conn, err := net.Dial("unix", *socket)
	if err != nil || *dir == "" {
		os.Exit(1)
	}
	news := make(chan struct{}, 1)
	run(conn, *dir, &tunnel{dir: *dir, name: *name, news: news, ip: ip, open: openTun}, news)
}

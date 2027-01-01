#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Every test of zyper-tailscale, inside a checkout of Tailscale's source at the
# version of plastron/buildroot/package/zyper-tailscale: ./test.sh DIR
here=$(cd "$(dirname "$0")" && pwd) || exit 1
[ -f "$1/tsnet/tsnet.go" ] || { echo "usage: ./test.sh TAILSCALE-SOURCE" >&2; exit 2; }
mkdir -p "$1/cmd/zyper-tailscale" && cp -R "$here"/*.go "$here/testdata" "$1/cmd/zyper-tailscale/" || exit 1
cd "$1" && exec go test -race -tags tailnet ./cmd/zyper-tailscale

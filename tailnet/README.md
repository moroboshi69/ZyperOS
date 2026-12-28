# zyper-tailscale

The program behind Private Network with Tailscale. It joins the handheld to the
player's own Tailscale network, or to one on a Headscale server of theirs, and
carries their devices on `mesh0`, with Tailscale's own library,
[tsnet](https://github.com/tailscale/tailscale/tree/main/tsnet) (BSD-3-Clause; this
program is GPL-3.0-only). ZyperOS starts it, talks to it on a Unix socket and stops
it while a game runs. It keeps no log, and Tailscale's own log upload is not in the
build.

| File | What |
|---|---|
| `lines.go` | The lines between ZyperOS and this program |
| `run.go` | What happens when |
| `tunnel.go`, `main.go` | Tailscale's library on an interface of ours, and the start |

`go test .` here runs the tests of the first two, on any computer. The image builds
the whole inside Tailscale's source
(`plastron/buildroot/package/zyper-tailscale`), and `./test.sh DIR` runs every test
in a checkout of that source, against Tailscale's own test server.

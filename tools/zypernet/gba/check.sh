#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Test the Linux ARM64 core on an ARM64 host or Docker with ARM64 emulation.
# Example: sh tools/zypernet/gba/check.sh path/to/core.so 16200
set -eu
root=$(CDPATH='' cd "$(dirname "$0")/../../.." && pwd)
probe="$root/tools/zypernet/gba"
vendor=${ZYPEROS_VENDOR:-$root/vendor}
core=${1:-"$vendor/cores/mgba_zypernet_libretro.so"}
frames=${2:-600}
case "$frames" in ''|*[!0-9]*) echo "Need a frame count" >&2; exit 1;; esac
[ -f "$core" ] || { echo "Missing $core" >&2; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/mgba-zypernet-test.XXXXXXXX")
on_exit() {
    exit_rc=$?
    rm -rf "$work"
    [ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
    exit "$exit_rc"
}
trap on_exit EXIT
trap 'exit 1' INT TERM HUP
for ext in gb gbc gba; do python3 "$probe/rom.py" "$work/link.$ext"; done
python3 "$probe/rom.py" "$work/fast.gbc" --fast
# The CMake libretro target records this SONAME. Stage exactly the
# candidate bytes with that name in the private, read-only test directory.
cp "$core" "$work/mgba_libretro.so"
cp "$root/diatom/src/libretro.h" "$probe/check.c" "$work/"
docker run --rm --platform linux/arm64 --network none --read-only --tmpfs /tmp:rw,exec,nosuid -v "$work:/probe:ro" \
    -w /tmp mgba-xbuild sh -ec '
    test "$(uname -m)" = aarch64
    gcc -O2 -std=c11 -Wall -Wextra -Werror -I/probe /probe/check.c \
        /probe/mgba_libretro.so -Wl,-rpath,/probe -o check
    for rom in link.gb link.gbc fast.gbc link.gba; do
        TZ=UTC0 timeout 60 ./check /probe/$rom 0 "$1" >host
        TZ=EST5 timeout 60 ./check /probe/$rom 1 "$1" >guest
        cmp host guest
        echo "$rom: $1 frames per seat, serial replies, both screens and audio, matching RAM"
    done
    sha256sum /probe/mgba_libretro.so
' sh "$frames"
DONE=1

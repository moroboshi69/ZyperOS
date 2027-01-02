#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Test the Linux ARM64 core on an ARM64 host or Docker with ARM64 emulation.
# Example: sh tools/zypernet/gba/check.sh path/to/core.so 20000
# A real game too, with the buttons that lead into its match (check.c, KEYS):
#   sh tools/zypernet/gba/check.sh core.so 20000 Skyland.gba tools/zypernet/gba/skyland.keys
set -eu
root=$(CDPATH='' cd "$(dirname "$0")/../../.." && pwd)
probe="$root/tools/zypernet/gba"
vendor=${ZYPEROS_VENDOR:-$root/vendor}
core=${1:-"$vendor/cores/mgba_zypernet_libretro.so"}
frames=${2:-600}
case "$frames" in ''|*[!0-9]*) echo "Need a frame count" >&2; exit 1;; esac
game=${3:-}
keys=${4:-}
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
python3 "$probe/rom.py" "$work/heavy.gba" --heavy
if [ -n "$game" ]; then
    cp "$game" "$work/game.gba"
    cp "$keys" "$work/keys"
fi
# The CMake libretro target records this SONAME. Stage exactly the
# candidate bytes with that name in the private, read-only test directory.
cp "$core" "$work/mgba_libretro.so"
cp "$root/diatom/src/libretro.h" "$probe/check.c" "$work/"
docker run --rm --platform linux/arm64 --network none --read-only --tmpfs /tmp:rw,exec,nosuid -v "$work:/probe:ro" \
    -w /tmp mgba-xbuild sh -ec '
    test "$(uname -m)" = aarch64
    gcc -O2 -std=c11 -Wall -Wextra -Werror -I/probe /probe/check.c \
        /probe/mgba_libretro.so -Wl,-rpath,/probe -lpthread -o check
    # The memory of both boards is one on both seats, with a picture or
    # without one, and however the threads get their time. A GB pair has one
    # thread, so it needs no other ways.
    for rom in link.gb link.gbc fast.gbc link.gba heavy.gba game.gba; do
        [ -f /probe/$rom ] || continue
        set -- "$1"
        [ $rom != game.gba ] || set -- "$1" /probe/keys
        ways="0:match 1:match 0:both"
        case $rom in *.gba) ways="0:match 1:noise 0:onecpu 1:onecpu 0:both";; esac
        for way in $ways; do
            TZ=EST5
            [ ${way%:*} = 1 ] || TZ=UTC0
            export TZ
            timeout 900 ./check /probe/$rom ${way%:*} "$1" ${way#*:} ${2:+"$2"} >log
            [ -f first ] || mv log first
            [ ! -f log ] || cmp first log
        done
        rm first
        echo "$rom: $1 frames, serial replies, pictures and audio, one memory in: $ways"
    done
    sha256sum /probe/mgba_libretro.so
' sh "$frames"
DONE=1

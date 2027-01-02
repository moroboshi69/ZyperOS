#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# sh match.sh DS.JS CORE.so [words...]: a native DS in an isolated container
# and the page's own worker, with a network between them (match.cjs). With no
# words, each console as the host at no delay, at a slow and uneven network,
# with more commands in a frame than any game sends, and with both consoles at
# unequal speeds and standing still now and then. Last, a player who pauses.
set -eu
here=$(CDPATH='' cd "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd "$here/../../../.." && pwd)
js=$1 core=$2
shift 2
work=$(mktemp -d "${TMPDIR:-/tmp}/ds-match.XXXXXXXX")
on_exit() {
    exit_rc=$?
    rm -rf "$work"
    [ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
    exit "$exit_rc"
}
trap on_exit EXIT
trap 'exit 1' INT TERM HUP
image=${ZYPERNET_DS_IMAGE:-zyperos-ubuntu-ci:e1f89d9ab0ee}
cp "$core" "$work/dsperate_libretro.so"
for n in 1 3 7; do
    python3 -B -c 'import sys; sys.path.insert(0, sys.argv[1]); import rom; sys.stdout.buffer.write(rom.match(int(sys.argv[2])))' \
        "$here/.." "$n" > "$work/match$n.nds"
done
docker run --pull=never --rm --network=none -v "$work:/probe" -v "$here/native.c:/src/native.c:ro" \
    -v "$root/diatom/src/libretro.h:/src/libretro.h:ro" "$image" \
    cc -O2 -Wall -Wextra -Werror -o /probe/host /src/native.c /probe/dsperate_libretro.so -pthread -Wl,-rpath,/probe
case_() {
    n=1
    for word; do case $word in commands=*) n=${word#*=};; esac; done
    node "$here/match.cjs" "$js" "docker run --pull=never --rm -i --network=none -e ZN_DS_FPS -e ZN_DS_STOP -v '$work:/probe:ro' '$image' /probe/host /probe/match$n.nds" "$@"
}
if [ $# != 0 ]; then
    case_ "$@"
else
    for host in native browser; do
        case_ host=$host
        case_ host=$host commands=7 frames=300
        case_ host=$host commands=3 delay=3 jitter=4 peak=60 frames=300
        case_ host=$host commands=3 fps=45,59.83 stop=40,30 every=40 frames=300
        case_ host=$host stop=2000,0 every=60 frames=150
    done
fi
DONE=1

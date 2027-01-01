#!/bin/sh
# A Game Boy or Game Boy Advance game's battery save across a resume, in a
# built mGBA core: tools/mgba-save-check.c loads the core as Diatom does and
# plays small games it writes itself (Game Boy with one bank, two banks and a
# clock, Game Boy Advance with SRAM, Flash and EEPROM). A resume whose save is the one
# on the card goes on in it; one with another leaves the card's as it is until
# the game has saved. mk/patches/mgba-same-save.patch is what the first needs.
#
#   sh mk/mgba-save-check.sh [core.so [other.so]]
#
# core.so is vendor/cores/mgba_libretro.so unless given. With other.so,
# another build of the core, states cross between the two, both ways.
#
# mk/build-mgba-bridge.sh runs it on the core it builds, before installing
# it. Compiled and run in the image that builds the core; the core is arm64,
# so on another machine it says that it did not run. A few seconds.
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
SO=${1:-$ROOT/vendor/cores/mgba_libretro.so}
OTHER=${2:-}

command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
[ -f "$SO" ] || { echo "no core at $SO" >&2; exit 1; }
docker image inspect mgba-xbuild >/dev/null 2>&1 ||
	docker build -q -f "$ROOT/mk/mgba-bridge.Dockerfile" -t mgba-xbuild "$ROOT/mk" >/dev/null

W=$(mktemp -d "${TMPDIR:-/tmp}/mgba-save.XXXXXX")
# Ends 1 unless it reached DONE=1, also where bash 3.2 ends 0 (tools/exit-trap-check.py)
on_exit() {
	exit_rc=$?
	rm -rf "$W"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap on_exit EXIT
cp "$SO" "$W/core.so"
[ -z "$OTHER" ] || cp "$OTHER" "$W/other.so"
docker run --rm --network none -v "$ROOT:/zy:ro" -v "$W:/w" mgba-xbuild sh -c '
[ "$(uname -m)" = aarch64 ] || { echo "mgba-save-check: NOT RUN, the core is arm64 and this is $(uname -m)"; exit 0; }
aarch64-linux-gnu-gcc -std=gnu11 -O1 -Wall -Wextra -Werror -I/zy/diatom/src \
	-o /w/check /zy/tools/mgba-save-check.c -ldl &&
/w/check /w/core.so $([ ! -f /w/other.so ] || echo /w/other.so)'
DONE=1

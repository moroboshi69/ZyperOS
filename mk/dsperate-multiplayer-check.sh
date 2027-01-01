#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The ordinary DS core must distinguish a local multiplayer lobby from
# powering up the radio, sending data and waiting without a connection.
# mk/build-dsperate.sh runs this check before installing the core.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SO=${1:-$ROOT/vendor/cores/dsperate_libretro.so}
IMAGE=dsperate-lr-cross
W=$(mktemp -d "${TMPDIR:-/tmp}/dsperate-multiplayer.XXXXXX")
on_exit() {
	exit_rc=$?
	rm -rf "$W"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap on_exit EXIT
cp "$SO" "$W/dsperate_libretro.so"
python3 -B "$ROOT/tools/zypernet/ds/rom.py" "$W/frame.nds"
python3 -B "$ROOT/tools/zypernet/ds/rom.py" "$W/assoc.nds" --associate
docker run --rm --platform linux/amd64 --network none -v "$ROOT:/src:ro" -v "$W:/w" $IMAGE \
	aarch64-linux-gnu-gcc -std=gnu11 -O1 -Wall -Wextra -Werror -I/src/diatom/src \
	-o /w/check /src/tools/dsperate-multiplayer-check.c -L/w -Wl,-rpath,/w -l:dsperate_libretro.so
docker run --rm --platform linux/arm64 --network none -v "$W:/w" ubuntu:24.04 \
	timeout 15 /w/check /w/frame.nds /w/assoc.nds
DONE=1

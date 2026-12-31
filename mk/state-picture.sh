#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The picture after a save state is loaded, for the shipped cores a program of
# ours can play: tools/state-picture.c on tools/state-picture-roms.py's.
#
#   sh mk/state-picture.sh               every core in the table, from vendor/
#   sh mk/state-picture.sh NAME [CORE.so]  one core, or a build of it
#
# The cores are the devices' (linux/arm64), so it runs in the image that builds
# the small ones (mk/flycast2021.Dockerfile), or in STATE_PICTURE_IMAGE: the
# buildbot's cores ask for a newer glibc than that image has, and plastron's
# build image has it.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
MAIN=$(git -C "$ROOT" worktree list --porcelain 2>/dev/null | sed -n '1s/^worktree //p')
VENDOR=${ZYPEROS_VENDOR:-${MAIN:-$ROOT}/vendor}
ONLY=${1:-}
IMAGE=${STATE_PICTURE_IMAGE:-plastron-builder}

# core | program | words for tools/state-picture.c
TABLE='genesis_plus_gx|scene.gg|
genesis_plus_gx|scene.sms|
genesis_plus_gx|scene.sms|genesis_plus_gx_system_hw=mark-III
genesis_plus_gx|tall.sms|
genesis_plus_gx|old.sms|
genesis_plus_gx|old.sg|
genesis_plus_gx|scroll.md|
picodrive|scroll.md|first
picodrive|scroll.32x|
picodrive|scene.sms|first
picodrive|scene.gg|first
fceumm|scroll.nes|
snes9x2010|scroll.sfc|
snes9x|scroll.sfc|
mgba|scroll.gb|
gambatte|scroll.gb|
mgba|scroll.gba|
gpsp|scroll.gba|
mednafen_pce_fast|scroll.pce|
mednafen_supergrafx|scroll.pce|
fake08|scroll.p8|'

command -v docker >/dev/null || { echo "skipped: no docker"; exit 0; }
docker image inspect "$IMAGE" >/dev/null 2>&1 || { echo "skipped: no image $IMAGE (make -C plastron builder)"; exit 0; }
W=$(mktemp -d "${TMPDIR:-/tmp}/state-picture.XXXXXX")
# Ends 1 unless it reached DONE=1, also where bash 3.2 ends 0 (tools/exit-trap-check.py)
on_exit() {
	exit_rc=$?
	rm -rf "$W"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap on_exit EXIT
python3 "$ROOT/tools/state-picture-roms.py" "$W/p"
echo "$TABLE" | while IFS='|' read -r core prog words; do
	[ -z "$ONLY" ] || [ "$ONLY" = "$core" ] || continue
	so=${2:-$VENDOR/cores/${core}_libretro.so}
	[ -f "$so" ] || { echo "missing: $core (no $so)"; continue; }
	[ -f "$W/${core}_libretro.so" ] || cp "$so" "$W/${core}_libretro.so"
	echo "/w/check /w/${core}_libretro.so /w/p/$prog $words || bad=1" >> "$W/run.sh"
done
[ -f "$W/run.sh" ] || { echo "skipped: none of the cores is in $VENDOR/cores"; DONE=1; exit 0; }
docker run --rm --init --platform linux/arm64 --network none --user 0 --cpus=2 --entrypoint sh \
	-v "$ROOT:/src:ro" -v "$W:/w" "$IMAGE" -c '
gcc -std=gnu11 -O1 -Wall -Wextra -Werror -I/src/diatom/src -o /w/check /src/tools/state-picture.c -ldl || exit 1
bad=0; . /w/run.sh; exit $bad'
DONE=1

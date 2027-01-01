#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# A built Genesis Plus GX Beehive core, loaded and run as Diatom runs it:
# tools/gx-beehive-check.c boots a Sega CD disc on boot ROMs it writes
# itself, and holds that
#
#   - the backup RAM cartridge set to Disabled, as src/coreopts.c sets it, is
#     no cartridge, and one asked for is there;
#   - a disc's save is PicoDrive's: a new one is the same 8 KB on both cores,
#     and one made on either is read, changed and written back by the other,
#     byte for byte;
#   - PicoDrive's save with its RAM cartridge on, 72 KB in the same file, is
#     all there after the pack was played: Diatom's own save code writes it;
#   - an option that starts the console again leaves the save there;
#   - a card's old scd_U.brm, _E and _J stay as they are, and none is made.
#
#   sh mk/genesis_plus_gx_beehive-check.sh [core.so] [picodrive.so]
#       defaults: genesis_plus_gx_beehive_libretro.so and
#       picodrive_libretro.so in the vendor folder's cores/
#
# mk/build-small-cores.sh runs it on the core it builds, before installing
# it. Without PicoDrive in the vendor folder (sh mk/fetch-vendor.sh fetches
# it) it fails: the save is held against PicoDrive's own. Compiled and run in
# the PlayStation core's image (mk/pcsx-rearmed.Dockerfile, linux/arm64): that
# PicoDrive wants glibc 2.33, and the image that builds this core has 2.31. A
# few seconds.
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
CORES=${ZYPEROS_VENDOR:-$ROOT/vendor}/cores
SO=${1:-$CORES/genesis_plus_gx_beehive_libretro.so}
PICO=${2:-$CORES/picodrive_libretro.so}
IMAGE=zyperos-pcsx-rearmed

command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
[ -f "$SO" ] || { echo "no core at $SO" >&2; exit 1; }
[ -f "$PICO" ] || { echo "no PicoDrive at $PICO: run sh mk/fetch-vendor.sh first" >&2; exit 1; }
docker image inspect $IMAGE >/dev/null 2>&1 ||
	docker build --platform linux/arm64 -q -f "$ROOT/mk/pcsx-rearmed.Dockerfile" -t $IMAGE "$ROOT/mk" >/dev/null

W=$(mktemp -d "${TMPDIR:-/tmp}/gx-check.XXXXXX")
# Ends 1 unless it reached DONE=1, also where bash 3.2 ends 0 (tools/exit-trap-check.py)
on_exit() {
	exit_rc=$?
	rm -rf "$W"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap on_exit EXIT
cp "$SO" "$W/core.so"
cp "$PICO" "$W/pico.so"
docker run --rm --platform linux/arm64 -v "$ROOT:/src:ro" -v "$W:/w" $IMAGE sh -c '
gcc-12 -std=gnu11 -O1 -Wall -Wextra -Werror -I/src/diatom/src \
	-I/src/diatom/include -I/src/diatom/vendor/lz4 \
	-o /w/check /src/tools/gx-beehive-check.c /src/diatom/src/gbclock.c \
	/src/diatom/src/statefile.c /src/diatom/vendor/lz4/lz4.c -ldl -lpthread || exit 1
r=0
run() { mkdir -p "$2/saves"; /w/check "$@" || r=1; }
same() { if cmp "$1" "$2"; then echo "  ok   $3"; else echo "  FAIL $3"; r=1; fi; }

run /w/core.so /w/none disabled
run /w/core.so /w/cart 4meg

# A card with the shared files of another system on it: noise, so that a core
# that reads one or writes one is seen
mkdir -p /w/a/saves /w/b/saves /w/old
for f in U E J; do head -c 8192 /dev/urandom > /w/old/scd_$f.brm; done
cp /w/old/* /w/a/saves/

# From the pack to the disc on PicoDrive, back, and back again
run /w/core.so /w/a save 0
cp /w/a/saves/disc.srm /w/first-pack.srm
run /w/pico.so /w/a save 1
run /w/core.so /w/a save 2 restart
run /w/pico.so /w/a save 4
# And from PicoDrive to the pack
run /w/pico.so /w/b save 0
cp /w/b/saves/disc.srm /w/first-pico.srm
run /w/core.so /w/b save 1
same /w/first-pack.srm /w/first-pico.srm "a new save is the same 8 KB on both cores"

# A 72 KB save as PicoDrive writes it with its RAM cartridge on, noise but for
# the game'\''s count and the cartridge'\''s first byte, played as a pack: each run
# holds the whole file to what it was. PicoDrive itself is not run with that
# cartridge: the stock core we ship then ends in the C library ("free():
# invalid size"), with no pack and no Beehive core there
mkdir -p /w/c/saves
head -c 73728 /dev/urandom > /w/c/saves/disc.srm
for at in 64 8192; do printf "\\000" | dd of=/w/c/saves/disc.srm bs=1 seek=$at conv=notrunc 2>/dev/null; done
run /w/core.so /w/c save 0
run /w/core.so /w/c save 1 restart

for f in U E J; do same /w/old/scd_$f.brm /w/a/saves/scd_$f.brm "the card'\''s old scd_$f.brm is as it was"; done
if [ "$(ls /w/b/saves)" = disc.srm ]; then echo "  ok   and a card without one has none made"
else echo "  FAIL files made:" $(ls /w/b/saves); r=1; fi
exit $r'
DONE=1

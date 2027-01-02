#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-vendor-cores: mk/scummvm-data.sh on a made-up core and data
# folder. Everything of the data reaches the payload but the two files that
# only ScummVM's OpenGL and SDL screens read, and a core that has one of those
# screens, or data that lacks one of the two files, stops it.
set -u
cd "$(dirname "$0")/.." || exit 1

D=build-native/scummvm-data
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }

rm -rf "$D"
mkdir -p "$D/data/extra" "$D/data/theme" || exit 1
for f in .pin extra/fonts-cjk.dat extra/fonts-imgui.dat extra/fonts.dat extra/sky.cpt \
	theme/gui-icons.dat theme/scummremastered.zip theme/shaders.dat; do echo "$f" > "$D/data/$f"; done
# A class's name as g++ leaves it in a stripped core
printf '\177ELF\0\00016LibretroGraphics\0\00023WindowedGraphicsManager\0' > "$D/core.so"
printf '\177ELF\0\00016LibretroGraphics\0N6OpenGL21OpenGLGraphicsManagerE\0' > "$D/gl.so"
printf '\177ELF\0\00016LibretroGraphics\0\00018SdlGraphicsManager\0' > "$D/sdl.so"
printf '\177ELF\0\0' > "$D/other.so"

if sh mk/scummvm-data.sh "$D/core.so" "$D/data" "$D/card" > "$D/out" 2>&1; then
	gone=$(diff -rq "$D/data" "$D/card" | sed 's/.*Only in //; s/: /\//' | LC_ALL=C sort | tr '\n' ' ')
	[ "$gone" = "$D/data/extra/fonts-imgui.dat $D/data/theme/shaders.dat " ] &&
		ok "the payload gets all of ScummVM's data but its debugger's fonts and its OpenGL shaders" ||
		bad "missing in the payload, or changed: $gone"
else
	bad "the data was not copied: $(cat "$D/out")"
fi
for so in gl sdl other; do
	rm -rf "$D/card"
	if sh mk/scummvm-data.sh "$D/$so.so" "$D/data" "$D/card" > "$D/out" 2>&1 || [ -e "$D/card" ]; then
		bad "$so.so: its data was copied"
	else
		ok "stopped: $(sed "s,$D/,," "$D/out")"
	fi
done
for f in .pin extra/fonts-imgui.dat theme/shaders.dat; do
	rm -rf "$D/card"
	mv "$D/data/$f" "$D/kept"
	if sh mk/scummvm-data.sh "$D/core.so" "$D/data" "$D/card" > "$D/out" 2>&1; then
		bad "data without $f was copied"
	else
		ok "stopped: $(sed "s,$D/,,g" "$D/out")"
	fi
	mv "$D/kept" "$D/data/$f"
done
grep -q 'mk/scummvm-data.sh" "$P/cores/scummvm_libretro.so" "$VENDOR_DIR/scummvm" "$P/scummvm"' mk/payload.sh &&
	ok "mk/payload.sh takes ScummVM's data from there" || bad "mk/payload.sh does not run mk/scummvm-data.sh"

[ "$fails" -eq 0 ] || { echo "scummvm-data-check: $fails failed"; exit 1; }

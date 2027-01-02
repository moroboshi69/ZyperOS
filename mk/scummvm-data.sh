#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# ScummVM's data files as a card gets them: what mk/build-scummvm.sh made,
# less two files that only its OpenGL and SDL screens read. Our core draws
# through neither (FORCE_OPENGLNONE, its own LibretroGraphics):
#
#   extra/fonts-imgui.dat   the fonts of ScummVM's debugger windows. They are
#                           drawn by the SDL screen alone (SdlGraphicsManager::
#                           setImGuiCallbacks; every other screen's is empty)
#   theme/shaders.dat       the OpenGL screen's shaders. The core says it has
#                           none (kFeatureShaders), so its options keep the
#                           button that lists them off
#
# 4.4 MiB of the packed image. ScummVM's own builds for a screen without
# OpenGL leave the shaders out too (backends/platform/atari/atari.mk).
#
#   sh mk/scummvm-data.sh CORE DATA DEST
#
# A core that has one of those screens reads them, so it stops the payload.
# tools/scummvm-data-check.sh checks it.
set -e
CORE=$1 DATA=$2 DEST=$3
[ -f "$DATA/.pin" ] || { echo "scummvm-data: scummvm's data is missing; run mk/build-scummvm.sh" >&2; exit 1; }
# A C++ class's name is in the file, in its type's
LC_ALL=C grep -aq LibretroGraphics "$CORE" ||
	{ echo "scummvm-data: no LibretroGraphics in $CORE: is it ScummVM's core?" >&2; exit 1; }
for screen in OpenGLGraphicsManager SdlGraphicsManager; do
	! LC_ALL=C grep -aq "$screen" "$CORE" ||
		{ echo "scummvm-data: $CORE has ScummVM's $screen, which reads files left out here" >&2; exit 1; }
done
for f in extra/fonts-imgui.dat theme/shaders.dat; do
	[ -f "$DATA/$f" ] || { echo "scummvm-data: no $f in $DATA: does this ScummVM keep it elsewhere?" >&2; exit 1; }
done
cp -R "$DATA" "$DEST"
rm "$DEST/extra/fonts-imgui.dat" "$DEST/theme/shaders.dat"

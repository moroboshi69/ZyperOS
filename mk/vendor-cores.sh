#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The cores a handheld's payload gets: every core in VENDOR/cores/, then the
# ones built for its CPU, VENDOR/cores-<ZYDEV_CPU>/ (config/device/DEVICE.mk),
# over them. A core is built for each CPU where that pays: the PSP's PPSSPP,
# tuned for the Cortex-A35, A53 or A55 it runs on, with Vulkan in the builds
# whose handhelds have it (mk/build-ppsspp.sh). Every other core is one build
# for all of them. Then the ones for this handheld alone, VENDOR/cores-DEVICE/:
# a core whose common build does not suit it (mk/build-yabasanshiro.sh,
# ONE_THREAD). Last, the cores config/device-cores gives to other handhelds
# are taken out.
#
#   sh mk/vendor-cores.sh DEVICE VENDOR DEST
#   sh mk/vendor-cores.sh --needs DEVICE    the cores its card must have: every
#                                           one config/systems.cfg names, less
#                                           the ones of other handhelds,
#                                           plus internal Multiplayer cores
#
# tools/vendor-cores-check.sh checks it.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
NEEDS=
if [ "$1" = --needs ]; then NEEDS=1; shift; fi
DEVICE=$1 VENDOR=$2 DEST=$3
DEVFILE=$ROOT/config/device/$DEVICE.mk
[ -f "$DEVFILE" ] || { echo "vendor-cores: unknown DEVICE $DEVICE (no config/device/$DEVICE.mk)" >&2; exit 1; }
CPU=$(sed -n 's/^ZYDEV_CPU = *//p' "$DEVFILE")
[ -n "$CPU" ] || { echo "vendor-cores: config/device/$DEVICE.mk names no ZYDEV_CPU" >&2; exit 1; }
LIST=$ROOT/config/device-cores
[ -f "$LIST" ] || { echo "vendor-cores: no config/device-cores" >&2; exit 1; }
# A handheld named there that is none would lose its core without a word
for d in $(sed -n 's/^[a-z0-9_]*|//p' "$LIST" | tr ',' ' '); do
	[ -f "$ROOT/config/device/$d.mk" ] ||
		{ echo "vendor-cores: config/device-cores names $d, and there is no config/device/$d.mk" >&2; exit 1; }
done
# The cores that are other handhelds' alone
others=$(awk -F'|' -v d="$DEVICE" '/^[a-z0-9_]+\|/ { if (index("," $2 ",", "," d ",") == 0) print $1 }' "$LIST")
if [ -n "$NEEDS" ]; then
	# Internal to Multiplayer. Neither is a single-player shelf option.
	echo mgba_zypernet
	echo dsperate_zypernet
	# "port" and "run:<script>" are not cores: those shelves hand their games
	# to launch.sh, which runs a script instead of Diatom. A shelf can list
	# several cores, comma separated (the Dreamcast: flycast2021 and the
	# standalone Flycast's script).
	for core in $(awk -F'|' '$1=="sys"{n=split($4, c, ","); for (i = 1; i <= n; i++) {
	                  gsub(/^[ \t]+|[ \t]+$/,"",c[i]); if (c[i] != "port" && c[i] !~ /^run:/) print c[i] } }' \
	              "$ROOT/config/systems.cfg" | sort -u); do
		echo "$others" | grep -qx "$core" || echo "$core"
	done
	exit 0
fi
cp "$VENDOR/cores/"*.so "$DEST/"
for so in "$VENDOR/cores-$CPU/"*.so "$VENDOR/cores-$DEVICE/"*.so; do
	if [ -f "$so" ]; then cp "$so" "$DEST/"; fi
done
for core in $others; do rm -f "$DEST/${core}_libretro.so"; done

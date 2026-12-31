#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-vendor-cores: mk/vendor-cores.sh on a scratch vendor/ of
# made-up cores. A handheld's payload takes every core in vendor/cores/, and
# then the ones built for its CPU (vendor/cores-<ZYDEV_CPU>/) over them: the
# Pixel 2 (cortex-a35) gets the A35 build of a core that has one and the
# common build of the rest, the Brick (cortex-a53) the common build where its
# CPU has none, a handheld's own build (vendor/cores-<id>/) goes over both and
# to that handheld alone, and a device with no config/device file is refused.
# A core that config/device-cores gives to some handhelds is on no other's
# card, and its own handhelds' cards need it.
set -u
cd "$(dirname "$0")/.."

D=build-native/vendor-cores
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }

rm -rf "$D"
mkdir -p "$D/vendor/cores" "$D/vendor/cores-cortex-a35" || exit 1
echo generic > "$D/vendor/cores/a_libretro.so"
echo generic > "$D/vendor/cores/b_libretro.so"
echo a35 > "$D/vendor/cores-cortex-a35/b_libretro.so"

# into DIR for DEVICE; the status of mk/vendor-cores.sh
copy() {
	rm -rf "$D/$2" && mkdir -p "$D/$2"
	sh mk/vendor-cores.sh "$1" "$D/vendor" "$D/$2" > "$D/out-$2" 2>&1
}

if copy pixel2 px2; then
	[ "$(cat "$D/px2/a_libretro.so" 2>/dev/null)" = generic ] &&
		ok "the Pixel 2 gets the common build of a core with no A35 build" ||
		bad "the Pixel 2's a_libretro.so is '$(cat "$D/px2/a_libretro.so" 2>/dev/null)'"
	[ "$(cat "$D/px2/b_libretro.so" 2>/dev/null)" = a35 ] &&
		ok "and the A35 build of one that has it" ||
		bad "the Pixel 2's b_libretro.so is '$(cat "$D/px2/b_libretro.so" 2>/dev/null)'"
else
	bad "the Pixel 2's copy failed: $(cat "$D/out-px2")"
fi

if copy brick brick; then
	[ "$(cat "$D/brick/b_libretro.so" 2>/dev/null)" = generic ] &&
		ok "the Brick (cortex-a53, no A53 build) gets the common one" ||
		bad "the Brick's b_libretro.so is '$(cat "$D/brick/b_libretro.so" 2>/dev/null)'"
else
	bad "the Brick's copy failed: $(cat "$D/out-brick")"
fi

# One handheld's own build: over its CPU's, and not on another of that CPU
mkdir -p "$D/vendor/cores-r36s"
echo r36s > "$D/vendor/cores-r36s/b_libretro.so"
copy r36s r36s && [ "$(cat "$D/r36s/b_libretro.so" 2>/dev/null)" = r36s ] &&
	[ "$(cat "$D/r36s/a_libretro.so" 2>/dev/null)" = generic ] &&
	ok "the R36S gets its own build over its CPU's, and the common one of the rest" ||
	bad "the R36S's cores: $(cat "$D"/r36s/*.so "$D/out-r36s" 2>/dev/null)"
copy pixel2 px2own && [ "$(cat "$D/px2own/b_libretro.so" 2>/dev/null)" = a35 ] &&
	ok "the Pixel 2, of the same CPU, does not" ||
	bad "the Pixel 2 got '$(cat "$D/px2own/b_libretro.so" 2>/dev/null)'"

# The cores of some handhelds alone (config/device-cores): in vendor/, and on
# their own cards only
only=$(sed -n 's/^\([a-z0-9_]*\)|.*/\1/p' config/device-cores)
[ -n "$only" ] && ok "config/device-cores names: $(echo $only)" || bad "config/device-cores names no core"
for core in $only; do echo own > "$D/vendor/cores/${core}_libretro.so"; done
for mk in config/device/*.mk; do
	d=$(basename "$mk" .mk)
	copy "$d" "only-$d" || { bad "$d's copy failed: $(cat "$D/out-only-$d")"; continue; }
	needs=$(sh mk/vendor-cores.sh --needs "$d")
	[ "$(echo "$needs" | wc -l)" -gt 30 ] || bad "$d needs only these cores: $(echo $needs)"
	for core in $only; do
		there=no wanted=no
		if [ -f "$D/only-$d/${core}_libretro.so" ]; then there=yes; fi
		if echo "$needs" | grep -qx "$core"; then wanted=yes; fi
		case ,$(sed -n "s/^$core|//p" config/device-cores), in *,$d,*) its=yes ;; *) its=no ;; esac
		if [ $its = yes ]; then
			[ $there$wanted = yesyes ] && ok "$d's card gets $core, and is not built without it" ||
				bad "$d and $core: on the card $there, needed $wanted"
		else
			[ $there$wanted = nono ] && ok "$d's card leaves $core out, and is built without it" ||
				bad "$d and $core: on the card $there, needed $wanted"
		fi
	done
done
# The payload asks that list, and stops at a core that is not there
grep -q 'vendor-cores.sh" --needs "$DEVICE"' mk/payload.sh &&
	ok "mk/payload.sh takes its list of needed cores from there" || bad "mk/payload.sh does not ask vendor-cores.sh --needs"

copy nosuchdevice none && bad "a device with no config/device file is copied for" ||
	ok "a device with no config/device file is refused"

if [ $fails -gt 0 ]; then
	echo "check-vendor-cores: $fails failure(s)"
	exit 1
fi
echo "check-vendor-cores: ok"

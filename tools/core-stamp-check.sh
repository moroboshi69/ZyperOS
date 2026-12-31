#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-core-stamp: mk/core-stamp.sh on a scratch vendor/ of made-up
# cores. Every patched core stamped from the patches here passes; then each
# way a core goes stale fails the check, and says what to run: a patch
# changed after the build (the 1.0.1 DS core, built before its language
# patch), a core changed after its stamp, a core with no stamp. A core that
# is not in vendor/ is passed over (mk/payload.sh has its own check), adopt
# stamps only a core whose sha256 its build script pins, every patch in
# mk/patches belongs to a core in the table, and a patch several cores are
# built with (SHARED) is in each of their stamps and makes all of them stale,
# and one that only some cores of its prefix are built with (ONLY) is in their
# stamps alone.
# A core that is not the one its build script pins fails with its patches the
# same: the script's pin moved after the core was built.
# And where Diatom counts on a patch (NEEDS), a tree without it fails.
set -u
cd "$(dirname "$0")/.."

D=build-native/core-stamp
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }

rm -rf "$D"
mkdir -p "$D/root/mk/patches" "$D/vendor/cores" || exit 1
# The script and real copies of the patches, in a tree of their own, so a
# patch can be changed without touching the repository's
cp mk/core-stamp.sh "$D/root/mk/" || exit 1
cp mk/patches/*.patch "$D/root/mk/patches/" || exit 1
cp mk/build-*.sh "$D/root/mk/" || exit 1
S="sh $D/root/mk/core-stamp.sh"
V=$D/vendor
names=$($S list | sed -n 's/^\([a-z0-9_]*\) (mk\/.*$/\1/p')

sum() { if command -v sha256sum > /dev/null 2>&1; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
# pin NAME CORE [SHA256]: NAME's build script in the scratch tree pins that
# sum, or CORE's own: in the table of build-small-cores.sh, or its SHA= line
# (SHA_A35= and so on for a CPU's core, SHA_ONE= for a handheld's own)
pin() {
	script=$D/root/$($S list | sed -n "s/^$1 (\(mk\/.*\)):$/\1/p")
	new=${3:-$(sum "$2")}
	case $2 in
	*/cores/*) var=SHA ;;
	*/cores-cortex-*/*) var=${2%/*}; var=SHA_$(echo "${var##*/cores-cortex-}" | tr a-z A-Z) ;;
	*) var=SHA_ONE ;;
	esac
	awk -F'|' -v OFS='|' -v n="$1" -v v="$var=" -v h="$new" '
		$1 == n && NF > 5 { $5 = h }
		index($0, v) == 1 { sub(/=[0-9a-f]*/, "=" h) }
		{ print }' "$script" > "$script.new" && mv "$script.new" "$script"
}

# The table covers every patch in the repository
if sh mk/core-stamp.sh check "$D/empty-vendor" > "$D/out" 2>&1; then
	ok "every patch in mk/patches belongs to a core in the table"
else
	bad "a patch in mk/patches belongs to no core: $(cat "$D/out")"
fi

for n in $names; do
	echo "made-up $n" > "$V/cores/${n}_libretro.so"
	$S write "$n" "$V" > /dev/null || bad "write $n"
	pin "$n" "$V/cores/${n}_libretro.so"
done
# The CPUs' core has no pin for one build for all
printf 'SHA=%s\n' "$(sum "$V/cores/ppsspp_libretro.so")" >> "$D/root/mk/build-ppsspp.sh"
$S check "$V" > "$D/out" 2>&1 && ok "every core stamped from the patches here passes" ||
	bad "stamped cores fail: $(cat "$D/out")"
grep -q '^patch dsperate-lr-language.patch [0-9a-f]\{64\}$' "$V/cores/dsperate_libretro.stamp" &&
	ok "the DS core's stamp names its language patch, by sha256" || bad "the DS stamp lacks its language patch"

# A patch changed after the core was built
printf '\n' >> "$D/root/mk/patches/dsperate-lr-language.patch"
if $S check "$V" > "$D/out" 2>&1; then
	bad "a DS core built before its patch changed passes"
else
	grep -q 'dsperate_libretro.so is not the build of the patches here' "$D/out" &&
		grep -q 'run sh mk/build-dsperate.sh' "$D/out" &&
		ok "a DS core built before its patch changed fails, and says to build it" ||
		bad "the stale DS core's message: $(cat "$D/out")"
fi
cp mk/patches/dsperate-lr-language.patch "$D/root/mk/patches/"
$S check "$V" > /dev/null 2>&1 && ok "and passes once the patch is the one it was built with" ||
	bad "the restored patch still fails"

# A patch several cores are built with (SHARED): each of their stamps names
# it, and a change to it makes every one of them stale, and no other core
shared=$(sed -n "s/^SHARED='libco- \(.*\)'$/\1/p" mk/core-stamp.sh)
[ -n "$shared" ] || bad "mk/core-stamp.sh has no SHARED line for libco-"
named=1
for n in $shared; do
	grep -q '^patch libco-aarch64-fpregs.patch [0-9a-f]\{64\}$' "$V/cores/${n}_libretro.stamp" || named=0
done
[ $named = 1 ] && ok "the stamps of $shared name the shared libco patch" ||
	bad "a stamp of $shared lacks the shared libco patch"
grep -q 'libco-aarch64-fpregs' "$V/cores/fake08_libretro.stamp" &&
	bad "a core not built with libco names its patch" || ok "and the other cores' stamps do not"
printf '\n' >> "$D/root/mk/patches/libco-aarch64-fpregs.patch"
$S check "$V" > "$D/out" 2>&1
stale=$(sed -n 's/^core-stamp: \([a-z0-9_]*\)_libretro.so is not the build of the patches here:$/\1/p' "$D/out" | sort | tr '\n' ' ')
want=$(for n in $shared; do echo "$n"; done | sort | tr '\n' ' ')
[ "$stale" = "$want" ] && ok "a change to it makes $shared stale, and only them" ||
	bad "a change to the shared patch made '$stale' stale, not '$want': $(cat "$D/out")"
cp mk/patches/libco-aarch64-fpregs.patch "$D/root/mk/patches/"

# A patch that not every core of its prefix is built with (ONLY): the two
# Saturn cores claim one prefix, and the stock one alone has the two threads.
# The other's stamp names every other patch of the prefix and not that one, so
# a change to it leaves that core as it is
T=yabasanshiro-two-threads.patch
grep -q "^ONLY='yabasanshiro-two-threads yabasanshiro'$" mk/core-stamp.sh ||
	bad "mk/core-stamp.sh has no ONLY line for yabasanshiro-two-threads"
grep -q "^patch $T [0-9a-f]\{64\}$" "$V/cores/yabasanshiro_libretro.stamp" &&
	ok "the stock Saturn core's stamp names the two-threads patch" ||
	bad "the stock Saturn core's stamp lacks the two-threads patch"
grep -q "$T" "$V/cores/yabasanshiro_beehive_libretro.stamp" &&
	bad "the Saturn core that is not built with the two-threads patch names it" ||
	ok "and the other Saturn core's stamp does not"
sed "/ $T /d" "$V/cores/yabasanshiro_libretro.stamp" | sed 1d > "$D/stock"
sed 1d "$V/cores/yabasanshiro_beehive_libretro.stamp" > "$D/other"
[ -s "$D/other" ] && cmp -s "$D/stock" "$D/other" &&
	ok "which names every other patch of the prefix" ||
	bad "the two Saturn cores' other patches differ: $(diff "$D/stock" "$D/other")"
printf '\n' >> "$D/root/mk/patches/$T"
$S check "$V" > "$D/out" 2>&1
stale=$(sed -n 's/^core-stamp: \([a-z0-9_]*\)_libretro.so is not the build of the patches here:$/\1/p' "$D/out" | tr '\n' ' ')
[ "$stale" = "yabasanshiro " ] && ok "a change to it makes the stock Saturn core stale, and no other" ||
	bad "a change to the two-threads patch made '$stale' stale, not 'yabasanshiro': $(cat "$D/out")"
cp "mk/patches/$T" "$D/root/mk/patches/"

# A build script moved on: the same patches, another core pinned. The 1.1.3
# PlayStation core's script, and a core of the table of small ones
for n in pcsx_rearmed gambatte; do
	so=$V/cores/${n}_libretro.so
	pin "$n" "$so" 0000000000000000000000000000000000000000000000000000000000000000
	if $S check "$V" > "$D/out" 2>&1; then
		bad "$n built before its script's pin moved passes"
	else
		grep -q "^core-stamp: ${n}_libretro.so is not the core mk/build-.* makes now:$" "$D/out" &&
			grep -q "pins  0000" "$D/out" && [ "$(grep -c 'makes now' "$D/out")" = 1 ] &&
			ok "$n built before its script's pin moved fails, and only it" ||
			bad "the message on $n and its moved pin: $(cat "$D/out")"
	fi
	pin "$n" "$so"
done
# A script that pins nothing says nothing about its core
sed -i.bak '/^SHA=/d' "$D/root/mk/build-tic80.sh"
$S check "$V" > "$D/out" 2>&1 && bad "a core whose script pins no sha256 passes" ||
	{ grep -q 'build-tic80.sh pins no sha256 for tic80_libretro.so' "$D/out" && ok "a core whose script pins no sha256 fails" ||
	  bad "the message on a script with no pin: $(cat "$D/out")"; }
mv "$D/root/mk/build-tic80.sh.bak" "$D/root/mk/build-tic80.sh"
$S check "$V" > "$D/out" 2>&1 && ok "and all pass with their pins back" || bad "the pins put back still fail: $(cat "$D/out")"

# A core changed after its stamp
echo "made-up fake08, built again by hand" > "$V/cores/fake08_libretro.so"
$S check "$V" > "$D/out" 2>&1 && bad "a core changed after its stamp passes" ||
	ok "a core changed after its stamp fails"
$S write fake08 "$V" > /dev/null
pin fake08 "$V/cores/fake08_libretro.so"

# No stamp
rm "$V/cores/yabasanshiro_libretro.stamp"
if $S check "$V" > "$D/out" 2>&1; then
	bad "a core with no stamp passes"
else
	grep -q 'yabasanshiro_libretro.so has no stamp' "$D/out" && ok "a core with no stamp fails" ||
		bad "the unstamped core's message: $(cat "$D/out")"
fi

# adopt: only a core whose sha256 the build script pins
pin yabasanshiro "$V/cores/yabasanshiro_libretro.so" 0000000000000000000000000000000000000000000000000000000000000000
if $S adopt yabasanshiro -v "$V" > "$D/out" 2>&1; then
	bad "adopt stamps a core its build script does not make"
else
	ok "adopt refuses a core whose sha256 its build script does not pin"
fi
pin yabasanshiro "$V/cores/yabasanshiro_libretro.so"
$S adopt yabasanshiro -v "$V" > /dev/null 2>&1 && $S check "$V" > /dev/null 2>&1 &&
	ok "and stamps one it does, which then passes" || bad "adopt of a pinned core"

# What Diatom counts on (NEEDS): its save.c starts a PlayStation game with the
# card in its core, so the core has to format that card for each game
F=pcsx_rearmed-memcard-fresh.patch
mkdir -p "$D/root/diatom/src" && cp diatom/src/save.c "$D/root/diatom/src/"
grep -q 'no_card(' diatom/src/save.c && ok "Diatom's save.c has what NEEDS looks for" ||
	bad "diatom/src/save.c has no no_card( any more: mk/core-stamp.sh's NEEDS looks for nothing"
$S check "$V" > "$D/out" 2>&1 && ok "a tree with Diatom's part and the core's patch passes" ||
	bad "Diatom's part with the core's patch fails: $(cat "$D/out")"
sed -i.bak "/$F/d" "$V/cores/pcsx_rearmed_libretro.stamp"
$S check "$V" > "$D/out" 2>&1 && bad "a PlayStation core built without its card patch passes" ||
	{ grep -q "now    patch $F" "$D/out" && ok "a PlayStation core built without its card patch fails" ||
	  bad "the message on the core without its card patch: $(cat "$D/out")"; }
rm "$D/root/mk/patches/$F"
$S check "$V" > "$D/out" 2>&1 && bad "a tree with Diatom's part and without the core's patch passes" ||
	{ grep -q "diatom/src/save.c needs mk/patches/$F" "$D/out" && ok "a tree with Diatom's part and without the core's patch fails" ||
	  bad "the message on the tree without the patch: $(cat "$D/out")"; }
grep -v 'no_card(' diatom/src/save.c > "$D/root/diatom/src/save.c"
$S check "$V" > "$D/out" 2>&1 && ok "and one with neither passes" || bad "a tree with neither fails: $(cat "$D/out")"
cp "mk/patches/$F" "$D/root/mk/patches/" && $S write pcsx_rearmed "$V" > /dev/null

# A core not in vendor/ is passed over
rm "$V/cores/freej2me_plus_libretro.so" "$V/cores/freej2me_plus_libretro.stamp"
$S check "$V" > /dev/null 2>&1 && ok "a patched core that is not in vendor/ is passed over" ||
	bad "a missing core fails the stamp check"

# A core built for each CPU (vendor/cores-<ZYDEV_CPU>/, mk/vendor-cores.sh):
# each build has its own stamp beside it, checked as the others are
rm -f "$V/cores/ppsspp_libretro.so" "$V/cores/ppsspp_libretro.stamp"
mkdir -p "$V/cores-cortex-a35" "$V/cores-cortex-a53"
echo "made-up ppsspp, A35" > "$V/cores-cortex-a35/ppsspp_libretro.so"
echo "made-up ppsspp, A53" > "$V/cores-cortex-a53/ppsspp_libretro.so"
pin ppsspp "$V/cores-cortex-a35/ppsspp_libretro.so"
pin ppsspp "$V/cores-cortex-a53/ppsspp_libretro.so"
$S write ppsspp "$V" > /dev/null 2>&1 &&
	[ -f "$V/cores-cortex-a35/ppsspp_libretro.stamp" ] && [ -f "$V/cores-cortex-a53/ppsspp_libretro.stamp" ] &&
	ok "write stamps each CPU's build of a core" || bad "write did not stamp each CPU's build"
$S check "$V" > "$D/out" 2>&1 && ok "and each of them passes" ||
	bad "stamped CPU builds fail: $(cat "$D/out")"
# A patch changed and only one CPU's core built again (build-ppsspp.sh --cpu):
# the others' stamps stay as they were, so the check names them
cp "$D/root/mk/patches/ppsspp-serialize-size.patch" "$D/ppsspp.keep"
echo "# changed" >> "$D/root/mk/patches/ppsspp-serialize-size.patch"
echo "made-up ppsspp, A35, new" > "$V/cores-cortex-a35/ppsspp_libretro.so"
$S write ppsspp "$V" cortex-a35 > /dev/null 2>&1 || bad "write for one CPU"
pin ppsspp "$V/cores-cortex-a35/ppsspp_libretro.so"
if $S check "$V" > "$D/out" 2>&1; then
	bad "an A53 core of the old patches passes after a build for the A35 alone"
elif grep -q 'cores-cortex-a35/' "$D/out"; then
	bad "the A35 core just built fails: $(cat "$D/out")"
else
	ok "a build for one CPU leaves the others' old cores failing"
fi
mv "$D/ppsspp.keep" "$D/root/mk/patches/ppsspp-serialize-size.patch"
$S write ppsspp "$V" > /dev/null 2>&1
echo "made-up ppsspp, A53, built again by hand" > "$V/cores-cortex-a53/ppsspp_libretro.so"
if $S check "$V" > "$D/out" 2>&1; then
	bad "a CPU's build changed after its stamp passes"
else
	grep -q 'cores-cortex-a53/ppsspp_libretro.so is not the build of the patches here' "$D/out" &&
		ok "a CPU's build changed after its stamp fails, named with its folder" ||
		bad "the stale CPU build's message: $(cat "$D/out")"
fi
# adopt takes each CPU's pin (SHA_A35, SHA_A53) for that CPU's build
for c in a35 a53; do
	pin ppsspp "$V/cores-cortex-$c/ppsspp_libretro.so"
done
$S adopt ppsspp -v "$V" > "$D/out" 2>&1 && $S check "$V" > /dev/null 2>&1 &&
	ok "adopt stamps each CPU's build its script pins" || bad "adopt of CPU builds: $(cat "$D/out")"

# A handheld's own build (vendor/cores-<id>/) is stamped and checked as well,
# and adopt holds it to its script's SHA_ONE
mkdir -p "$V/cores-r36s"
echo "made-up yabasanshiro, one thread" > "$V/cores-r36s/yabasanshiro_libretro.so"
$S check "$V" > "$D/out" 2>&1 && bad "a handheld's own core with no stamp passes" ||
	{ grep -q 'cores-r36s/yabasanshiro_libretro.so has no stamp' "$D/out" && ok "a handheld's own core with no stamp fails" ||
	  bad "the handheld's core's message: $(cat "$D/out")"; }
rm -f "$V/cores/yabasanshiro_libretro.so" "$V/cores/yabasanshiro_libretro.stamp"
$S adopt yabasanshiro -v "$V" > /dev/null 2>&1 && bad "adopt takes a handheld's core its script does not pin"
pin yabasanshiro "$V/cores-r36s/yabasanshiro_libretro.so"
$S adopt yabasanshiro -v "$V" > "$D/out" 2>&1 && $S check "$V" > /dev/null 2>&1 &&
	ok "adopt holds it to SHA_ONE" || bad "adopt of a handheld's own core: $(cat "$D/out")"

# A patch that no core claims
: > "$D/root/mk/patches/newcore-fix.patch"
$S check "$V" > "$D/out" 2>&1 && bad "a patch no core claims passes" ||
	{ grep -q 'newcore-fix.patch belongs to no core' "$D/out" && ok "a patch no core claims fails" ||
	  bad "the unclaimed patch's message: $(cat "$D/out")"; }

if [ $fails -gt 0 ]; then
	echo "check-core-stamp: $fails failure(s)"
	exit 1
fi
echo "check-core-stamp: ok"

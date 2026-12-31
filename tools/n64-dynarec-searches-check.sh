#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-n64-dynarec-searches: mk/patches/parallel-n64-dynarec-searches.patch
# makes ParallelN64's translator faster and changes nothing in what it makes.
#
# - mk/build-parallel-n64.sh applies the patch (mk/core-stamp.sh stamps the
#   core with every parallel-n64- patch);
# - the patch fits the pinned source after the patches before it, and touches
#   pass 4 of new_dynarec_64.c and adds reg_set, nothing else;
# - tools/n64-dynarec-searches-check.c, built with pass 4 as it was and as it
#   is, leaves equal tables on the same states. The passes after it read only
#   these, and are the same text, so the code that comes out is the same.
#
# The last two need the pin's source archive (mk/build-parallel-n64.sh
# fetches it to /tmp/zyperos-parallel-n64, or N64_SRC names its folder).
# Without it the check says that it skipped them: nothing is fetched here.
set -u
cd "$(dirname "$0")/.."

P=mk/patches/parallel-n64-dynarec-searches.patch
PIN=334998e6129debe50f7ef9c5cd1e995460ae2da8
TAR_SHA=8fa8b47f718c8f8d003108c22c67b906995c8315aa9dd385eb413bb70b68d7d7
TAR=${N64_SRC:-/tmp/zyperos-parallel-n64}/parallel-n64-$PIN.tar.gz
D=build-native/n64-dynarec-searches-check
NAME=check-n64-dynarec-searches
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }
done_if_failed() { [ "$fails" = 0 ] || { echo "$NAME: $fails failed"; exit 1; }; }
sha() {
	if command -v sha256sum > /dev/null 2>&1; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1
}

grep -q 'patch -s -p1 < "$ROOT/mk/patches/parallel-n64-dynarec-searches.patch"' mk/build-parallel-n64.sh &&
	ok "mk/build-parallel-n64.sh applies it" || bad "mk/build-parallel-n64.sh does not apply $P"
sh mk/core-stamp.sh list | awk '/^parallel_n64 /{f=1; next} /^[^ ]/{f=0} f' | grep -q 'parallel-n64-dynarec-searches.patch' &&
	ok "mk/core-stamp.sh stamps parallel_n64 with it" || bad "mk/core-stamp.sh's list for parallel_n64 does not name the patch"
done_if_failed

[ -f "$TAR" ] || { echo "$NAME: ok (the fit and the comparison skipped: no $TAR here)"; exit 0; }
[ "$(sha "$TAR")" = "$TAR_SHA" ] || { echo "  FAIL $TAR is not the pin's archive"; echo "$NAME: 1 failed"; exit 1; }

# The pin's files that the build's patches touch, with those patches in the build's order
F=mupen64plus-core/src/r4300/new_dynarec
rm -rf "$D"
mkdir -p "$D/src" || exit 1
tar -xzf "$TAR" -C "$D/src" --strip-components 1 \
	"parallel-n64-$PIN/glide2gl" "parallel-n64-$PIN/mupen64plus-core/src" \
	"parallel-n64-$PIN/libretro-common" "parallel-n64-$PIN/libretro" || bad "the pin's archive did not unpack"
for p in $(sed -n 's/^ patch -s -p1 < "$ROOT\/\(mk\/patches\/parallel-n64-[a-z0-9-]*\.patch\)".*/\1/p' mk/build-parallel-n64.sh); do
	[ "$fails" = 0 ] || break
	[ "$p" = "$P" ] && cp "$D/src/$F/new_dynarec_64.c" "$D/before.c"
	(cd "$D/src" && patch -s -p1 < "../../../$p") > "$D/patch.out" 2>&1 || { cat "$D/patch.out"; bad "$p does not fit parallel-n64 334998e"; }
	[ "$p" = "$P" ] && cp "$D/src/$F/new_dynarec_64.c" "$D/after.c"
done
[ "$fails" = 0 ] && [ ! -f "$D/after.c" ] && bad "the patch was not applied here"
[ "$fails" = 0 ] && ok "the patch fits parallel-n64 334998e after the patches before it"
done_if_failed

# Pass 4 alone, and the rest of each file without it and without reg_set
pass4() { awk '/^  \/\* Pass 4 - / { f = 1 } /^  \/\* Pass 5 - / { exit } f' "$1"; }
rest() {
	awk '/^\/\/ The registers a map names, one bit each/ { skip = 1 }
	     /^  \/\* Pass 4 - / { skip = 2 }
	     /^  \/\* Pass 5 - / { skip = 0 }
	     !skip
	     skip == 1 && /^}$/ { skip = 3; next }
	     skip == 3 { skip = 0 }' "$1"
}
pass4 "$D/before.c" > "$D/before.h"
pass4 "$D/after.c" > "$D/after.h"
rest "$D/before.c" > "$D/before.rest"
rest "$D/after.c" > "$D/after.rest"
if [ -s "$D/before.h" ] && [ -s "$D/after.h" ] && ! cmp -s "$D/before.h" "$D/after.h" && cmp -s "$D/before.rest" "$D/after.rest"; then
	ok "only pass 4 changes, and reg_set is new"
else
	bad "the patch changes more of new_dynarec_64.c than pass 4 and reg_set, or not pass 4"
fi

cat "$D/after.c" "$D/src/$F/arm64/assem_arm64.h" |
	grep -E '^#define [A-Z][A-Z0-9_]* +[0-9]+ *(/[/*].*)?$' > "$D/defs.h"
awk '/^struct regstat$/ { f = 1 } f { print } f && /^};$/ { exit }' "$D/after.c" > "$D/regstat.h"
awk '/^static signed char get_reg\(/ || /^static void reg_set\(/ { f = 1 } f { print } /^}$/ { f = 0 }' "$D/after.c" > "$D/get_reg.h"
if ${CC:-cc} -O1 -w -I"$D" -o "$D/check" tools/n64-dynarec-searches-check.c 2> "$D/cc.out"; then
	if "$D/check" > "$D/run.out" 2>&1; then
		ok "pass 4 before and after: $(tail -1 "$D/run.out")"
	else
		cat "$D/run.out"
		bad "pass 4 with the patch is not pass 4 without it"
	fi
else
	cat "$D/cc.out"
	bad "tools/n64-dynarec-searches-check.c did not build with the two pass 4s"
fi

done_if_failed
echo "$NAME: ok"

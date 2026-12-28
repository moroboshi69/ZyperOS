#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-ss, its last part: the developer pair check-ss is built with
# (tools/ss-check/pair/ss_creds.h, made up) reaches no other build.
#
#   1. The pair's words are in that one file, and only check-ss's own rules
#      in the Makefile name its folder: nothing the handhelds' programs and
#      images are built from (READ, below, and tools/) has either.
#   2. mk/cross.mk, for each device: no include path into tools/, and the
#      folder it takes ss_creds.h from is its own BUILD.
#   3. The header mk/cross.mk and mk/native.mk write has what the environment
#      gave them, and is empty where it gave nothing.
#   4. The host launcher, where it is built: the words are not in it. The
#      same search finds them in check-ss's own program, so it cannot pass by
#      finding nothing.
#
# It prints no value of any pair, and reads no .screenscraper.env.
#
#   sh tools/ss-pair-check.sh PROGRAM-WITH-THE-PAIR
set -u
cd "$(dirname "$0")/.." || exit 1
with=$1
fails=0
ck() { # COND-STATUS WHAT
	[ "$1" -eq 0 ] && return
	fails=$((fails + 1))
	echo "  FAIL $2"
}
T=$(mktemp -d "${TMPDIR:-/tmp}/ss-pair.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
trap 'exit 1' INT TERM
WORDS='made-up-(id|pass)-of-check-ss'
READ='src mk config sd res update meshnet
diatom/Makefile diatom/include diatom/port diatom/src diatom/tools diatom/vendor
plastron/Makefile plastron/buildroot plastron/docker plastron/scripts'

echo "the made-up developer pair, held to this check:"
grep -Eq "$WORDS" tools/ss-check/pair/ss_creds.h
ck $? "its words are not in tools/ss-check/pair/ss_creds.h: this check looks for the wrong ones"

# ---- 1. nothing a release is built from has it ------------------------------
got=$(grep -rElI "$WORDS|ss-check/pair" $READ 2> "$T/err")
[ -z "$got" ]; ck $? "named in what a release is built from: $got"
[ ! -s "$T/err" ]; ck $? "not everything was read: $(head -1 "$T/err")"
got=$(find tools -type f \( -name '*.c' -o -name '*.h' -o -name '*.sh' -o -name '*.py' \) \
	-exec grep -El "$WORDS|ss-check/pair" {} + | grep -vx -e tools/ss-check/pair/ss_creds.h \
	-e tools/ss-check.c -e tools/ss-pair-check.sh)
[ -z "$got" ]; ck $? "named by another tool: $got"
grep -Eq "$WORDS" tools/ss-check.c Makefile; [ $? -eq 1 ]
ck $? "the pair is written a second time, in tools/ss-check.c or the Makefile"
[ "$(grep -c 'Itools/ss-check/pair' Makefile)" -eq 1 ]
ck $? "the Makefile puts its folder on another program's include path than check-ss's"

# ---- 2. the device build's include paths ------------------------------------
for f in config/device/*.mk; do
	d=$(basename "$f" .mk)
	printf 'ss-vars:\n\t@:$(info $(CFLAGS))\n' |
		make -s --no-print-directory -f mk/cross.mk -f - DEVICE="$d" VERSION=9.9.9 \
			BUILD="$T/cross" ss-vars > "$T/vars" 2>&1
	ck $? "$d: mk/cross.mk's line: $(head -3 "$T/vars")"
	grep -qF -- "-I$T/cross" "$T/vars"; ck $? "$d: ss_creds.h is not taken from the build's own folder"
	! grep -Eq -- '-I *[^ ]*tools' "$T/vars"; ck $? "$d: an include path into tools/"
done

# ---- 3. the header each build writes ----------------------------------------
# An id and a password of this script's, never the environment's, nor those of
# `make check-ss SS_DEVID=...`, which make hands on in MAKEFLAGS
header() { # MAKEFILE ID PASS: the header it writes, comments off
	rm -rf "$T/h"
	MAKEFLAGS='' SS_DEVID=$2 SS_DEVPASS=$3 make -s --no-print-directory -f "$1" BUILD="$T/h" creds > "$T/err" 2>&1 ||
		{ echo "make: $(head -3 "$T/err")"; return; }
	grep '^#define' "$T/h/ss_creds.h"
}
for m in mk/cross.mk mk/native.mk; do
	[ "$(header $m given-id given-pass)" = '#define SS_DEVID   "given-id"
#define SS_DEVPASS "given-pass"' ]; ck $? "$m does not write the pair it is given"
	[ "$(header $m '' '')" = '#define SS_DEVID   ""
#define SS_DEVPASS ""' ]; ck $? "$m, given none, writes one"
done

# ---- 4. the programs --------------------------------------------------------
grep -Eaq "$WORDS" "$with"; ck $? "the search does not find the pair in $with, which has it"
if [ -f build-native/zyperos ]; then
	grep -Eaq "$WORDS" build-native/zyperos; [ $? -eq 1 ]
	ck $? "the host launcher has check-ss's made-up pair in it"
fi

[ "$fails" -eq 0 ] || { echo "$fails failed"; exit 1; }
echo "ok: check-ss's made-up pair is in no other build"

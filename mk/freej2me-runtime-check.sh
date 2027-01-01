#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# FreeJ2ME-Plus's core and its Java runtime on a full card and through a power
# cut (mk/patches/freej2me-plus-whole-runtime.patch): the patched tree's own
# bundled_jre.c in tools/freej2me-runtime-check.c, on small archives made
# here. mk/build-freej2me.sh runs it on the tree it builds.
#
#   sh mk/freej2me-runtime-check.sh TREE      the patched freej2me-plus tree
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=$(cd "${1:?the freej2me-plus tree}/src/libretro" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/freej2me-runtime-check.XXXXXX")
# Ends 1 unless it reached DONE=1, also where bash 3.2 ends 0 (tools/exit-trap-check.py)
on_exit() {
	exit_rc=$?
	rm -rf "$W"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap on_exit EXIT
${CC:-cc} -std=gnu11 -O1 -Wall -D_GNU_SOURCE -I"$SRC" -DBUNDLED_JRE_C="\"$SRC/bundled_jre.c\"" \
	-o "$W/check" "$ROOT/tools/freej2me-runtime-check.c"
# One folder for each platform name, so the check runs where it is built
for v in a b; do
	for p in linux-arm64 linux-x64 macos-arm64 macos-x64; do
		d=$W/$v/freej2me_plus_runtime/$p
		mkdir -p "$d/bin" "$d/lib"
		echo "$v" > "$d/bin/java"
		head -c 200000 /dev/urandom > "$d/lib/modules"
	done
	tar -czf "$W/$v.tar.gz" -C "$W/$v" freej2me_plus_runtime
done
head -c "$(($(wc -c < "$W/b.tar.gz") / 2))" "$W/b.tar.gz" > "$W/cut.tar.gz"
"$W/check" "$W"
DONE=1

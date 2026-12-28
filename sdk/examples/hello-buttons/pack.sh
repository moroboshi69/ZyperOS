#!/bin/sh
# SPDX-License-Identifier: MIT
# Hello Buttons as a pack: hello-buttons-<build>.zyper, one squashfs image
# compressed with xz, laid out as docs/apps.md's "The pack" says.
#
#     sh pack.sh PROGRAM [LIBZYPER] [OUT_DIR]
#
# PROGRAM is hello-buttons built for the handheld (aarch64), and LIBZYPER
# its libzyper.so.1, which the pack carries in lib/aarch64/ until every
# image has the library: the program is linked to look there first
# (-Wl,-rpath,'$ORIGIN/../../lib/aarch64'). Leave LIBZYPER out, or give "",
# for a pack that uses the image's. OUT_DIR is where the pack goes, this
# folder unless said.
#
# The same files make the same bytes, whoever builds it and when: every
# file's time is 0, every owner is root, and mksquashfs sorts the names. It
# needs mksquashfs (squashfs-tools 4.4 or later) and says so where there is
# none.
set -eu
here=$(cd "$(dirname "$0")" && pwd)

program=${1:-}
library=${2:-}
out=${3:-$here}
if [ -z "$program" ] || [ ! -f "$program" ]; then
	echo "usage: sh pack.sh PROGRAM [LIBZYPER] [OUT_DIR]" >&2
	exit 2
fi
if [ -n "$library" ] && [ ! -f "$library" ]; then
	echo "pack.sh: no library at $library" >&2
	exit 2
fi
if ! command -v mksquashfs > /dev/null 2>&1; then
	echo "pack.sh: mksquashfs is not here (squashfs-tools): no pack made" >&2
	exit 3
fi

id=$(sed -n 's/^id //p' "$here/zyper.manifest")
build=$(sed -n 's/^build //p' "$here/zyper.manifest")
exec=$(sed -n 's/^exec //p' "$here/zyper.manifest")
pack=$out/$id-$build.zyper

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/$(dirname "$exec")" "$out"
cp "$here/zyper.manifest" "$here/icon.png" "$here/LICENSE" "$stage/"
# Its words in each language, where zy_tr reads them
mkdir -p "$stage/i18n"
cp "$here"/i18n/*.txt "$stage/i18n/"
chmod 0644 "$stage"/i18n/*.txt
# Its pictures for the store (make-shots.py)
mkdir -p "$stage/shots"
cp "$here"/shots/*.png "$stage/shots/"
chmod 0644 "$stage"/shots/*.png
cp "$program" "$stage/$exec"
chmod 0755 "$stage/$exec"
if [ -n "$library" ]; then
	mkdir -p "$stage/lib/aarch64"
	cp "$library" "$stage/lib/aarch64/libzyper.so.1"
	chmod 0644 "$stage/lib/aarch64/libzyper.so.1"
fi
chmod 0644 "$stage/zyper.manifest" "$stage/icon.png" "$stage/LICENSE"
find "$stage" -type d -exec chmod 0755 {} +

rm -f "$pack"
mksquashfs "$stage" "$pack" -comp xz -b 131072 -all-root -no-xattrs -noappend \
	-mkfs-time 0 -all-time 0 -no-progress > /dev/null
echo "$pack"

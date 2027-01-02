#!/bin/sh
# Whether the cores in a finished image are the files that were built and
# measured, for scripts/release.sh:
#
#   sh image-cores.sh ROOT ZYPEROS VENDOR DEVICE [UNSQUASHFS]
#
# ROOT is the image's squashfs, read as it ships (or a folder with a root in
# it). Each core in it has to be, byte for byte, the one ZYPEROS's
# mk/vendor-cores.sh takes from VENDOR for DEVICE, and none more or less. And
# one that plays clips has to have the sum Diatom knows it by
# (diatom/src/clipcores.h): any other file of it makes none. Two handhelds play
# together with ZyperNet only when their core's file is the same
# (src/zypernet/broker.c). A step of the image build that changes a core
# changes nothing a build or a start would show, so it is asked here.
set -eu
ROOT=$1 ZY=$2 VENDOR=$3 DEVICE=$4 UNSQUASHFS=${5:-unsquashfs}
IN=usr/share/zyperos/card/ZyperOS/cores
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir "$T/want"
sh "$ZY/mk/vendor-cores.sh" "$DEVICE" "$VENDOR" "$T/want"
if [ ! -d "$ROOT" ]; then
	"$UNSQUASHFS" -no-progress -quiet -dest "$T/root" "$ROOT" "$IN" > "$T/said" 2>&1 ||
		{ echo "image-cores: $ROOT cannot be read: $(tail -n 1 "$T/said")" >&2; exit 1; }
	ROOT=$T/root
fi
sums() { (cd "$1" && find . -type f -name '*.so' -exec sha256sum {} + | sed 's,  \./, ,' | LC_ALL=C sort -k2); }
sums "$T/want" > "$T/want.sums"
sums "$ROOT/$IN" > "$T/has.sums"
[ -s "$T/has.sums" ] || { echo "image-cores: no core in $ROOT/$IN" >&2; exit 1; }
bad=0
if ! cmp -s "$T/want.sums" "$T/has.sums"; then
	echo "image-cores: not the files mk/vendor-cores.sh takes from $VENDOR for $DEVICE:" >&2
	diff "$T/want.sums" "$T/has.sums" | sed -n 's/^< \([0-9a-f]\{12\}\)[0-9a-f]* /  built    \1 /p; s/^> \([0-9a-f]\{12\}\)[0-9a-f]* /  in image \1 /p' >&2
	bad=1
fi
sed -n 's/^	{ "\([a-z0-9_]*\)", *"\([0-9a-f]\{64\}\)", true }.*/\1 \2/p' "$ZY/diatom/src/clipcores.h" > "$T/clips"
[ -s "$T/clips" ] || { echo "image-cores: no core with clips in $ZY/diatom/src/clipcores.h" >&2; exit 1; }
n=0
while read -r core sum; do
	has=$(sed -n "s/ ${core}_libretro\.so\$//p" "$T/has.sums")
	[ -n "$has" ] || continue
	n=$((n + 1))
	[ "$has" = "$sum" ] && continue
	echo "image-cores: $core makes no clip: the image's file is $has, and diatom/src/clipcores.h has $sum" >&2
	bad=1
done < "$T/clips"
[ $bad = 0 ] || exit 1
echo "image-cores: $(wc -l < "$T/has.sums" | tr -d ' ') cores are the files that were built, $n of them make clips"

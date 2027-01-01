#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Put Limit Test (tools/limit-test/), and Books and Files after it, on a test
# card, as zyper push would:
#
#   tools/limit-test-card.sh PACK CARD
#   tools/limit-test-card.sh --version VERSION
#
#   PACK     sh sdk/bin/zyper pack tools/limit-test makes it. Or Books' own
#            (sh sdk/bin/zyper pack apps/reader) or Files' (apps/files), once
#            Limit Test is on that card: before the catalog opens a tester has
#            no other app, Books is the one whose folder File Transfer shows,
#            and Files is the one that has the whole card
#   CARD     a card's folder with its ZyperOS in it: a written card, or the
#            usr/share/zyperos/card of an image's root laid out before it is
#            packed again, which a card's first start copies onto the card
#
# Only a test card: the version is read from the card's own ZyperOS/VERSION
# and has to end in -test.N, as 1.1.3-test.1 or 1.1.3-r36s-test.2. A release,
# a release candidate (-rc.N), a kit (-kit.N) and any other name are refused,
# and nothing is written. A card with test.N is also what the launcher and
# launch.sh call a test build, where apps open before the first one was
# started on that handheld (docs/apps.md).
#
# --version says by its end alone whether VERSION may carry it (0) or not (1):
# plastron's scripts/release.sh and scripts/release-qemu.sh ask it of an image
# that has the app's folder.
#
# make check-limit-test runs all of it (tools/limit-test-check.sh).
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
die() { echo "limit-test-card: $*" >&2; exit 1; }

# The whole text at once: grep alone would take a line of several
test_version() {
	case $1 in
	*[!a-z0-9.-]* | *-rc | *-rc[.0-9]* | *-rc-* | *-kit | *-kit[.0-9]* | *-kit-*) return 1 ;;
	esac
	printf '%s\n' "$1" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+-([a-z0-9]+([.-][a-z0-9]+)*-)?test\.[0-9]+$'
}

[ $# = 2 ] || { echo "usage: tools/limit-test-card.sh PACK CARD | --version VERSION" >&2; exit 2; }
if [ "$1" = --version ]; then
	test_version "$2" || die "\"$2\" is no test card's version (-test.N): Limit Test is on no other"
	exit 0
fi
PACK=$1 CARD=$2
[ -f "$PACK" ] || die "no pack $PACK (sh sdk/bin/zyper pack tools/limit-test makes it)"
[ -f "$CARD/ZyperOS/VERSION" ] || die "$CARD has no ZyperOS/VERSION: is it a card's folder?"
VERSION=$(cat "$CARD/ZyperOS/VERSION")
test_version "$VERSION" || die "$CARD is ZyperOS \"$VERSION\", no test card (-test.N): Limit Test goes on no other. Nothing was written"

# The pack is a whole one by the SDK's own check, and one of the three apps':
# its manifest and icon are the ones here, byte for byte
T=$(mktemp -d "${TMPDIR:-/tmp}/limit-test-card.XXXXXX")
DONE=
on_exit() {
	exit_rc=$?
	rm -rf "$T"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "limit-test-card: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap on_exit EXIT
sh "$ROOT/sdk/bin/zyper" check "$PACK" > "$T/said" 2>&1 || { cat "$T/said" >&2; die "$PACK does not pass zyper check. Nothing was written"; }
UNSQ=${ZYPER_UNSQUASHFS:-$(command -v unsquashfs || true)}
for d in /opt/homebrew/opt/squashfs/bin /usr/local/opt/squashfs/bin /usr/sbin /sbin /usr/local/sbin; do
	[ -z "$UNSQ" ] && [ -x "$d/unsquashfs" ] && UNSQ=$d/unsquashfs
done
"$UNSQ" -no-progress -no-xattrs -d "$T/pack" "$PACK" > /dev/null 2>&1 || die "$PACK cannot be laid out"
ASKS=
if grep -qx 'id books' "$T/pack/zyper.manifest"; then NAME=Books ID=books OURS=$ROOT/apps/reader
elif grep -qx 'id files' "$T/pack/zyper.manifest"; then NAME=Files ID=files OURS=$ROOT/apps/files ASKS=card
else NAME="Limit Test" ID=limit-test OURS=$ROOT/tools/limit-test; fi
for f in zyper.manifest icon.png; do
	cmp -s "$T/pack/$f" "$OURS/$f" || die "$PACK is not this tree's $NAME: its $f is another. Nothing was written"
done
# plastron's scripts know a test card's image by Limit Test's folder
[ $ID = limit-test ] || [ -f "$CARD/Apps/limit-test/app.zyper" ] || die "$CARD has no Limit Test yet: that one first. Nothing was written"
# What it asks for, a word a line, is what is known here: the card for Files,
# as a file manager is, and nothing for the two others
[ "$(sed -n 's/^asks \([^ ]*\).*/\1/p' "$OURS/zyper.manifest")" = "$ASKS" ] || die "$NAME asks for something else now, and nobody was asked. Nothing was written"

# As zyper push leaves a pack: from-card first, allowed last, with what the app
# asks for (whoever puts Files on a card gives it the card). Each file whole under its own name. cat, not
# cp: a Mac's cp takes a file's attributes along, as ._ files on a card
D=$CARD/Apps/$ID
mkdir -p "$D"
rm -f "$D/allowed"
: > "$D/from-card"
put() { cat "$1" > "$D/$2.part" && cmp -s "$1" "$D/$2.part" && mv -f "$D/$2.part" "$D/$2" || die "$D/$2 could not be written"; }
put "$PACK" app.zyper
put "$T/pack/zyper.manifest" zyper.manifest
put "$T/pack/icon.png" icon.png
[ -z "$ASKS" ] || echo "$ASKS" > "$T/allowed"
[ -n "$ASKS" ] || : > "$T/allowed"
put "$T/allowed" allowed
sync
echo "limit-test-card: $NAME is in $D (ZyperOS $VERSION)"
DONE=1

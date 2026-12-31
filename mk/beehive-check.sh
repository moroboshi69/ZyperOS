#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The built packer, beehive, on a game folder it makes itself and on a disc of
# its own tests: a game is never lost to its own pack, and nothing but a whole
# pack ever has a pack's name.
#
#   sh mk/beehive-check.sh BEEHIVE FIXTURES
#       BEEHIVE   the binary (linux/arm64, static)
#       FIXTURES  its source's packager/tests/fixtures (test-segacd.chd)
#
# mk/build-beehive.sh runs it on the binary it builds, before installing it,
# in the image that built it. A few seconds.
set -e
BIN=${1:?the beehive binary}
FIX=${2:?the folder of its test discs}
IMAGE=$(sed -n 's/^IMAGE=//p' "$(dirname "$0")/build-beehive.sh")
BIN=$(cd "$(dirname "$BIN")" && pwd)/$(basename "$BIN")
FIX=$(cd "$FIX" && pwd)

# /card: a card with 256 KB of room, less than the test game's pack needs
docker run --rm --platform linux/arm64 --tmpfs /card:size=256k --tmpfs /w \
	-v "$BIN:/beehive:ro" -v "$FIX:/fx:ro" "$IMAGE" sh -c '
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; sed "s/^/       /" /w/out 2>/dev/null; fails=$((fails + 1)); }
sums() { (cd "$1" && find . -type f | sort | xargs sha256sum); }

/beehive make-test-pack /w/g >/w/out 2>&1 || bad "make-test-pack"
cp /fx/test-segacd.chd /w/g/disc.chd
B=/w/g/beehive-test
[ -f $B.sfc ] && [ -f $B.msu ] && [ -f $B-1.pcm ] || bad "the test game has not the files this looks for"
sums /w/g > /w/before

# A pack over each file of its own game, by every way to name it
mkdir /w/links
ln -s $B.msu /w/links/link.hive
ln $B.sfc /w/links/hard.hive 2>/dev/null || cp -l $B.sfc /w/links/hard.hive
ln -s /w/g /w/links/dir
ln -s /w/g/disc.chd /w/links/disc.hive
refused() {   # game, output, what it is
	if /beehive pack "$1" -o "$2" >/w/out 2>&1; then bad "$3: the pack was made"; return; fi
	grep -q "own file" /w/out || { bad "$3: refused with other words"; return; }
	sums /w/g > /w/after
	cmp -s /w/before /w/after && ok "$3: refused, the game untouched" || bad "$3: the game changed"
}
refused $B.msu $B.sfc "over its ROM"
refused $B.msu $B.msu "over its data file"
refused $B.msu $B-1.pcm "over a track"
refused $B.msu /w/links/../g/beehive-test.msu "over its data file by another path"
refused $B.msu /w/links/dir/beehive-test.sfc "over its ROM through a linked folder"
refused $B.msu /w/links/link.hive "over a link to its data file"
refused $B.msu /w/links/hard.hive "over a hard link to its ROM"
refused /w/g/disc.chd /w/g/disc.chd "a disc over itself"
refused /w/g/disc.chd /w/links/disc.hive "a disc over a link to itself"

# A pack where there is room is made, checked, and is all there is
mkdir /w/room
/beehive pack $B.msu -o /w/room/Game.hive >/w/out 2>&1 && /beehive verify /w/room/Game.hive >>/w/out 2>&1 &&
	[ "$(ls -A /w/room)" = Game.hive ] && ok "a pack elsewhere is made and is whole" || bad "a pack elsewhere"
/beehive pack $B.msu -o /w/room/Game.hive >/w/out 2>&1 && /beehive verify /w/room/Game.hive >>/w/out 2>&1 &&
	ok "made again over the older pack" || bad "over an older pack"

# On a full card: an error, the older pack as it was, nothing else left
echo older > /card/Game.hive
if /beehive pack $B.msu -o /card/Game.hive >/w/out 2>&1; then bad "a pack on a card with no room for it"
elif [ "$(cat /card/Game.hive)" = older ] && [ "$(ls -A /card)" = Game.hive ]; then
	ok "a full card: an error, the older pack untouched, nothing left behind"
else bad "a full card left: $(ls -A /card)"; fi

# Stopped dead while it packs: no pack by that name, and the next run cleans up
mkdir /w/stop
/beehive pack $B.msu -o /w/stop/Game.hive >/w/out 2>&1 &
pid=$!
n=0
until [ -d /w/stop/Game.hive.tracks ] || [ $n -gt 500 ]; do n=$((n + 1)); sleep 0.01; done
kill -9 $pid 2>/dev/null; wait $pid 2>/dev/null
[ -e /w/stop/Game.hive ] && bad "stopped, it left a pack: $(ls -A /w/stop)" || ok "stopped, it leaves no pack"
/beehive pack $B.msu -o /w/stop/Game.hive >/w/out 2>&1 && [ "$(ls -A /w/stop)" = Game.hive ] &&
	ok "and the next run leaves the pack alone there" || bad "the next run left: $(ls -A /w/stop)"

[ $fails = 0 ] || { echo "beehive-check: $fails failed"; exit 1; }
'

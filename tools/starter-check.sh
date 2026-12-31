#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-starter: the free games of a new card. The list
# (res/starter/games.txt) is whole and each game has a cover and a silent clip,
# or a line that says why it has none, and no cover or clip is left over; every board's
# card image has them in root B; and the first start's copy (zyperos.init's
# starter_dev, starter_find and starter_copy, taken from the init as it
# ships) over made-up cards, with mount and umount stood in for: a new card
# gets them, a card with games or settings never does, a copy cut short is
# done again, and a slot that holds a system leaves the card without them. And
# a card the Installer made, through the init's whole start.
set -u
INIT=plastron/buildroot/package/zyperos/zyperos.init
LIST=res/starter/games.txt
D=build-native/starter
fails=0
ok() { echo "  ok   $*"; }
bad() { echo "  FAIL $*"; fails=$((fails + 1)); }

rm -rf "$D"; mkdir -p "$D"
n=0
N=res/starter/licenses
while IFS='|' read -r kind folder file bytes sha author license source notice; do
	[ "$kind" = game ] || continue
	n=$((n + 1))
	[ -n "$source" ] && [ "${#sha}" = 64 ] && [ "$bytes" -gt 0 ] || bad "$file: a field is missing"
	[ -f "res/starter/covers/${file%.*}.png" ] || bad "$file: no cover"
	clip=$(grep -F "video|$folder|${file%.*}.mp4|" "$LIST"); none=$(grep -F "noclip|$folder|$file|" "$LIST")
	if [ -n "$none" ]; then
		[ -z "$clip" ] || bad "$file: a clip and a noclip line"
		[ -n "${none##*|}" ] || bad "$file: noclip gives no reason"
	else
		echo "$clip" | grep -qE '\|[1-9][0-9]*\|[0-9a-f]{64}$' || bad "$file: no clip, or its size or sum is missing"
	fi
	grep -q "^sys|[^|]*|$folder|" config/systems.cfg || bad "$file: no system has the folder $folder"
	grep -qF "$source" THIRD-PARTY-LICENSES.md || bad "$file: $source is not in THIRD-PARTY-LICENSES.md"
	# Its notice: each license of the list with its text whole, its page, and
	# for a license that asks for it the source of this exact version
	if [ -z "$notice" ] || [ ! -f "$N/$notice" ]; then bad "$file: no license notice in $N"; continue; fi
	[ "$notice" = "${file%.*}.txt" ] || bad "$file: its notice is named $notice"
	grep -qF "$source" "$N/$notice" || bad "$notice: does not name its page, $source"
	grep -qF "in Licenses/Free Games/$notice." "$N/$notice" || bad "$notice: does not say where its whole text is"
	for l in $(echo "$license" | tr ',' ' '); do
		case $l in
		GPL-3.0) t='@include LICENSE' ;;
		AGPL-3.0 | MPL-2.0 | CC-BY-4.0 | CC-BY-SA-4.0) t="@include LICENSES/$l.txt" ;;
		MIT) t='The above copyright notice and this permission notice shall be included in all' ;;
		Zlib) t='misrepresented as being the original software.' ;;
		BSD-3-Clause) t='  * Redistributions in binary form must reproduce the above copyright' ;;
		WTFPL) t='  0. You just DO WHAT THE FUCK YOU WANT TO.' ;;
		*) t=; bad "$file: a license this check does not know, $l" ;;
		esac
		[ -z "$t" ] || grep -qF -- "$t" "$N/$notice" || bad "$notice: no text of $l"
		case $l in
		*GPL-* | MPL-*) grep -q '^Source of this version: https://' "$N/$notice" || bad "$notice: no source of this version, which $l asks for" ;;
		esac
	done
done < "$LIST"
for f in "$N"/*.txt; do
	grep -q "^game|.*|${f##*/}\$" "$LIST" || bad "$f: a notice of no game in the list"
done
grep -h '^@include ' "$N"/*.txt | sort -u | while read -r _ f; do [ -s "$f" ] || echo "$f"; done > "$D/missing"
[ ! -s "$D/missing" ] || bad "a license text is missing: $(cat "$D/missing")"
sh mk/starter.sh --licenses "$D/lic" && [ "$(ls "$D/lic/Licenses/Free Games" | wc -l | tr -d ' ')" = "$n" ] &&
	! grep -rq '^@include' "$D/lic" && grep -q 'END OF TERMS AND CONDITIONS' "$D/lic/Licenses/Free Games/Annalog.txt" &&
	ok "each game's notice, with its license's whole text" || bad "mk/starter.sh --licenses"
# Nothing left of a game that went: a cover or a clip no game in the list has,
# and, where the clips are (vendor/ is not in git), none has a sound track
for c in res/starter/covers/*.png; do
	c=${c##*/}; awk -F'|' -v s="${c%.png}" '$1 == "game" { f = $3; sub(/\.[^.]*$/, "", f); if (f == s) x = 1 } END { exit !x }' "$LIST" || bad "$c: a cover of no game in the list"
done
while IFS='|' read -r kind folder file rest; do
	case $kind in
	video) stem=${file%.*}; grep -qF "game|$folder|$stem." "$LIST" || bad "$file: a clip of no game in the list" ;;
	noclip) grep -qF "game|$folder|$file|" "$LIST" || bad "$file: noclip for no game in the list" ;;
	*) continue ;;
	esac
	clip=${VENDOR_DIR:-vendor}/starter/$folder/$file
	[ "$kind" = noclip ] || [ ! -f "$clip" ] || ! grep -aq mp4a "$clip" || bad "$file: the clip has sound"
done < "$LIST"
[ "$n" -gt 0 ] && ok "$n games in the list" || bad "no games in $LIST"

# One line takes a game out: a tree of its own, with made-up games
O=$D/off; mkdir -p "$O/mk" "$O/res/starter/covers" "$O/res/starter/licenses" "$O/vendor/starter/NES"
cp mk/starter.sh "$O/mk/"
for g in One "Two (U)"; do
	echo "$g" > "$O/vendor/starter/NES/$g.nes"; echo "clip $g" > "$O/vendor/starter/NES/$g.mp4"
	echo png > "$O/res/starter/covers/$g.png"; echo "$g's license" > "$O/res/starter/licenses/$g.txt"
	for f in "game|$g.nes" "video|$g.mp4"; do
		v="$O/vendor/starter/NES/${f#*|}"
		printf '%s|NES|%s|%s|%s' "${f%%|*}" "${f#*|}" "$(wc -c < "$v" | tr -d ' ')" "$({ sha256sum "$v" 2> /dev/null || shasum -a 256 "$v"; } | cut -d' ' -f1)"
		[ "${f%%|*}" = game ] && echo "|A|MIT|x|$g.txt" || echo
	done
done > "$O/res/starter/games.txt"
sh "$O/mk/starter.sh" "$O/both" && [ "$(find "$O/both" -type f | wc -l | tr -d ' ')" = 9 ] && ok "two games laid out, each with its notice" ||
	bad "two games: $(find "$O/both" -type f | tr '\n' ' ')"
# An image build asks for them first: all there, one missing, one that is another
sh "$O/mk/starter.sh" --have 2> /dev/null && ok "every file there: the build goes on" || bad "--have says no with every file there"
mv "$O/vendor/starter/NES/One.mp4" "$O/One.mp4"
sh "$O/mk/starter.sh" --have 2> "$O/said" && bad "--have says yes with a clip missing" ||
	{ grep -q 'One.mp4 is missing' "$O/said" && grep -q 'starter.sh --fetch' "$O/said" && ok "a missing file stops the build, with how to get it" || bad "--have: $(cat "$O/said")"; }
echo "clip Onf" > "$O/vendor/starter/NES/One.mp4"
sh "$O/mk/starter.sh" --have 2> /dev/null && bad "--have says yes to a file that is not the one pinned" || ok "nor does another file pass"
mv "$O/One.mp4" "$O/vendor/starter/NES/One.mp4"
at() { awk -v w="$2" 'index($0, w) { print NR; exit }' "$1"; }
[ "$(at plastron/Makefile 'mk/starter.sh --have')" -gt "$(at plastron/Makefile 'cores:')" ] && [ -n "$(at tools/release.sh 'mk/starter.sh --have')" ] &&
	[ "$(at tools/release.sh 'mk/starter.sh --have')" -lt "$(at tools/release.sh 'make -C "$PLASTRON" "release-$d"')" ] ||
	bad "an image build does not ask for the free games first"
echo 'off|NES|Two (U).nes|asked for' >> "$O/res/starter/games.txt"
rm "$O/vendor/starter/NES/Two (U).nes"
sh "$O/mk/starter.sh" "$O/one" && [ -z "$(find "$O/one" -name 'Two*')" ] && ! grep -q 'Two' "$O/one/starter.txt" &&
	[ -f "$O/one/Roms/NES/One.nes" ] && [ -f "$O/one/Licenses/Free Games/One.txt" ] && ok "one line takes a game out, with all that is its own" ||
	bad "an off line: $(find "$O/one" -type f | tr '\n' ' ')"
rm "$O/res/starter/licenses/One.txt"
sh "$O/mk/starter.sh" "$O/none" 2> /dev/null && bad "a game with no notice was laid out" || ok "no notice, no card"

# The slot's squashfs names the compressor every board's kernel reads: the
# root's own, LZ4. Named zlib (mksquashfs's own), QEMU's kernel refused it.
grep -q -- '-comp lz4' plastron/buildroot/board/zyperos/post-image-slots.sh || bad "starter.squashfs is not LZ4"
for c in plastron/buildroot/configs/*_defconfig; do
	grep -q '^BR2_ROOTFS_POST_IMAGE_SCRIPT=' "$c" || continue
	grep -q '^BR2_TARGET_ROOTFS_SQUASHFS4_LZ4=y' "$c" || bad "$c: its root is not LZ4, so its kernel may not read the starter games"
done
for f in plastron/buildroot/board/*/genimage.cfg; do
	grep -q 'partition .*root.*-b {' "$f" || continue
	sed -n '/partition .*root.*-b {/,/}/p' "$f" | grep -q 'image = "starter.squashfs"' || bad "$f: root B has no starter games"
done

for f in starter_dev starter_find starter_copy; do
	sed -n "/^$f() {\$/,/^}\$/p" "$INIT" > "$D/$f.sh"
	[ -s "$D/$f.sh" ] || bad "no $f in $INIT"
done

mkdir -p "$D/slot/Roms/NES/.media" "$D/system-slot/usr"
echo rom > "$D/slot/Roms/NES/A game.nes"; echo png > "$D/slot/Roms/NES/.media/A game.png"
mkdir -p "$D/slot/Licenses/Free Games"; echo notice > "$D/slot/Licenses/Free Games/A game.txt"
mkdir -p "$D/slot/Roms/GB/.media"; echo rom2 > "$D/slot/Roms/GB/Two.gb"; echo clip > "$D/slot/Roms/GB/.media/Two.mp4"
printf 'game|NES|A game.nes|4|aa|A|MIT|x\ngame|GB|Two.gb|5|bb|B|MIT|x\nvideo|GB|Two.mp4|5|cc\n' > "$D/slot/starter.txt"
printf 'part-root-a 2\npart-root-b 4\n' > "$D/system"

# run CARD SLOT: what seed does for a card at its first start; CUT=1 stops
# the copy as a power cut would, before the list; FULL=1 has the card refuse
# the list, once the games are on it
run() {
	(
		CARD=$D/$1 SLOT=$D/$2 STARTER=$D/mnt SYSTEM_FILE=$D/system KMSG=$D/log MOUNTS=$D/mounts
		STARTER_DUE=$CARD/.plastron/starter-due
		echo "/dev/mmcblk0p3 $CARD exfat rw 0 0" > "$MOUNTS"
		mount() { for a in "$@"; do case $a in /dev/*) echo "$a" > "$D/mounted" ;; esac; done; rm -rf "$STARTER"; cp -R "$SLOT" "$STARTER"; }
		umount() { rm -rf "$STARTER"; mkdir -p "$STARTER"; }
		setup_mark() { :; }
		sync() { [ -z "${CUT:-}" ] || [ ! -d "$CARD/Roms" ] || exit 9; }
		cp() { case "$*" in *starter.txt) [ -z "${FULL:-}" ] || return 1 ;; esac; command cp "$@"; }
		for f in starter_dev starter_find starter_copy; do . "$D/$f.sh"; done
		starter_find && starter_copy
	) 2> /dev/null
}
has() { [ -f "$D/$1/Roms/NES/A game.nes" ] && [ -f "$D/$1/Roms/NES/.media/A game.png" ] && [ -f "$D/$1/.userdata/shared/starter.txt" ] && [ -f "$D/$1/Licenses/Free Games/A game.txt" ]; }

mkdir -p "$D/new"; run new slot
has new && [ ! -e "$D/new/.plastron/starter-due" ] && ok "a new card gets them" || bad "a new card did not get them"
[ "$(cat "$D/mounted")" = /dev/mmcblk0p4 ] && ok "from root B" || bad "mounted $(cat "$D/mounted")"
rm -r "$D/new/Roms/NES"; run new slot
[ ! -e "$D/new/Roms/NES" ] && ok "deleted, they do not come back" || bad "they came back"

mkdir -p "$D/own/Roms/NES"; echo mine > "$D/own/Roms/NES/A game.nes"; run own slot
[ "$(cat "$D/own/Roms/NES/A game.nes")" = mine ] && [ ! -e "$D/own/.userdata" ] && ok "a card with games is left alone" || bad "a card with games was written to"
mkdir -p "$D/set/.userdata/shared"; run set slot
[ ! -e "$D/set/Roms" ] && ok "a card with settings is left alone" || bad "a card with settings was written to"

mkdir -p "$D/log-only/.userdata/pixel2/logs"; run log-only slot
has log-only && ok "a crash report from before the first start does not make a card used" || bad "a crash report kept a new card from its games"

mkdir -p "$D/full"; FULL=1; run full slot; FULL=
[ -z "$(find "$D/full/Roms" "$D/full/Licenses" -type f)" ] && [ ! -e "$D/full/.plastron/starter-due" ] && ok "a copy that fails takes back its files, and is not due again" || bad "a failed copy left games or stayed due"

mkdir -p "$D/cut"; CUT=1; run cut slot; CUT=   # not CUT=1 run: a POSIX sh keeps that after a function
[ -e "$D/cut/.plastron/starter-due" ] && [ ! -e "$D/cut/.userdata/shared/starter.txt" ] || bad "the cut copy did not stay due"
run cut slot; has cut && ok "a copy cut short is done again" || bad "a copy cut short was not done again"

mkdir -p "$D/sys"; run sys system-slot
[ ! -e "$D/sys/Roms" ] && [ ! -e "$D/sys/.plastron/starter-due" ] && ok "a slot with a system: none, and not tried again" || bad "a slot with a system"

# A card the Installer made: ZyperOS is whole on it, the player's own files may
# be there, and .plastron/starter-due says "installer". The init as it ships,
# its paths moved to a scratch folder, through its own start: the launch.sh of
# the card writes down which games were there when it ran. CUT=n is the power
# going at the n-th write: a cp or an mv done by half, or a sync.
L=$PWD/$D/late; mkdir -p "$L/bin" "$L/seed/ZyperOS"
export L CUT=0 ROOM=999999 NOWRITE= REAL=$PATH
printf 'part-root-a 2\npart-root-b 4\n' > "$L/system"
echo "/dev/mmcblk0p3 $L/card exfat rw 0 0" > "$L/mounts"
cat > "$L/bin/cutnow" <<'S'
#!/bin/sh
read -r n < "$L/writes"; n=$((n + 1)); echo $n > "$L/writes"
[ "$n" = "$CUT" ]
S
cat > "$L/bin/off" <<'S'
#!/bin/sh
read -r p < "$L/pid"; kill -9 "$p"
S
cat > "$L/bin/sync" <<'S'
#!/bin/sh
cutnow && off
exit 0
S
cat > "$L/bin/cp" <<'S'
#!/bin/sh
[ -z "$NOWRITE" ] || exit 1
if cutnow; then
	PATH=$REAL cp "$@"
	for to; do :; done
	# Each file there, its end not
	find "$to" -type f | while read -r f; do printf ha > "$f"; done
	off
	exit 1
fi
PATH=$REAL cp "$@"
S
cat > "$L/bin/mv" <<'S'
#!/bin/sh
case $* in *"$L/card"*) cutnow && { off; exit 1; } ;; esac
PATH=$REAL mv "$@"
S
cat > "$L/bin/mount" <<'S'
#!/bin/sh
for to; do :; done
# Only here: the start's other mount is the computer's own /sys/fs/cgroup
case $to in "${L:?}"/*) ;; *) exit 0 ;; esac
echo mount >> "$L/mounted"
rm -rf "${to:?}"; PATH=$REAL cp -R "$L/slot" "$to"
S
cat > "$L/bin/umount" <<'S'
#!/bin/sh
case $1 in "${L:?}"/*) rm -rf "${1:?}"; mkdir -p "$1" ;; esac
S
cat > "$L/bin/df" <<'S'
#!/bin/sh
echo "card 1 1 $ROOM 1% x"
S
chmod +x "$L/bin/"*
sed -e "s|/tmp/|@TMP@|g" -e "s|/run/|@TMP@|g" -e "s|^CARD=.*|CARD=$L/card|" -e "s|^SEED=.*|SEED=$L/seed|" \
	-e "s|/etc/zyperos/system|$L/system|" -e "s|/proc/mounts|$L/mounts|g" -e "s|/dev/kmsg|$L/kmsg|g" \
	-e "s|/usr/sbin/|$L/none/|g" -e "s|/etc/default/|$L/none/|g" -e "s|/usr/lib/zyperos/|$L/none/|g" \
	-e "s|@TMP@|$L/tmp/|g" "$INIT" > "$L/init"
late_card() { # DUE'S WORD
	rm -rf "${L:?}/card" "${L:?}/slot"; cp -R "$D/slot" "$L/slot"; : > "$L/mounted"
	mkdir -p "$L/card/ZyperOS" "$L/card/.plastron"
	echo 1.1.3 > "$L/card/ZyperOS/VERSION"
	printf 'find "%s/card/Roms" -type f 2> /dev/null | grep -c . > "%s/ran.new"; mv "%s/ran.new" "%s/ran"\n' "$L" "$L" "$L" "$L" > "$L/card/ZyperOS/launch.sh"
	[ $# = 0 ] || echo "$1" > "$L/card/.plastron/starter-due"
}
late() { # one start
	rm -rf "${L:?}/tmp"; rm -f "$L/ran"; mkdir -p "$L/tmp"; echo 0 > "$L/writes"; : > "$L/kmsg"
	{ PATH="$L/bin:$PATH" sh -c 'echo $$ > "$L/pid"; exec sh "$L/init" start'; } 2> "$L/err"
	[ "$CUT" != 0 ] || for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do [ -s "$L/ran" ] && break; sleep 0.1; done
	ran=$(cat "$L/ran" 2> /dev/null)
}
due() { [ -e "$L/card/.plastron/starter-due" ]; }
as_slot() { diff -r "$L/slot/Roms" "$L/card/Roms" > /dev/null && diff -r "$L/slot/Licenses" "$L/card/Licenses" > /dev/null &&
	cmp -s "$L/slot/starter.txt" "$L/card/.userdata/shared/starter.txt" && [ ! -e "$L/card/.plastron/starter-new" ]; }

late_card; late
[ "$ran" = 0 ] && [ ! -s "$L/mounted" ] && [ ! -e "$L/card/Roms" ] && ok "a whole card that asks for nothing: started, nothing read or copied" || bad "a whole card without the file was touched"
late_card ""; late
[ "$ran" = 0 ] && [ ! -s "$L/mounted" ] && [ ! -e "$L/card/Roms" ] && ok "nor does the empty file of a copy cut short ask there" || bad "an empty starter-due brought games to a whole card"

late_card installer; late; writes=$(cat "$L/writes")
[ "$ran" = 4 ] && as_slot && ! due && ok "the Installer's card has them before the launcher starts" || bad "the Installer's card: $ran files when the launcher started; $(cat "$L/kmsg")"
[ "$(cat "$L/tmp/splash-copy" 2> /dev/null)" = "setup $L/card - " ] && ok "with the splash's line and bar" || bad "the splash was not asked, or for ZyperOS's files too"
rm -rf "${L:?}/card/Roms/NES"; late
[ ! -e "$L/card/Roms/NES" ] && [ "$ran" = 2 ] && ok "deleted there, they do not come back" || bad "deleted from the Installer's card, they came back"
echo installer > "$L/card/.plastron/starter-due"; late
[ ! -e "$L/card/Roms/NES" ] && ! due && ok "nor when a cut brought the file back" || bad "the file back from a cut brought deleted games back"

late_card installer; mkdir -p "$L/card/Roms/NES"; echo mine > "$L/card/Roms/NES/A game.nes"; echo own > "$L/card/Roms/NES/Own.nes"; late
[ "$(cat "$L/card/Roms/NES/A game.nes" "$L/card/Roms/NES/Own.nes" | tr -d '\n')" = mineown ] && [ -f "$L/card/Roms/GB/Two.gb" ] && ! due &&
	ok "the player's own files stay, one of the same name too" || bad "a file of the player's changed, or the other games did not come"

late_card installer; echo mine > "$L/mine"; mkdir -p "$L/card/Roms/NES"; cp "$L/mine" "$L/card/Roms/NES/A game.nes"
ROOM=100; late; ROOM=999999
[ "$ran" = 1 ] && due && [ ! -e "$L/card/.userdata" ] && ok "a full card starts, with nothing copied" || bad "a full card: '$ran' when started"
NOWRITE=1; late; NOWRITE=
[ "$ran" = 1 ] && due && cmp -s "$L/mine" "$L/card/Roms/NES/A game.nes" && [ ! -e "$L/card/.plastron/starter-new" ] && ok "so does one that takes no write, the player's file as it was" || bad "a card that takes no write: '$ran'"
late; [ -f "$L/card/Roms/GB/Two.gb" ] && ! due && ok "once there is room, it gets them" || bad "with room again it did not get them"

# The power cut at every write of the copy, one after another
n=1 cuts=0
while [ $n -le "${writes:-0}" ]; do
	late_card installer; CUT=$n; late; CUT=0
	[ -z "$ran" ] || bad "cut at write $n: the launcher started"
	for f in "Roms/NES/A game.nes" "Roms/GB/Two.gb" "Licenses/Free Games/A game.txt" .userdata/shared/starter.txt; do
		s=$L/slot/$f; [ "$f" != .userdata/shared/starter.txt ] || s=$L/slot/starter.txt
		[ ! -e "$L/card/$f" ] || cmp -s "$s" "$L/card/$f" || bad "cut at write $n: half of $f"
	done
	late; as_slot && [ "$ran" = 4 ] && ! due && cuts=$((cuts + 1)) || bad "cut at write $n: the next start did not finish it"
	n=$((n + 1))
done
[ "$cuts" -ge 8 ] && [ "$cuts" = "$writes" ] && ok "the power cut at each of its $cuts writes: no half game, and the next start does the rest" || bad "$cuts of ${writes:-0} cuts made good"

# ZyperOS gone from such a card: the image's comes back, and the games by the
# way that leaves the player's files alone
late_card installer; rm "$L/card/ZyperOS/launch.sh"; mkdir -p "$L/card/Roms/NES"; echo mine > "$L/card/Roms/NES/A game.nes"
echo "echo seeded > '$L/ran'" > "$L/seed/ZyperOS/launch.sh"; late
[ "$ran" = seeded ] && [ "$(cat "$L/card/Roms/NES/A game.nes")" = mine ] && [ -f "$L/card/Roms/GB/Two.gb" ] && ! due &&
	ok "with ZyperOS gone from it too" || bad "the Installer's card without ZyperOS: '$ran'"

[ "$fails" = 0 ] && echo "check-starter: ok" || { echo "check-starter: $fails failed"; exit 1; }

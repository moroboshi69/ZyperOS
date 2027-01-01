#!/bin/sh
# quickload [begin]: may this handheld start by the quick loader, and then its record (zyquick).
#
# The card holds two loaders. The first loader takes today's, copy 1 at sector 16384, on every board, and copy 2 at 18432 when copy 1's first
# sector holds no loader. The quick one sleeps at 26624, the place after those two. A card is switched on by taking away the
# first sector of both, and off by putting back copy 1's and then copy 2's, from copy 3. A power cut between the two leaves one of today's
# copies in front of the quick loader. Nothing is written from 24576 on, where BL31's two copies lie
#   begin   from the launcher, ten seconds after its start, once a start: counts the starts that came this far; the third one switches on.
#           The switch is a trial: the quick loader gets one start, puts copies 2 and 1 back by itself before anything else, and only when that
#           start came home does begin take both away for good. A start that hangs is followed by one of today's loader
#           With the quick loader running on a card that may not have it (any more): off
#   (none)  from lastoff, at the end of every session, after the last write to the boot partition: the record for the next start
# Every board of the R36S's family may have it: what it needs is the chip and the memory it was built for, asked of the chip itself, and a card
# whose loaders are whole. r36s-boot.txt holds it off with zy_quick=0, and with the lines that board() names. The log says why a card has it not.
# quick.txt on the boot partition: "starts N", "trial", "on", "other SUM" (the loader area is not the one of the version with these quick.sums: not looked
# at again by that version), or "never" and why. A record is written only with "on", and with anything else a running quick loader gives way.
# BOARDS: the one line that says which boards get it: "all", or their names as MENU > Help > Report a Bug has them (zyperos.board= in the kernel's
# line: v21, clone:v2p1, panel:plus), with "none" for a card that names no board. A board that is taken off goes back to today's loader by itself
D=${CARD:-/dev/mmcblk0} L=${LIB:-/usr/lib/zyperos} M=${BOOTMNT:-/run/quickload} PROC=${PROC:-/proc} DROP=${DROP:-/proc/sys/vm/drop_caches} DEVMEM=${DEVMEM:-devmem}
LOCK=${LOCK:-/run/zyperos-boot.lock} RUN=${RUN:-/run/quickload.began} UNIT=${UNIT:-/sys/block/mmcblk0/device/preferred_erase_size}
NEED=3 BOARDS="all"
say() { echo "quickload: $*"; }
not_on() { say "not switched on: $*"; }
rd() { dd if="$D" bs=512 skip="$1" count="$2" 2> /dev/null; }
sum() { rd "$1" "$2" | sha256sum | cut -c1-64; }
want() { sed -n "s/^$1 \([0-9a-f]*\)\$/\1/p" "$L/quick.sums"; }
fresh() { sync; echo 3 > "$DROP"; }	# read from the card, not from memory
loader() { [ "$(rd "$1" 1 | head -c 6)" = LOADER ]; }

# The chip and its memory, asked from their registers as the loader asks (zyquick_known): a plain RK3326 with DDR3. No answer is a no
chip() {
	c=$($DEVMEM 0xff630004 32 2> /dev/null) x=$($DEVMEM 0xff010208 32 2> /dev/null) y=$($DEVMEM 0xff01020c 32 2> /dev/null)
	[ -n "$c" ] && [ -n "$x" ] && [ -n "$y" ] || return 1
	[ $((c >> 14 & 3)) != 3 ] && [ $((x >> 13 & 7 | (y >> 12 & 3) << 3)) = 3 ]
}
# The card's write unit. From 8 MB on, 16384 and 26624 lie in one, and a card that loses it loses both loaders. No answer is a no
unit() { u=$(cat "$UNIT" 2> /dev/null); case $u in ''|*[!0-9]*) return 1 ;; esac; [ "$u" -gt 0 ] && [ "$u" -lt 8388608 ]; }
# Is it for this board (BOARDS), and what the card's own file says. The file has to be read first: one that is missing, empty or
# cut has no zy_quick=0 either, and would let in what its owner holds off. Each card's file has the line of the board's name, commented out or not, as
# its last. A tree or a part made by hand is its owner's to try, by the boot script. On a board with zy_pmicrst=0 the chip's reset line is wired
# otherwise, and the quick loader arms it in its trial
board() {
	pick=$(tr -d '\r' 2> /dev/null < "$M/r36s-boot.txt") || { why="r36s-boot.txt did not read"; return 1; }
	echo "$pick" | grep -q '^#*zy_board_id=' || { why="r36s-boot.txt is not whole: it has no zy_board_id line"; return 1; }
	why=$(echo "$pick" | grep -E '^[[:space:]]*(zy_quick=[[:space:]]*0|zy_pmicrst=[[:space:]]*0|(zy_dtb|zy_overlay)=.)' | head -n 1)
	[ -z "$why" ] || { why="r36s-boot.txt says $why"; return 1; }
	id=$(tr ' ' '\n' < "$PROC/cmdline" | sed -n 's/^zyperos\.board=//p' | tail -n 1); id=${id:-none}
	case " $BOARDS " in " all "|*" $id "*) ;; *) why="this version does not have it for the board $id"; return 1 ;; esac
}
with_boot() { # COMMAND: the boot partition under its one lock (ZyperOS's src/bootlock.h)
	exec 9> "$LOCK" || return 1
	i=0; while ! flock -n 9; do i=$((i + 1)); [ $i -lt 25 ] || return 1; usleep 200000; done
	mkdir -p "$M"; [ -n "${BOOTMNT:-}" ] || mount -t vfat -o ro,noatime "${D}p1" "$M" || { exec 9>&-; return 1; }
	"$@"; r=$?
	[ -n "${BOOTMNT:-}" ] || umount "$M"
	exec 9>&-; return $r
}
# All written so far is on the card itself. sync alone hands it over, and on FAT says nothing to a card that keeps writes for a while
forced() { sync; dd if=/dev/null of="$D" bs=512 count=0 conv=notrunc,fsync 2> /dev/null; }
note() {
	[ -n "${BOOTMNT:-}" ] || mount -o remount,rw,noatime "$M" || return 1
	echo "$1" > "$M/quick.new" && forced && mv "$M/quick.new" "$M/quick.txt"
	[ -n "${BOOTMNT:-}" ] || mount -o remount,ro "$M"
	forced
}
word() { cat "$M/quick.txt" 2> /dev/null; }
is_on() { [ "$(word)" = on ]; }
me() { sha256sum < "$L/quick.sums" | cut -c1-16; }

# Every place whole, by its sum: the first loader's BL31 twice, today's U-Boot in copies 3 and 4 and in copies 1 and 2 behind their first sector, and the
# quick loader at 26624
whole() {
	fresh
	for a in 24576 28672; do [ "$(sum $a 1024)" = "$(want bl31)" ] || return 1; done
	for a in 20480 22528; do [ "$(sum $a 2048)" = "$(want today)" ] || return 1; done
	for a in 16385 18433; do [ "$(sum $a 2047)" = "$(want today-rest)" ] || return 1; done
	[ "$(sum 26624 2048)" = "$(want quick)" ]
}
empty() { [ "$(sum "$1" 1)" = "$(want empty)" ]; }
clear() { dd if=/dev/zero of="$D" bs=512 seek="$1" count=1 conv=notrunc,fsync 2> /dev/null; fresh; empty "$1"; }
# The word that lets the quick loader start ONE time: its first act is to put the first sectors of copies 2 and 1 back (zyquick.c, q_trial)
trial() { printf ZYQTRIAL | dd of="$D" bs=512 seek=16384 count=1 conv=sync,notrunc,fsync 2> /dev/null; fresh; [ "$(sum 16384 1)" = "$(want trial)" ]; }
# One copy of today's loader again: copy 3's first sector at its own, or copy 4's. The one taken has to be whole, by quick.sums or by the other
# of the two (the loaders may be another version's), and its rest that of the copy. A copy that is whole is left as it is, and nothing is
# written over anything but an empty sector or the word above. 1: not ours, nothing written. 2: it did not read back
mend() { # COPY
	for c in 20480 22528; do
		loader $c || continue
		s=$(sum $c 2048); [ "$s" = "$(want today)" ] || [ "$(sum 20480 2048)" = "$(sum 22528 2048)" ] || continue
		[ "$(sum "$1" 2048)" != "$s" ] || return 0
		empty "$1" || [ "$(sum "$1" 1)" = "$(want trial)" ] || return 1
		[ "$(sum $(($1 + 1)) 2047)" = "$(sum $((c + 1)) 2047)" ] || return 1
		dd if="$D" of="$D" bs=512 skip=$c seek="$1" count=1 conv=notrunc,fsync 2> /dev/null
		fresh; [ "$(sum "$1" 2048)" = "$s" ] || return 2
		return 0
	done
	return 1
}
# Off: copy 1 first, so today's loader starts the card from that write on. NOTE is the word when it is done
back() { # NOTE
	fresh; mend 16384; r=$?
	# Copy 1 is not ours to mend: copy 2 alone starts today's loader too
	if [ $r = 1 ]; then say "copy 1 is not the one that was cleared: left alone"; mend 18432 && note "$1" && say "copy 2 is back"; return 1; fi
	[ $r = 0 ] || { note "never again: the write back at 16384 did not read back"; say "the write back at 16384 did not read back"; return 1; }
	mend 18432 || say "copy 2 is not the one that was cleared, or did not read back"
	note "$1"; say "the next start is today's loader's"
}
# Today's loader runs
count() {
	n=$(word)
	# It runs although the quick loader had its trial, or the power went before that: no second one. Both copies are to be whole again
	case "$n" in
	trial) fresh; mend 16384; mend 18432; note "never: the trial start did not come home"; say "the trial start did not come home: today's loader from now on"; return 1 ;;
	on) fresh; mend 16384; mend 18432; say "copy 1 is a loader again: left alone"; return 1 ;;
	esac
	board || { not_on "$why"; return 1; }
	case "$n" in "never"*) not_on "$n"; return 1 ;; "other $(me)") not_on "the loader area is not this version's"; return 1 ;; "starts "[0-9]) n=${n#starts } ;; *) n=0 ;; esac
	n=$((n + 1)); [ $n -ge $NEED ] || { note "starts $n"; return 1; }
	# Another version's loaders (this system came by System Update), or a damaged place: nothing is written, and this version looks no more.
	# Copies 1 and 2 are asked with their first sectors here: copy 2 starts the card while copy 1 is written
	whole && [ "$(sum 16384 2048)" = "$(want today)" ] && [ "$(sum 18432 2048)" = "$(want today)" ] || { note "other $(me)"; say "the loader area is not this version's: left alone"; return 1; }
	# Written first: a cut between here and the clearing leaves today's loader, and this never tries a second time. The word goes to copy 1 while
	# copy 2 is whole, and copy 2 goes with the word there: no cut leaves the quick loader without its trial
	note trial; [ "$(word)" = trial ] || return 1
	if trial && [ "$(sum 18432 2048)" = "$(want today)" ] && whole && clear 18432 && [ "$(sum 16384 1)" = "$(want trial)" ] && whole; then say "the next start is the quick loader's, one time"; return 1; fi
	say "not as wanted after the writes at 16384 and 18432"; back "never: not as wanted after the writes at 16384 and 18432"
	return 1
}
# The quick loader came home from its trial, and copies 1 and 2 are back as it left them: taken away for good. A cut in between leaves today's loader
settle() {
	[ "$(sum 16384 1)" != "$(want trial)" ] || { say "the trial waits for a start that is no charging screen"; return 1; }
	fresh; whole && [ "$(sum 16384 2048)" = "$(want today)" ] && [ "$(sum 18432 2048)" = "$(want today)" ] || { say "not as wanted after the trial"; back "never: not as wanted after the trial"; return 1; }
	note on; is_on || return 1
	if clear 18432 && [ "$(sum 16384 2048)" = "$(want today)" ] && whole && clear 16384 && empty 18432 && whole; then say "on: the quick loader's from now on"; return 0; fi
	say "not as wanted after the trial's last writes"; back "never: not as wanted after the trial's last writes"; return 1
}
# The quick loader runs. Told of a start only with "on" on a card that may have it. Else it gives way, once and for all where the word is "never"
running() {
	w=$(word)
	# A card copied whole brings "on" to another card. In a write unit of 8 MB the record's place lies with the first loader: no record there, and
	# no write at 16384 either, which would be one more in the unit that holds every loader. The quick loader without a record starts by the script
	if board; then case "$w" in on|trial)
		unit || { say "this card's write unit is 8 MB or more, or not known: no record"; return 1; }
		[ "$w" = on ] || settle; return ;;
	esac; else say "not for this card any more: $why"; fi
	case "$w" in "never again"*) ;; "never"*) back "$w" ;; *) back "starts 0" ;; esac
	return 1
}
# A trial that ended before begin's ten seconds, by a power-off that ran to its end: the loader and Linux did their part, so it is no "never". The
# count begins again, so a start that never stands for ten seconds gets a trial at most every fourth time. A hang does not come here
early() { [ "$(word)" = trial ] && [ "$(sum 16384 1)" != "$(want trial)" ] && note "starts 0" && say "the trial ended early: counted again"; }
record() { early; board && is_on && unit; }

if [ "$1" = begin ]; then
	# Once a start: a launcher that starts again may do it after an update has changed what the record is about
	[ ! -e "$RUN" ] && : > "$RUN" || exit 0
	# For the log: which loader started this one, and how. Its own first start has no record yet
	if [ -e "$PROC/device-tree/chosen/zyperos,quick" ]; then
		case " $(cat "$PROC/cmdline") " in *" zyperos.quick=1 "*) say "started by the quick loader, by its record" ;; *) say "started by the quick loader, the normal way" ;; esac
	fi
	chip || { not_on "it is made for the RK3326 with DDR3, and this chip or its memory is another (${c:-none} ${x:-none} ${y:-none})"; exit 0; }
	# Not a start for one time, nor one on trial
	grep -q -E ' zyperos\.(trial|once)=1' "$PROC/cmdline" && exit 0
	if [ -e "$PROC/device-tree/chosen/zyperos,quick" ]; then
		with_boot running && exec "$L/zyquick" begin
	else
		if ! unit; then not_on "this card's write unit is 8 MB or more, or not known"
		elif ! { { loader 16384 || loader 18432; } && loader 26624; }; then not_on "this card has no quick loader (System Update does not write one)"
		else with_boot count; fi
	fi
	exit 0
fi
[ -e "$PROC/device-tree/chosen/zyperos,quick" ] && chip || exit 0
if with_boot record; then exec "$L/zyquick"; else "$L/zyquick-write" clear "$D"; fi
exit 0

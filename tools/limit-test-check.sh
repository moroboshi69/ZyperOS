#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-limit-test: the app a tester starts first on a handheld with apps
# (tools/limit-test/), which shows that an app is held to its 512 processes
# and threads and that the handheld goes on once such an app is gone.
#
# 1. Its manifest is one the handheld reads, and asks for nothing; its source
#    opens no file but its own result and /proc, and no socket.
# 2. The number it tests for is src/zyrun.h's ZYRUN_TASKS_MOST.
# 3. Its screens, driven by a script with no window. On a computer that is no
#    Linux nothing is filled: LIMIT_TEST_SAYS is what the test would have
#    found, and each finding in turn is a screen that does not say Passed.
# 4. Where it goes: tools/limit-test-card.sh puts its pack on a card whose own
#    version ends in -test.N and on no other, only this app's, and the files
#    are the ones zyper push leaves. Books and Files go there too, after it and
#    never alone, Files with the card and Books with nothing. plastron's two release scripts refuse an
#    image that has it at any other version; a folder an app is packed or an
#    image made from has none by itself.
#    A result kept before a restart of the handheld is no pass, whichever way
#    the restart shows: on a Mac with a stand-in clock, on Linux with its own.
# 5. On Linux the test itself. With no limit it says so and stops by itself.
#    As root with cgroup2 (tools/linux-run.py --root) in a group of 512, as
#    zyapp makes one: it passes, its copies left behind are found by the next
#    start while they run, and not once the group was ended.
set -u
cd "$(dirname "$0")/.." || exit 1
B=$PWD/build-native/limit-test
A=tools/limit-test
rm -rf "$B"
mkdir -p "$B" || exit 1
fails=0
ok() { printf '  ok   %s\n' "$1"; }
bad() { printf '  FAIL %s\n' "$1"; fails=$((fails + 1)); }

echo "the app"
if ${CC:-cc} -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -Isrc -o "$B/zypack-check" tools/zypack-check.c src/zypack.c 2> "$B/log"; then
	out=$("$B/zypack-check" "$A/zyper.manifest" 2>&1) && grep -q '^api 1$' "$A/zyper.manifest" && grep -q '\.api = 1,' "$A/main.c" &&
		cmp -s sdk/LICENSE "$A/LICENSE" && ok "its manifest is one the handheld reads ($out)" || bad "its manifest: $out"
else
	bad "tools/zypack-check.c does not build: $(cat "$B/log")"
fi
! grep -q '^asks \|^folder ' "$A/zyper.manifest" && ! grep -qE 'socket\(|connect\(|system\(|exec[lv]' "$A/main.c" &&
	[ "$(grep -cE 'fopen\(|[^_f]open\(|opendir\(' "$A/main.c")" = 2 ] && grep -q 'opendir("/proc")' "$A/main.c" && grep -q '"/proc/%.20s/stat"' "$A/main.c" &&
	[ "$(grep -c 'zy_save(' "$A/main.c")" = 1 ] &&
	ok "it asks for nothing, opens /proc alone and keeps one file, its result" || bad "it asks for something, or opens more than /proc and its result"
most=$(sed -n 's/^#define ZYRUN_TASKS_MOST *//p' src/zyrun.h)
[ -n "$most" ] && [ "$(sed -n 's/^#define LIMIT *\([0-9]*\).*/\1/p' "$A/main.c")" = "$most" ] &&
	ok "it tests for the box's own number, $most" || bad "it tests for another number than src/zyrun.h's ZYRUN_TASKS_MOST ($most)"

echo "where it goes"
C=tools/limit-test-card.sh
for v in 1.1.3-test.1 1.1.3-r36s-test.2 1.1.1-smartpro.features-test.12; do
	sh $C --version "$v" 2> /dev/null || bad "$v is no test card's version"
done
no=0
for v in 1.1.3 1.1.3-rc.1 1.1.3-kit.2 1.1.3-test 1.1.3-test. 1.1.3-test.1-rc.2 1.1.3-rc.2-test.1 1.1.3-kit.1-test.1 1.1.3-memtest.2 \
	1.1.3-latest.1 1.1.3-test.1x 1.1-test.1 test.1 dev "" "1.1.3 -test.1" "1.1.3
1.1.3-test.1" "1.1.3-test.1
1.1.3"; do
	if sh $C --version "$v" 2> /dev/null; then bad "\"$v\" passes for a test card's version"; else no=$((no + 1)); fi
done
ok "a version that ends in -test.N may have it, and $no others may not"
# A pack with a stand-in for its program, a real one by its header
P=$B/pack
rm -rf "$P"
mkdir -p "$P/tools" "$B/card/ZyperOS"
cp -R "$A" "$P/tools/limit-test"
rm -rf "$P/tools/limit-test/build"
mkdir -p "$P/tools/limit-test/build/device/bin/aarch64"
if ! command -v mksquashfs > /dev/null 2>&1; then
	echo "  skipped: a pack needs squashfs-tools (mksquashfs, unsquashfs)"
elif python3 tools/sdk-zyper-check.py elf "$P/tools/limit-test/build/device/bin/aarch64/limit-test" aarch64 > "$B/log" 2>&1 &&
	chmod 755 "$P/tools/limit-test/build/device/bin/aarch64/limit-test" &&
	sh sdk/bin/zyper pack --no-build "$P/tools/limit-test" > "$B/log" 2>&1; then
	K=$P/tools/limit-test/build/limit-test-1.zyper
	left=
	for v in 1.1.3 1.1.3-rc.4 1.1.3-kit.1 1.1.3-memtest.2 ""; do
		echo "$v" > "$B/card/ZyperOS/VERSION"
		! sh $C "$K" "$B/card" > "$B/log" 2>&1 && [ ! -e "$B/card/Apps" ] || left="$left \"$v\""
	done
	rm "$B/card/ZyperOS/VERSION"
	! sh $C "$K" "$B/card" > "$B/log" 2>&1 && [ ! -e "$B/card/Apps" ] || left="$left (no version)"
	[ -z "$left" ] && ok "a release's card, a candidate's, a kit's, another card's and one that names no version: refused, nothing written" ||
		bad "written on$left"
	echo 1.1.3-test.1 > "$B/card/ZyperOS/VERSION"
	sed 's/^id .*/id other-app/' "$A/zyper.manifest" > "$P/tools/limit-test/zyper.manifest"
	sh sdk/bin/zyper pack --no-build "$P/tools/limit-test" > "$B/log" 2>&1
	! sh $C "$P/tools/limit-test/build/other-app-1.zyper" "$B/card" > "$B/log" 2>&1 && grep -q "is not this tree's Limit Test" "$B/log" && [ ! -e "$B/card/Apps" ] &&
		ok "another app's pack: refused on a test card too" || bad "another app's pack: $(cat "$B/log")"
	sh $C "$K" "$B/card" > "$B/log" 2>&1 && sh $C "$K" "$B/card" >> "$B/log" 2>&1 || bad "a test card is refused: $(cat "$B/log")"
	D=$B/card/Apps/limit-test
	[ "$(ls -A "$D" | sort | tr '\n' ' ')" = "allowed app.zyper from-card icon.png zyper.manifest " ] && cmp -s "$K" "$D/app.zyper" &&
		cmp -s "$A/zyper.manifest" "$D/zyper.manifest" && cmp -s "$A/icon.png" "$D/icon.png" && [ ! -s "$D/allowed" ] && [ ! -s "$D/from-card" ] &&
		ok "a test card: its pack, manifest and icon there as zyper push leaves them, allowed nothing, over an earlier one too" ||
		bad "a test card has $(ls -A "$D")"
	# Books after it, for a tester's first book over File Transfer
	mkdir -p "$P/reader/build/device/bin/aarch64" &&
		tar -C apps/reader --exclude ./build -cf - . | tar -C "$P/reader" -xf - &&
		python3 tools/sdk-zyper-check.py elf "$P/reader/build/device/bin/aarch64/books" aarch64 > "$B/log" 2>&1 &&
		chmod 755 "$P/reader/build/device/bin/aarch64/books" && sh sdk/bin/zyper pack --no-build "$P/reader" > "$B/log" 2>&1
	K=$(ls "$P"/reader/build/books-*.zyper 2>/dev/null)
	D=$B/card/Apps/books
	mv "$B/card/Apps/limit-test" "$B/limit-test-away"
	[ -n "$K" ] && ! sh $C "$K" "$B/card" > "$B/log" 2>&1 && grep -q "that one first" "$B/log" && [ ! -e "$D" ] &&
		ok "Books on a card with no Limit Test: refused" || bad "Books on a card with no Limit Test: $(tail -5 "$B/log")"
	mv "$B/limit-test-away" "$B/card/Apps/limit-test"
	echo 1.1.3 > "$B/card/ZyperOS/VERSION"
	[ -n "$K" ] && ! sh $C "$K" "$B/card" > "$B/log" 2>&1 && [ ! -e "$D" ] &&
		ok "Books on a release's card: refused" || bad "Books on a release's card: $(tail -5 "$B/log")"
	echo 1.1.3-test.1 > "$B/card/ZyperOS/VERSION"
	[ -n "$K" ] && sh $C "$K" "$B/card" > "$B/log" 2>&1 && cmp -s "$K" "$D/app.zyper" && cmp -s apps/reader/zyper.manifest "$D/zyper.manifest" &&
		[ -e "$D/allowed" ] && [ ! -s "$D/allowed" ] &&
		ok "Books on a test card, after Limit Test: there, allowed nothing" || bad "Books on a test card: $(tail -5 "$B/log")"
	# And Files, which has the card there, as whoever puts it on one is told
	mkdir -p "$P/files/build/device/bin/aarch64" &&
		tar -C apps/files --exclude ./build -cf - . | tar -C "$P/files" -xf - &&
		python3 tools/sdk-zyper-check.py elf "$P/files/build/device/bin/aarch64/files" aarch64 > "$B/log" 2>&1 &&
		chmod 755 "$P/files/build/device/bin/aarch64/files" && sh sdk/bin/zyper pack --no-build "$P/files" > "$B/log" 2>&1
	K=$(ls "$P"/files/build/files-*.zyper 2>/dev/null)
	D=$B/card/Apps/files
	[ -n "$K" ] && sh $C "$K" "$B/card" > "$B/log" 2>&1 && cmp -s "$K" "$D/app.zyper" && cmp -s apps/files/zyper.manifest "$D/zyper.manifest" &&
		[ "$(cat "$D/allowed")" = card ] &&
		ok "Files on a test card, after Limit Test: there, allowed the card and nothing else" || bad "Files on a test card: $(tail -5 "$B/log")"
else
	bad "its pack is not made: $(tail -5 "$B/log")"
fi
# The two release scripts' own lines, over an image's root with it and without
for s in release release-qemu; do
	awk '/^# Limit Test/ { on = 1 } on && /^(# And the programs|# U-Boot)/ { exit } on' "plastron/scripts/$s.sh" |
		sed "s#/zyperos/tools#$PWD/tools#" > "$B/$s.part"
	image() { # VERSION: 0 when that script goes on
		OUTPUT=$B/image VERSION=$1 sh -euc 'stop() { echo "$*" >&2; exit 1; }; . "$0"' "$B/$s.part" 2> /dev/null
	}
	rm -rf "$B/image"
	mkdir -p "$B/image/target/usr/share/zyperos/card/Apps"
	good=yes
	image 1.1.3 && image 1.1.3-rc.1 || good="refuses an image without it"
	mkdir "$B/image/target/usr/share/zyperos/card/Apps/limit-test"
	! image 1.1.3 && ! image 1.1.3-rc.1 && ! image 1.1.3-kit.1 || good="takes an image with it"
	image 1.1.3-test.1 || good="refuses a test card's image"
	[ -s "$B/$s.part" ] && [ "$good" = yes ] && ok "plastron's $s.sh: no image of a release, a candidate or a kit has it, and a test card's may" ||
		bad "plastron's scripts/$s.sh $good"
done
# launch.sh knows the pack by its sum in one line, and puts it nowhere
[ "$(grep -rh 'limit-test' mk/payload.sh plastron/buildroot config sd | grep -vcE '^#|^APPS_FIRST_PACKS="|apps_first limit-test \|\| return 1$')" = 0 ] && ok "and no build puts it on a card by itself" || bad "a build names limit-test"

if ! make -s -C sdk BUILD="$B/sdk" "$B/sdk/libzyper.a" "$B/sdk/fonts/menu.ttf" > "$B/log" 2>&1; then
	bad "the SDK's library does not build: $(tail -5 "$B/log")"
	echo "limit-test: $fails failed"
	exit 1
fi
flags=$(pkg-config --cflags sdl2 SDL2_ttf)
libs=$(pkg-config --libs sdl2 SDL2_ttf)
# shellcheck disable=SC2086 # the flags, a word each
${CC:-cc} -std=gnu11 -O2 -g -Wall -Wextra -Werror -D_GNU_SOURCE -Isdk/include $flags -o "$B/limit-test" "$A/main.c" "$B/sdk/libzyper.a" $libs -lm -lpthread 2> "$B/log" || {
	bad "it does not build: $(head -20 "$B/log")"
	echo "limit-test: $fails failed"
	exit 1
}

# run NAME SCRIPT [VAR=VALUE ...]: one start with the folder $B/NAME, whose
# result stays there for the next
run() {
	r=$B/$1
	mkdir -p "$r/data" "$r/shots"
	printf '%b' "$2" > "$r/keys"
	shift 2
	env -i PATH="$PATH" HOME="${HOME:-/}" SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software SDL_AUDIODRIVER=dummy \
		ZY_APP_DIR="$A" ZY_DATA_DIR="$r/data" ZY_FONTS="$B/sdk/fonts" ZY_FACTS=sdk/facts/pixel2.txt \
		ZY_TIME=10:08 ZY_BATTERY=82 ZY_KEYS="$r/keys" ZY_SHOTS="$r/shots" "$@" "$B/limit-test" 2> "$r/err"
}
FIRST='20 shot ready\n+2 A press\n+0 until tested 3600\n+10 shot held\n+2 A press\n+30 quit\n'
# The same where the first part passes: the app closes by itself once its
# copies run, however long a slow computer takes to start 512
LEAVES='20 shot ready\n+2 A press\n+0 until tested 3600\n+10 shot held\n+2 A press\n+0 until left 3600\n+30 quit\n'
NEXT='20 shot last\n+4 quit\n'
result() { cat "$B/$1/data/result" 2> /dev/null; }

# again WHAT AT START PROCESS: the next start, over a result kept with its
# copies left then. Prints what that start keeps.
again() {
	mkdir -p "$B/again/data"
	echo "limit-test 1 $most $most 1 -1 $2 $3 $4" > "$B/again/data/result"
	run again "$NEXT" LIMIT_TEST_SAYS="$most $most 1 0"
	cp "$B/again/shots/last.bmp" "$B/again-$1.bmp"
	result again
}
# restarts NOW START: with none of its copies there. That is a pass only in
# the same run of the handheld, whose start and process numbers go on
restarts() {
	passes="limit-test 1 $most $most 1 0 0 0 0" none="limit-test 1 $most $most 1 -1 0 0 0" wrong=
	[ "$(again same $(($1 - 60)) "$2" 1)" = "$passes" ] || wrong="$wrong, none a minute later is no pass ($(result again))"
	[ "$(again clock $(($1 - 60)) $(($2 - 260)) 1)" = "$none" ] || wrong="$wrong, a restart with a clock that went on ($(result again))"
	[ "$(again back $(($1 + 60)) "$2" 1)" = "$none" ] || wrong="$wrong, a handheld that runs a shorter time ($(result again))"
	[ "$(again low $(($1 - 60)) "$2" 99999999)" = "$none" ] || wrong="$wrong, a restart with a clock that began again ($(result again))"
	[ "$(again late $(($1 - 700)) "$2" 1)" = "$none" ] || wrong="$wrong, eleven minutes later ($(result again))"
	[ "$(again never $(($1 - 60)) "$2" -1)" = "$none" ] || wrong="$wrong, copies that never started ($(result again))"
	for w in clock back low late never; do
		! cmp -s "$B/again-$w.bmp" "$B/again-same.bmp" || wrong="$wrong, $w looks as a pass does"
	done
	[ -z "$wrong" ] && ok "none of its copies there is a pass in the same run of the handheld alone: after a restart, seen three ways, too late, or with no copy ever started it asks for the test again" ||
		bad "a result left before a restart:${wrong#,}"
}

if [ "$(uname -s)" != Linux ]; then
	echo "its screens, with nothing filled"
	run pass "$LEAVES" LIMIT_TEST_SAYS="512 512 1 0"
	[ "$(result pass)" = "limit-test 1 512 512 1 -1 1000 5000 200" ] && grep -q 'threads 512, programs 512, a new program after them started' "$B/pass/err" &&
		ok "held: the first part's result is kept, with when its copies were left" || bad "the first part kept \"$(result pass)\": $(cat "$B/pass/err")"
	run pass "$NEXT" LIMIT_TEST_SAYS="512 512 1 0"
	[ "$(result pass)" = "limit-test 1 512 512 1 0 0 0 0" ] && ok "the next start finds nothing left behind" || bad "the next start kept \"$(result pass)\""
	cp "$B/pass/shots/last.bmp" "$B/passed.bmp"
	run pass "$NEXT" LIMIT_TEST_SAYS="512 512 1 0"
	cmp -s "$B/pass/shots/last.bmp" "$B/pass/shots/ready.bmp" && ok "and the start after that is at the top again" || bad "a third start is not the first screen"
	for says in "0 512 1 0" "511 512 1 0" "513 512 1 0" "512 0 1 0" "512 600 1 0" "512 512 0 0"; do
		run no "$FIRST" LIMIT_TEST_SAYS="$says"
		case $(result no) in *" -1 0 0 0") ;; *) bad "\"$says\" goes on to the second part: $(result no)" ;; esac
		rm -rf "$B/no"
	done
	run left "$LEAVES" LIMIT_TEST_SAYS="512 512 1 0"
	run left "$NEXT" LIMIT_TEST_SAYS="512 512 1 3"
	[ "$(result left)" = "limit-test 1 512 512 1 3 0 0 0" ] && ! cmp -s "$B/left/shots/last.bmp" "$B/passed.bmp" &&
		ok "a finding that is not 512, 512 and a new program ends the test there (six tried), and 3 copies left behind are said" ||
		bad "3 copies left behind: \"$(result left)\""
	restarts 1000 5000
	echo "  skipped: the limit itself is Linux's (python3 tools/linux-run.py --root make check-limit-test)"
else
	echo "the test itself"
	# With no limit of its own; a container or a login may have one, lower
	run free "$FIRST"
	case $(result free) in
	"limit-test 1 0 0 1 -1 0 0 0") ok "with no limit: it stops by itself, and says neither was stopped" ;;
	*) most_here=$(sed -n 's/^Max processes *\([0-9]*\) .*/\1/p' /proc/self/limits)
		[ "${most_here:-9999}" -lt 3000 ] && echo "  skipped: this user may have $most_here processes" ||
			bad "with no limit it kept \"$(result free)\"; $(cat "$B/free/err")" ;;
	esac
	up=$(cut -d. -f1 /proc/uptime)
	if [ "$up" -gt 800 ] && [ "$$" -gt 1 ]; then
		restarts "$up" $(($(date +%s) - up))
	else
		echo "  skipped: this computer started under 800 s ago, and a result left before that cannot be"
	fi
	G=/sys/fs/cgroup/limit-test-$$
	if [ "$(id -u)" = 0 ] && [ -f /sys/fs/cgroup/cgroup.controllers ] && [ ! -e /sys/fs/cgroup/cgroup.type ] &&
		{ grep -qw pids /sys/fs/cgroup/cgroup.subtree_control || echo +pids > /sys/fs/cgroup/cgroup.subtree_control; } 2> /dev/null &&
		mkdir "$G" 2> /dev/null; then
		echo "$most" > "$G/pids.max"
		# boxed NAME SCRIPT: as zyapp and launch.sh start an app, one
		# process moved in and then the app, in a session of its own
		boxed() {
			(
				export B A
				# The shell that is moved in becomes the app
				mkdir -p "$B/$1/data" "$B/$1/shots"
				printf '%b' "$2" > "$B/$1/keys"
				setsid sh -c 'echo $$ > "$1/cgroup.procs"; shift; exec "$@"' sh "$G" env -i PATH="$PATH" HOME=/ \
					SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software SDL_AUDIODRIVER=dummy ZY_APP_DIR="$A" ZY_DATA_DIR="$B/$1/data" \
					ZY_FONTS="$B/sdk/fonts" ZY_FACTS=sdk/facts/pixel2.txt ZY_TIME=10:08 ZY_BATTERY=82 \
					ZY_KEYS="$B/$1/keys" ZY_SHOTS="$B/$1/shots" "$B/limit-test" 2> "$B/$1/err"
			)
		}
		boxed box "$LEAVES"
		case $(result box) in
		"limit-test 1 $most $most 1 -1 "[1-9]*) ok "in a group of $most: threads and programs stopped at $most, a new program after them, and it left with its copies running" ;;
		*) bad "in a group of $most it kept \"$(result box)\": $(cat "$B/box/err")" ;;
		esac
		n=$(cat "$G/pids.current")
		[ "$n" -gt $((most / 2)) ] && ok "they are there: $n in the group" || bad "$n copies in the group after it left"
		cp -R "$B/box" "$B/box2"
		cp -R "$B/box" "$B/box3"
		run box "$NEXT"
		case $(result box) in
		"limit-test 1 $most $most 1 0 0 0 0") bad "the next start does not see the $n copies that are there" ;;
		"limit-test 1 $most $most 1 "[1-9]*" 0 0 0") ok "the next start finds them ($(result box))" ;;
		*) bad "the next start kept \"$(result box)\"" ;;
		esac
		for p in $(cat "$G/cgroup.procs"); do kill -STOP "$p" 2> /dev/null; done
		i=0
		while [ $i -lt 50 ] && ! rmdir "$G" 2> /dev/null; do
			for p in $(cat "$G/cgroup.procs"); do kill -KILL "$p" 2> /dev/null; done
			sleep 0.1
			i=$((i + 1))
		done
		[ ! -e "$G" ] || bad "the group is there still: $(cat "$G/pids.current")"
		# A process leaves its group before the kernel has ended it, and
		# hundreds that go at once wait for each other there: until each
		# is ended (Z) or gone, one is still there to be found
		leaving() { cat /proc/[0-9]*/stat 2> /dev/null | grep -c '(limit-test) [^ZX]'; }
		first=$(leaving) now=$first i=0
		while [ "$now" -gt 0 ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); now=$(leaving); done
		[ "$now" = 0 ] && ok "all of them ended ($first were still leaving as their group was empty)" || bad "$now copies are there 10 seconds after their group was empty"
		run box2 "$NEXT"
		[ "$(result box2)" = "limit-test 1 $most $most 1 0 0 0 0" ] && ok "and once they were ended, nothing left behind" || bad "after their end it kept \"$(result box2)\""
		# A copy that was ended and that its parent has not asked about yet: the system has it in /proc for that long
		python3 -c '
import os, time
if os.fork() == 0:
    os.setsid()
    with open("/proc/self/comm", "w") as f: f.write("limit-test")
    os._exit(0)
time.sleep(0.5); print("up", flush=True); time.sleep(600)' > "$B/ended" &
		p=$!
		i=0
		while [ $i -lt 100 ] && [ ! -s "$B/ended" ]; do sleep 0.1; i=$((i + 1)); done
		cat /proc/[0-9]*/stat 2> /dev/null | grep -q "(limit-test) Z" || bad "no ended copy to look at"
		run box3 "$NEXT"
		kill "$p"
		[ "$(result box3)" = "limit-test 1 $most $most 1 0 0 0 0" ] && ok "one that was ended and is not cleared away yet is none left behind" || bad "with an ended one it kept \"$(result box3)\""
	else
		echo "  skipped: a group with a limit needs root and the kernel's own cgroup2 (python3 tools/linux-run.py --root make check-limit-test)"
	fi
fi
echo "limit-test: $fails failed"
[ "$fails" = 0 ]

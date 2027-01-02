#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-zyvideo: libzyvideo (sdk/video/, zyper/video.h), H.264 and HEVC
# for an app.
#
# 1. The names: sdk/video/zyvideo.map lists what sdk/abi/zyvideo-1.txt
#    lists, and the built library exports exactly those.
# 2. The image: every device builds it with its soname and carries it, on
#    libraries its MP4 player already has from the same FFmpeg, none of the
#    images' FFmpeg has a part under the GPL (the app that links this is
#    under its own license; tools/ffmpeg-license-check.py), and the level promises no name of FFmpeg's.
# 3. The decoder alone, with no SDL in it, under the address and the
#    undefined-behavior sanitizers (tools/zyvideo-check.c): whole streams,
#    units lost and cut, and 600 damaged copies of each stream, opened both
#    ways; then, under the thread sanitizer too, what zyper/video.h says
#    may run at the same time: one thread that puts and one that takes, a
#    video opened and closed while another decodes, and the whole program
#    stopped and let go on, as the in-game menu does to an app.
# 4. As an app has it, with no window (tools/zyvideo-check.app.c): the
#    handheld's facts, how many open, and each picture drawn and read back.
# 5. The example (sdk/examples/video), driven by scripts for the buttons: it
#    plays round, pauses, starts over, and says so where it cannot play.
#
# 3 to 5 are skipped without FFmpeg's development files.
set -u
cd "$(dirname "$0")/.." || exit 1
B=build-native/zyvideo
S=tools/zyvideo
mkdir -p "$B" || exit 1
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }
done_with() {
	[ "$fails" -eq 0 ] || {
		echo "check-zyvideo: $fails FAILED"
		exit 1
	}
	echo "check-zyvideo: ok$1"
	exit 0
}

# 1.
echo "the names"
grep -v '^#' sdk/abi/zyvideo-1.txt | grep -v '^$' | sort > "$B/abi.want"
sed -n '/^ZYVIDEO_1 {/,/^};/p' sdk/video/zyvideo.map | sed -n 's/^[[:space:]]*\(zy_[a-z0-9_]*\);$/\1/p' | sort > "$B/abi.map"
sed -n 's/^ZY_PUBLIC .*[ *]\(zy_video_[a-z]*\)(.*/\1/p' sdk/include/zyper/video.h | sort > "$B/abi.header"
[ -s "$B/abi.want" ] && cmp -s "$B/abi.want" "$B/abi.map" && cmp -s "$B/abi.want" "$B/abi.header" &&
	ok "zyvideo.map's ZYVIDEO_1 and zyper/video.h have sdk/abi/zyvideo-1.txt's $(wc -l < "$B/abi.want" | tr -d ' ') names" ||
	bad "sdk/abi/zyvideo-1.txt, zyvideo.map and zyper/video.h do not have the same names: $(cat "$B/abi.want" "$B/abi.map" "$B/abi.header" | sort | uniq -c | awk '$1 != 3 { print $2 }' | tr '\n' ' ')"

# 2.
echo "the image"
rule=$(sed -n '/^\$(BUILD)\/libzyvideo.so.1:/,/^$/p' mk/cross.mk)
player=$(sed -n '/^\$(BUILD)\/mp4d:/,/^$/p' mk/cross.mk)
lack=
for l in $(printf '%s\n' "$rule" | grep -o -- '-l\(av\|sw\)[a-z]*'); do
	printf '%s\n' "$player" | grep -q -- "$l\\( \\|\$\\)" || lack="$lack $l"
done
grep -q '^device-programs: .*$(BUILD)/libzyvideo.so.1' mk/cross.mk &&
	printf '%s\n' "$rule" | grep -q -- '-Wl,-soname,libzyvideo.so.1 -Wl,--version-script=sdk/video/zyvideo.map -Wl,-z,defs' &&
	printf '%s\n' "$rule" | grep -q -- '-lavcodec' && [ -z "$lack" ] &&
	ok "every device builds libzyvideo.so.1 with its soname and its version, on the FFmpeg its MP4 player has" ||
	bad "mk/cross.mk does not build libzyvideo.so.1 for every device, or it links what the MP4 player does not:$lack"
grep -q '$(INSTALL) -D -m 0755 $(@D)/$(ZYPEROS_BUILD_DIR)/libzyvideo.so.1 $(TARGET_DIR)/usr/lib/libzyvideo.so.1' \
	plastron/buildroot/package/zyperos/zyperos.mk &&
	ok "and every image carries it in /usr/lib" || bad "plastron's package/zyperos does not install libzyvideo.so.1"
python3 tools/ffmpeg-license-check.py || fails=$((fails + 1))
grep -q '$(INSTALL) -m 0644 $(@D)/sdk/video/measure.h264 $(TARGET_DIR)/usr/share/zyperos/sdk/measure.h264' \
	plastron/buildroot/package/zyperos/zyperos.mk && grep -q '"/usr/share/zyperos/sdk/measure.h264"' sdk/video/video.c &&
	ok "and the film a handheld measures itself with, where the library looks for it" ||
	bad "plastron's package/zyperos does not install sdk/video/measure.h264 where sdk/video/video.c looks for it"
sed -n '/libzyvideo.so.1: /,/lpthread/p' mk/cross.mk | grep -q "DZYPEROS_VERSION='\"\$(VERSION)\"'" &&
	ok "and it knows its system's version, which a measured answer is for" ||
	bad "mk/cross.mk builds libzyvideo.so.1 with no ZYPEROS_VERSION: an answer measured with an older system would stay"
grep -qx 'libzyvideo.so.1' sdk/abi/needed-1.txt && ! grep -qE '^lib(av|sw)' sdk/abi/needed-1.txt &&
	ok "the level promises libzyvideo.so.1 and none of FFmpeg's own libraries" ||
	bad "sdk/abi/needed-1.txt lacks libzyvideo.so.1, or promises a library of FFmpeg's"

if ! pkg-config --exists libavcodec libavutil libswscale 2> /dev/null; then
	echo "  skipped: no FFmpeg development files here (brew install ffmpeg; sudo apt install libavcodec-dev libswscale-dev)"
	done_with ", and the decoder was not run"
fi
AV=$(pkg-config --cflags libavcodec libavutil libswscale)
AVL=$(pkg-config --libs libavcodec libavutil libswscale)
W="-std=gnu11 -Wall -Wextra -Werror -O1 -g -fwrapv -Isdk/include"
ALONE="tools/zyvideo-check.c sdk/video/unit.c sdk/video/order.c sdk/video/facts.c sdk/video/measure.c sdk/video/decode.c"
printf 'int main(void) { return 0; }\n' > "$B/san.c"

# 3. Built side by side, then run side by side: each stream's damage has a
# program of its own
# shellcheck disable=SC2086
build() {
	${CC:-cc} $2 -pthread -o "$B/san-$1" "$B/san.c" 2> /dev/null && "$B/san-$1" || {
		echo "none" > "$B/build-$1"
		return
	}
	${CC:-cc} $W $AV $2 -o "$B/check-$1" $ALONE $AVL -lpthread 2> "$B/build-$1.log" && echo "yes" > "$B/build-$1" || echo "no" > "$B/build-$1"
}
build memory "-fsanitize=address,undefined -fno-sanitize-recover=undefined" &
build thread "-fsanitize=thread" &
wait
DAMAGED="low.h264 low.hevc file.h264 file.hevc ten.hevc"
# "ok" once a program has ended well
run() {
	out=$B/run-$1
	shift
	rm -f "$out.ok"
	"$@" > "$out" 2>&1 && : > "$out.ok"
}
[ "$(cat "$B/build-memory")" = yes ] && {
	run whole "$B/check-memory" "$S" &
	for s in $DAMAGED; do run "$s" "$B/check-memory" "$S" "$s" 600 & done
}
[ "$(cat "$B/build-memory")" = yes ] && run closing "$B/check-memory" "$S" -t &
# FFmpeg is built with no sanitizer, so how its threads hand its own memory
# over is not seen: what its libraries free and clear is left out by their
# names, and what sdk/video/ does is held as before
printf 'called_from_lib:%s\n' libavutil libavcodec libswscale > "$B/thread.supp"
[ "$(cat "$B/build-thread")" = yes ] && (
	export TSAN_OPTIONS="suppressions=$PWD/$B/thread.supp"
	run threads "$B/check-thread" "$S" -t
) &
wait
wait
said() {
	grep -v '^ *0x' "$B/run-$1" | head -40
	[ -e "$B/run-$1.ok" ] || fails=$((fails + 1))
}
for san in memory thread; do
	[ $san = memory ] && runs="whole closing $DAMAGED" || runs=threads
	echo "the decoder alone, under the $san sanitizer"
	case $(cat "$B/build-$san") in
	yes) for r in $runs; do said "$r"; done ;;
	none) echo "  skipped: this compiler has no such sanitizer that runs here" ;;
	*) bad "tools/zyvideo-check.c does not build: $(cat "$B/build-$san.log")" ;;
	esac
done

# 4.
echo "as an app has it, with no window"
if ! pkg-config --exists sdl2 SDL2_ttf 2> /dev/null; then
	echo "  skipped: no SDL2 and SDL2_ttf here"
	done_with ", and no picture was drawn"
fi
SDL=$(pkg-config --cflags sdl2)
SDLL=$(pkg-config --libs SDL2_ttf sdl2)
if ! make --no-print-directory -C sdk BUILD="$PWD/$B/sdk" > "$B/sdk.log" 2>&1; then
	bad "libzyvideo does not build with sdk/Makefile: $(tail -20 "$B/sdk.log")"
	done_with ""
fi
if [ "$(uname -s)" = Darwin ]; then
	nm -gU "$B/sdk/libzyvideo.1.dylib" | awk '{ print $NF }' | sed 's/^_//' | sort > "$B/abi.have"
else
	nm -D --defined-only "$B/sdk/libzyvideo.so.1" | awk '$2 != "A" { print $NF }' | sed 's/@.*//' | sort > "$B/abi.have"
fi
cmp -s "$B/abi.want" "$B/abi.have" && ok "the built library exports exactly the list's names" ||
	bad "the built library's names are not the list's: $(diff "$B/abi.want" "$B/abi.have" | tr '\n' ' ')"
{
	grep -v '^video ' sdk/facts/pixel2.txt
	printf 'video h264 160 120 30\nvideo h264 160 120 60 low-delay\n'
} > "$B/facts.txt"
# shellcheck disable=SC2086
if ${CC:-cc} $W -D_GNU_SOURCE $AV $SDL -o "$B/check-app" tools/zyvideo-check.app.c "$B/sdk/libzyvideo.a" "$B/sdk/libzyper.a" $AVL $SDLL -lpthread -ldl -lm \
	2> "$B/app.log"; then
	(
		unset ZY_FACTS ZY_KEYS ZY_SHOT
		SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software SDL_AUDIODRIVER=dummy ZYPEROS_HEADLESS=1 \
			"$B/check-app" "$S" "$B/facts.txt"
	) || fails=$((fails + 1))
	# A handheld nobody has measured. How fast this computer is, or how busy,
	# is no fault: the answer has to be the one that was measured and kept
	rm -rf "$B/measured" "$B/unmeasured"
	mkdir -p "$B/measured" "$B/unmeasured"
	grep -v '^video ' sdk/facts/pixel2.txt > "$B/bare.txt"
	# m NAME CACHE FILM [soon]: answer, and by what the log says was measured
	m() {
		echo "  a handheld with no video line, $1:"
		env -u ZY_KEYS -u ZY_SHOT SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software SDL_AUDIODRIVER=dummy ZYPEROS_HEADLESS=1 \
			ZY_FACTS="$B/bare.txt" ZY_CACHE_DIR="$2" ZY_VIDEO_FILM="$3" "$B/check-app" measure "${4:-first}" > "$B/measure.out" 2> "$B/measure.err" ||
			{ fails=$((fails + 1)); cat "$B/measure.err"; }
		grep -v '^answer' "$B/measure.out"
		answer=$(sed -n 's/^answer //p' "$B/measure.out")
		found=$(awk '/^zyvideo: measured here/ { fps = $8 + 0; f = $9 * 20 <= $11 ? fps : 0; n++ } END { print n ? f : "nothing" }' "$B/measure.err")
		kept=$(sed -n 's/^video //p' "$2/zyvideo-measured.txt" 2> /dev/null)
	}
	m "its first start" "$B/measured" sdk/video/measure.h264
	sure=once
	[ "$answer" != 60 ] || sure=sure
	[ -n "$answer" ] && [ "$answer" = "$found" ] && [ "$kept" = "$answer $sure" ] && ok "...answers what it measured, $found, and keeps it" ||
		bad "a handheld that measures itself answers ${answer:-nothing}, measured $found and kept ${kept:-nothing}"
	first=$answer
	m "the next start, with no film" "$B/measured" /nonexistent soon
	[ "$answer $found" = "$first nothing" ] && ok "...has the same answer" || bad "the next start answers $answer and measured $found; the first said $first"
	# Less than the best is measured once more, and the better one stays
	{ head -1 "$B/measured/zyvideo-measured.txt"; echo "video 0 once"; } > "$B/measured/was" && mv "$B/measured/was" "$B/measured/zyvideo-measured.txt"
	m "a start after a no" "$B/measured" sdk/video/measure.h264
	[ "$answer" = "$found" ] && [ "$kept" = "$answer sure" ] && ok "...measures once more, and that stays" ||
		bad "after a no it answers $answer, measured $found and kept ${kept:-nothing}"
	m "its card full" "$B/none-such" sdk/video/measure.h264
	[ "$answer" = "$found" ] && grep -q 'cannot be kept' "$B/measure.err" && ok "...answers all the same" ||
		bad "with nowhere to keep it, it answers $answer and measured $found"
	m "with no film" "$B/unmeasured" /nonexistent
	[ "$answer $found" = "0 nothing" ] && [ -z "$(ls "$B/unmeasured")" ] && ok "...says no, and leaves nothing in the app's cache" ||
		bad "with no film it answers $answer, and its cache has: $(ls "$B/unmeasured")"
else
	bad "tools/zyvideo-check.app.c does not build: $(cat "$B/app.log")"
fi

# 5. A script's shots are BMPs, the same bytes for the same picture
echo "the example (sdk/examples/video)"
grep -v '^video ' sdk/facts/pixel2.txt > "$B/no-facts.txt"
{ cat "$B/no-facts.txt"; echo 'video h264 320 240 30 low-delay'; } > "$B/yes-facts.txt"
drive() {
	R=$B/example-$1
	rm -rf "$R"
	mkdir -p "$R/data" "$R/shots"
	printf '%b' "$3" > "$R/keys"
	env -i PATH="$PATH" HOME="${HOME:-/}" SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software SDL_AUDIODRIVER=dummy ZYPEROS_HEADLESS=1 \
		ZY_APP_DIR=sdk/examples/video ZY_DATA_DIR="$R/data" ZY_FONTS="$B/sdk/fonts" ZY_FACTS="$B/$2-facts.txt" \
		ZY_TIME=10:08 ZY_BATTERY=82 ZY_KEYS="$R/keys" ZY_SHOTS="$R/shots" "$B/sdk/examples/video" 2> "$R/err"
	echo $? > "$R/rc"
}
drive plays yes '40 shot a\n+20 shot b\n+1 A press\n+10 shot held\n+60 shot still\n+1 A press\n+20 shot on\n+500 shot round\n+2 quit\n' &
drive again yes '1 shot first\n+60 X press\n+30 A press\n+40 shot over\n+2 quit\n' &
drive cannot no '20 shot a\n+40 A press\n+20 X press\n+20 shot b\n+2 quit\n' &
wait
P=$B/example-plays/shots
[ "$(cat "$B/example-plays/rc")" = 0 ] && [ ! -s "$B/example-plays/err" ] && ! cmp -s "$P/a.bmp" "$P/b.bmp" && ! cmp -s "$P/on.bmp" "$P/round.bmp" &&
	[ -s "$P/round.bmp" ] && ok "it plays, and goes on past the clip's end with no unit refused" ||
	bad "it does not play: $(cat "$B/example-plays/err")"
[ -s "$P/held.bmp" ] && cmp -s "$P/held.bmp" "$P/still.bmp" && ! cmp -s "$P/still.bmp" "$P/on.bmp" &&
	ok "A pauses it, with its picture standing still, and plays it on" || bad "a pause does not hold its picture, or A does not play on"
P=$B/example-again
[ "$(cat "$P/rc")" = 0 ] && [ ! -s "$P/err" ] && [ -s "$P/shots/over.bmp" ] &&
	ok "Start Over in Details begins the clip again, with no unit refused" || bad "Start Over: $(cat "$P/err")"
P=$B/example-cannot
[ "$(cat "$P/rc")" = 0 ] && [ ! -s "$P/err" ] && [ -s "$P/shots/a.bmp" ] && cmp -s "$P/shots/a.bmp" "$P/shots/b.bmp" &&
	ok "on a handheld nobody has measured it says so, opens nothing and leaves by its quit" ||
	bad "on a handheld with no video line: $(cat "$P/err")"
done_with ""

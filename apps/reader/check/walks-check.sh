#!/bin/sh
# SPDX-License-Identifier: MIT
# check-walks: the reader itself, built with the address and undefined
# sanitizers, walked through the pack's four books and the small book of the
# screens check with no window, its buttons from the SDK's script (ZY_KEYS;
# the lines of letters are tools/keys.awk's). The parts under the screens
# have the sanitizers in their own checks; this is for what is over them:
# pages turned fast and held, forward and back across a book's files,
# chapters on and back, a start in the middle of a book, the Text panel's
# sizes on a long file, the foot's forms, X's Details menu on each screen,
# Contents, Bookmarks and Search,
# notes and pictures, and every screen once. A walk passes when the reader
# leaves by itself with its closing line and the sanitizers said nothing.
#
# Linux only: on a Mac, SDL's library does not load beside the address
# sanitizer (the Makefile says how to run it there).
#
# With a fourth name, the same reader built to keep four typefaces open
# (-DFACES_MOST=4): three walks more with it, in which every page closes
# faces that the same page set words in.
#
#     sh walks-check.sh BOOKS_PROGRAM_WITH_SANITIZERS SDK_DIR [PYTHON [THE_SAME_WITH_FEW_FACES]]
set -eu
prog=$1
sdk=$2
python=${3:-python3}
few=${4:-}
here=$(cd "$(dirname "$prog")" && pwd)
tools=$(dirname "$0")/../tools
rep() { i=0; while [ $i -lt "$2" ]; do printf '%s' "$1"; i=$((i + 1)); done; }
still=$(rep . 200)
# (a walk that starts in the small book waits for the shelf to know its books: until then the shelf is by
# the files' names, and the small book is not its first card)
# X's menu opens and leaves in a motion, and a press in that time is its own: the script waits 20 frames
# after X and after the row taken, as the SDK's own example scripts do
o='..................'
walks=0
walk() { # a name (a folder that keeps what the reader saved, for a walk that goes on), the buttons, "notes" for the small book too
	R="$here/walk-$1"
	if [ ! -d "$R" ]; then
		mkdir -p "$R/data" "$R/media/Books"
		cp "$here/zyper.manifest" "$R/"
		cp -R "$here/data/faces" "$here/data/hyph" "$R/data/"
		cp "$here"/data/books/*.epub "$R/media/Books/"
		cp "$prog" "$R/books"
		[ -z "${3:-}" ] || "$python" -I "$(dirname "$0")/notes-book.py" "$R/media/Books/notes.epub"
	fi
	printf '%s' "$2" | awk -f "$tools/keys.awk" > "$R/walk.keys"
	out=$(SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SDL_RENDER_DRIVER=software ZY_FONTS="$sdk/build/fonts" ZY_FACTS="$sdk/facts/pixel2.txt" \
		BOOKS_SAY=1 BOOKS_QUIET=1 ZY_KEYS="$R/walk.keys" ASAN_OPTIONS=detect_leaks=0 "$R/books" 2>&1) || {
		echo "check-walks: FAIL $1: the reader stopped"
		echo "$out" | grep -v "^books:" | head -60
		exit 1
	}
	echo "$out" | grep -q "^books: leaves " || { echo "check-walks: FAIL $1: the reader did not say where it left"; echo "$out"; exit 1; }
	walks=$((walks + 1))
}
rm -rf "$here"/walk-*
# Don Quijote, whose third file is some 670 pages: fast, held, by chapters, at other sizes, with each foot
walk fast "rr.a$(rep r 200)$still"
walk held "rr.aR$(rep . 400)R$still"
walk chapters "rr.a.4.4.4.r.r.l.l.l.3.r.4.4.4.4.4.4.4.4.l$still"
walk sizes "rr.a.4$(rep r 60).x${o}a${o}r.d.r.d.r.b.r.r.l$still"
walk sizes "x${o}a${o}rrrr.d.rr.d.rr.d.r.d.r.d.r.d.rrrrr.b$(rep r 30)$(rep l 40)x${o}a${o}dddddd.l.l.b$(rep r 10)"
# Alice, with pictures: back to the book's start, a start in its middle, forward and back across its files
walk back "a$(rep r 30)$(rep l 36)$still"
walk middle "a$(rep r 45)$still"
walk middle "rrr$still"
walk middle "$(rep l 25)$still"
walk middle "$(rep 'r.......................................' 12)$(rep l 20)"
walk across "a$(rep "$(rep r 32)$(rep l 34)" 3)$(rep r 70)$(rep l 75)$still"
walk calm "a$(rep r 28)$(rep 'r................' 6)$(rep 'l................' 8)$(rep 'r................' 8)"
walk size "a$(rep r 31).x${o}a${o}r.b.l.l.l.r.r.r.x${o}a${o}l.b.l.l.l.l$still"
# Dom Casmurro and Sherlock Holmes: Contents, Bookmarks, Search's tab, chapters
walk casmurro "r.a$(rep r 150)$(rep l 20).s.ddd.a.r.r$still"
walk casmurro "$(rep 4 30)$(rep 3 12)$(rep r 30)$(rep l 40)"
walk sherlock "rrr.a$(rep 4 5)$(rep r 40)$(rep 3 2)$(rep l 15)$still"
walk sherlock "s.2.2.a$(rep . 60)b.s.dd.a.x${o}d.a${o}r.r.x${o}d.a${o}s.2.a.b.x${o}ddd.a${o}$(rep . 30)b${o}b$(rep l 30)"
# The small book: a note, a link, pictures, its files forward and back
walk notes "{until shelf}a.d.a.a....b...r.r.r.r.r.l.l.l.l.l.l.s.dd.a$(rep r 12)$(rep l 14)" notes
walk notes2 "{until shelf}a.r.r.r.l.r.l.l.r.r.r.r.r.r.l.l.l.l.l.l.l.l.r" notes
# Its last file: thirty typefaces, more than are kept open, each page standing until all is ready for the next
walk faces "{until shelf}a.r.r.r.r.r.r.r.r$(rep 'r................{until ready}' 9)$(rep 'l................{until ready}' 4)" notes
# Every screen, as the screens check's first start
walk every "rrlsssydaarrrr443bx${o}d.a${o}x${o}a${o}rrdrddrdrdrdrrrlubs.dd2a..s2x${o}a${o}r.a${o}bx${o}ddd.a${o}b${o}bb.bx${o}a${o}bx${o}dd.a${o}a...."
if [ -n "$few" ]; then
	prog=$few
	walk few-faces "{until shelf}a.r.r.r.r.r.r.r.r$(rep 'r................{until ready}' 9)$(rep 'l................{until ready}' 4)" notes
	walk few-notes "{until shelf}a.d.a.a....b...r.r.r.r.r.l.l.l.l.l.l.s.dd.a$(rep r 12)$(rep l 14)" notes
	walk few-alice "a$(rep r 28)$(rep 'r................{until ready}' 6)$(rep 'l................' 8).x${o}a${o}r.d.r.b$(rep r 6)"
fi
rm -rf "$here"/walk-*
echo "check-walks: PASS ($walks walks of the reader with the sanitizers: fast and held turns, chapters, sizes, a start in a book's middle, across its files both ways, Contents, Bookmarks, notes, every screen)"

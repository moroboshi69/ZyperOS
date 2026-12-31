#!/bin/sh
# SPDX-License-Identifier: MIT
# The store's pictures of Books, shots/1.png to 5.png, taken from the reader
# itself as a Pixel 2 shows it (640 x 480): it runs with no window in a
# folder of its own with the pack's four books, its buttons pressed by the
# SDK's script for them (ZY_KEYS; the lines of letters are keys.awk's), and
# the script's shot is the picture.
#
#     sh make-shots.sh BOOKS_PROGRAM SDK_DIR OUT_DIR [PYTHON]
set -eu
prog=$1
sdk=$2
out=$3
python=${4:-python3}
here=$(dirname "$prog")
tools=$(dirname "$0")
run="$here/shots-run"
rm -rf "$run"
mkdir -p "$run/data" "$out"
cp "$prog" "$here/zyper.manifest" "$run/"
cp -R "$here/data/faces" "$here/data/hyph" "$here/data/books" "$run/data/"
# number, theme, the buttons
shot() {
	rm -f "$run/.zyper/data/state"
	printf '%s' "$3" | awk -v shot="$1" -f "$tools/keys.awk" > "$run/shot.keys"
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SDL_RENDER_DRIVER=software ZY_FONTS="$sdk/build/fonts" ZY_FACTS="$sdk/facts/pixel2.txt" \
		ZY_THEME=$2 ZY_TIME=10:08 ZY_BATTERY=82 BOOKS_QUIET=1 ZY_KEYS="$run/shot.keys" ZY_SHOTS="$run" \
		"$run/books" 2>/dev/null
	"$python" "$tools/bmp-to-png.py" "$run/$1.bmp" "$out/$1.png"
}
still=........................
# X's menu opens and leaves in a motion, and a press in that time is its own: the script waits 20 frames
# after X and after the row taken, as the SDK's own example scripts do
o='..................'
# The shelf; a chapter's first page (Contents, the fourth entry); the Text
# panel over it; Search; a book's own page
# (the shelf as it is once it knows its books)
shot 1 light "{until shelf}$still"
# (a page forward and back again takes the way back's pill off the page)
# (a page's pictures are opened beside the loop: the script waits for the reader's word that all is there)
ready='................{until ready}'
shot 2 light "a.s.ddd.a.r${ready}l$ready"
# (X is Details: its first row is Text)
shot 3 dark "a.s.ddd.a.r${ready}l${ready}x${o}a${o}$still"
# (the script puts Search's words in the keyboard's field and waits for the search's end)
shot 4 light "a.s22a....{type white rabbit}.s{until found}$still"
# (and on the shelf its first row is the book's own page)
shot 5 dark "r.x${o}a${o}$still"
rm -rf "$run"

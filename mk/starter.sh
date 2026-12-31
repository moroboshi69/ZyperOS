#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The free games a new card comes with, laid out as on the card.
#
#   mk/starter.sh OUT        Roms/<folder>/<game>, its cover and its clip in
#                            .media/, its notice in Licenses/Free Games/, and
#                            starter.txt (res/starter/games.txt) into OUT
#   mk/starter.sh --licenses OUT    the notices alone
#   mk/starter.sh --fetch    the games and clips into vendor/starter, from ZyperOS's own
#                            release of them, STARTER_TAG
#   mk/starter.sh --have     whether they are all there, each the one pinned: what an
#                            image build asks first, as it lays them out last
#
# Every game and clip is held to the size and sha256 in res/starter/games.txt, or
# nothing is made. They are not in git (vendor/ is ignored); the covers
# are. VENDOR_DIR is where vendor/ is, the repository's by default.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VENDOR_DIR=${VENDOR_DIR:-$ROOT/vendor}
LIST=$ROOT/res/starter/games.txt
STARTER_TAG=starter-2026-12-22
FROM=${ZYPEROS_STARTER_URL:-https://github.com/tarikbc/ZyperOS/releases/download/$STARTER_TAG}

# The list as a card gets it: without the games an `off` line takes out
listed() {
	awk -F'|' 'NR == FNR { if ($1 == "off") { f = $3; sub(/\.[^.]*$/, "", f); off[$2 "|" f] = 1 } next }
		{ f = $3; sub(/\.[^.]*$/, "", f) }
		$1 == "off" || ($1 ~ /^(game|video|noclip)$/ && ($2 "|" f) in off) { next } { print }' "$LIST" "$LIST"
}

# A game's notice, each `@include FILE` line that repository file's text
notices() { # OUT
	mkdir -p "$1/Licenses/Free Games"
	listed | grep '^game|' | while IFS='|' read -r kind folder file bytes sha author license source notice; do
		[ -f "$ROOT/res/starter/licenses/$notice" ] && [ -n "$notice" ] || { echo "starter: $file has no license notice" >&2; exit 1; }
		while IFS= read -r line || [ -n "$line" ]; do
			case $line in
			'@include '*) cat "$ROOT/${line#@include }" || exit 1 ;;
			*) printf '%s\n' "$line" ;;
			esac
		done < "$ROOT/res/starter/licenses/$notice" > "$1/Licenses/Free Games/$notice" || exit 1
	done
}

sum() { { sha256sum "$1" 2> /dev/null || shasum -a 256 "$1"; } | cut -d' ' -f1; }
held() { # file bytes sha256
	[ -f "$1" ] && [ "$(wc -c < "$1" | tr -d ' ')" = "$2" ] && [ "$(sum "$1")" = "$3" ]
}

case ${1:-} in
--fetch)
	# A release's file names have no spaces, so each file is there by its sum
	listed | grep -E '^(game|video)\|' | while IFS='|' read -r kind folder file bytes sha _; do
		to=$VENDOR_DIR/starter/$folder/$file
		held "$to" "$bytes" "$sha" && continue
		mkdir -p "${to%/*}"
		curl -sSfL -o "$to.new" "$FROM/$sha.bin" || { echo "starter: no $file at $FROM" >&2; exit 1; }
		held "$to.new" "$bytes" "$sha" || { rm -f "$to.new"; echo "starter: $file is not the one pinned" >&2; exit 1; }
		mv "$to.new" "$to"
		echo "  fetched $file"
	done
	exit ;;
--have)
	listed | grep -E '^(game|video)\|' | { bad=0; while IFS='|' read -r kind folder file bytes sha _; do
		held "$VENDOR_DIR/starter/$folder/$file" "$bytes" "$sha" && continue
		echo "starter: $VENDOR_DIR/starter/$folder/$file is missing or not the one pinned" >&2; bad=1
	done; [ $bad = 0 ]; } || { echo "starter: get them first: VENDOR_DIR='$VENDOR_DIR' sh mk/starter.sh --fetch" >&2; exit 1; }
	exit ;;
--licenses) notices "$2"; exit ;;
''|-*) sed -n '5,10p' "$0" | sed 's/^# //' >&2; exit 2 ;;
esac

OUT=$1
rm -rf "$OUT"
mkdir -p "$OUT"
listed | grep -E '^(game|video)\|' | while IFS='|' read -r kind folder file bytes sha _; do
	from=$VENDOR_DIR/starter/$folder/$file
	held "$from" "$bytes" "$sha" || {
		echo "starter: $from is missing or not the one pinned; run mk/starter.sh --fetch" >&2
		exit 1
	}
	mkdir -p "$OUT/Roms/$folder/.media"
	# A clip is a picture only: a game's music may not go out on its own
	[ "$kind" = game ] || ! grep -aq mp4a "$from" || { echo "starter: $from has sound" >&2; exit 1; }
	[ "$kind" = game ] || { cp "$from" "$OUT/Roms/$folder/.media/$file"; continue; }
	cp "$from" "$OUT/Roms/$folder/$file"
	cp "$ROOT/res/starter/covers/${file%.*}.png" "$OUT/Roms/$folder/.media/"
done
notices "$OUT"
listed > "$OUT/starter.txt"

#!/bin/sh
# SPDX-License-Identifier: MIT
# The files of sources.txt: what the pack carries that is not in the
# repository (the two faces for Chinese and Japanese). Each is held to its
# size and its SHA-256, as mk/fetch-vendor.sh holds the cores.
#
#     sh tools/sources.sh           fetch what is not there, check every one
#     sh tools/sources.sh --check   fetch nothing: fail unless every one is
#                                   there and is the file the list names
#
# A file that is there and is another file is never used: with --check it
# stops, and without it the right one is fetched in its place. One that
# cannot be fetched, or comes as other bytes, stops with a line that names
# it, and is not left under its name.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
check=0
[ "${1:-}" != --check ] || check=1
if command -v sha256sum > /dev/null; then sum() { sha256sum "$1" | cut -c1-64; }
elif command -v shasum > /dev/null; then sum() { shasum -a 256 "$1" | cut -c1-64; }
else echo "sources: need sha256sum or shasum" >&2; exit 1; fi
bad=0
while read -r path size sha url; do
	case "$path" in ''|'#'*) continue ;; esac
	file="$here/$path"
	if [ -f "$file" ] && [ "$(wc -c < "$file" | tr -d ' ')" = "$size" ] && [ "$(sum "$file")" = "$sha" ]; then
		continue
	fi
	if [ $check = 1 ]; then
		if [ -f "$file" ]; then echo "sources: STOP: $path is not the file sources.txt names (its SHA-256 is $(sum "$file"))" >&2
		else echo "sources: STOP: $path is not there: sh tools/sources.sh fetches it" >&2; fi
		bad=1
		continue
	fi
	command -v curl > /dev/null || { echo "sources: need curl to fetch $path" >&2; exit 1; }
	mkdir -p "$(dirname "$file")"
	rm -f "$file.part"
	curl -sSfL --max-filesize $((size + 1)) -o "$file.part" "$url" || { rm -f "$file.part"; echo "sources: STOP: $path could not be fetched from $url" >&2; exit 1; }
	got=$(sum "$file.part")
	if [ "$(wc -c < "$file.part" | tr -d ' ')" != "$size" ] || [ "$got" != "$sha" ]; then
		rm -f "$file.part"
		echo "sources: STOP: $url gave another file than sources.txt names (SHA-256 $got, wanted $sha)" >&2
		exit 1
	fi
	mv -f "$file.part" "$file"
	echo "sources: fetched $path"
done < "$here/sources.txt"
[ $bad = 0 ] || exit 1
echo "sources: every file of sources.txt is there and is the one it names"

#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# tools.sh: PVSnesLib (the C compiler, assembler and library of the Super
# Nintendo) in the cache, its official release by its sha256. Prints its home.
#   FETCH_TOOLS   where it is kept (default: the ZyperOS cache)
set -eu
version=4.8.0
case $(uname) in
Darwin)
	file=pvsneslib_480_64b_darwin_release.zip
	sum=9677aa5b31a9ac5c166ca91faab1acad553bca0f4a779b322082f8eb7564b87c
	cache=$HOME/Library/Caches/ZyperOS ;;
Linux)
	file=pvsneslib_480_64b_linux_release.zip
	sum=2ff760177c05fb1cf9f7eb33f5d430ffbac5bccaa90996d70f322f08405cee49
	cache=${XDG_CACHE_HOME:-$HOME/.cache}/zyperos ;;
*) echo "tools.sh: PVSnesLib is pinned for macOS and Linux only" >&2; exit 1 ;;
esac
dir=${FETCH_TOOLS:-$cache/pvsneslib-$version}
if [ ! -f "$dir/ready" ]; then
	mkdir -p "$dir"
	new=$(mktemp -d "$dir/new.XXXXXX")
	trap 'rm -rf "$new"' EXIT
	curl -fsSL -o "$new/$file" "https://github.com/alekmaul/pvsneslib/releases/download/$version/$file"
	if command -v sha256sum >/dev/null; then got=$(sha256sum "$new/$file"); else got=$(shasum -a 256 "$new/$file"); fi
	[ "${got%% *}" = "$sum" ] || { echo "tools.sh: $file has another sha256: ${got%% *}" >&2; exit 1; }
	unzip -q "$new/$file" -d "$new"
	rm -rf "$dir/pvsneslib"
	mv "$new/pvsneslib" "$dir/pvsneslib"
	echo "$sum" > "$dir/ready"
fi
echo "$dir/pvsneslib"

#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The level a kernel states about apps, and whether that kernel was built with
# what the level promises.
#
#   sh apps-level.sh FILE            print the level in a board's
#                                    linux/apps-level: comment lines, then one
#                                    line with a number from 1 to 9999
#   sh apps-level.sh FILE CONFIG     the same, once CONFIG, the .config the
#                                    kernel was made with, has every option
#                                    of board/zyperos/apps-level.needs
#   sh apps-level.sh --sources FILE CONFIG...
#                                    the files a config is made from, the last
#                                    word on an option winning, held to the
#                                    same list as far as they say: an option
#                                    a defconfig does not name is Kconfig's to
#                                    set, so it is printed after the level and
#                                    is no failure, but for one the list has as
#                                    "named". With a whole .config among them,
#                                    not named is not there
#   sh apps-level.sh --image IMAGE CONFIG FILE
#                                    a kernel that is there already, before an
#                                    image takes it: IMAGE states the level in
#                                    FILE, and none where there is no FILE, and
#                                    CONFIG, which that build left beside it,
#                                    has every option. A kernel of another
#                                    tree's build is none for this one
#
# Anything else ends here (1), with a line for each option that is wrong, so a
# build stops and no kernel leaves it whose word is not kept.
needs=$(dirname "$0")/../buildroot/board/zyperos/apps-level.needs
if [ "${1:-}" = --image ]; then
	[ $# = 4 ] && [ -f "$2" ] || { echo "apps-level: no kernel ${2:-}" >&2; exit 1; }
	want=
	[ ! -f "$4" ] || want=$(sh "$0" "$4" "$3") || exit 1
	said=$(strings "$2" | sed -n '/^Linux version /s/.* zyapps=\([^ ]*\) .*/\1/p' | sort -u)
	[ "$said" = "$want" ] ||
		{ echo "apps-level: $2 states ${said:-no level} for apps, and this tree's states ${want:-none}: it is another build's, build it again" >&2; exit 1; }
	exit 0
fi
sources=
[ "${1:-}" = --sources ] && { sources=1; shift; }
file=${1:-}
level=$(sed '/^#/d' "$file") || exit 1
case $level in
[1-9] | [1-9][0-9] | [1-9][0-9][0-9] | [1-9][0-9][0-9][0-9]) ;;
*)
	echo "apps-level: $file has no number from 1 to 9999" >&2
	exit 1 ;;
esac
if [ $# -le 1 ]; then
	[ -z "$sources" ] || { echo "apps-level: --sources with no config" >&2; exit 1; }
	echo "$level"
	exit 0
fi
shift
[ -n "$sources" ] || [ $# = 1 ] || { echo "apps-level: a kernel has one .config, not $#" >&2; exit 1; }
for f in "$needs" "$@"; do
	[ -f "$f" ] || { echo "apps-level: no $f" >&2; exit 1; }
done
# A .config is the whole one, as Kconfig writes it: a defconfig leaves out what
# it does not say, and is no answer for a kernel that was made
[ -n "$sources" ] || grep -q '^# Automatically generated file; DO NOT EDIT\.' "$1" ||
	{ echo "apps-level: $1 is no .config a kernel was made with" >&2; exit 1; }
cat "$@" | awk -v level="$level" -v sources="$sources" -v needs="$needs" -v file="$file" '
	function wrong(what) { print "apps-level: " what > "/dev/stderr"; bad = 1 }
	/^# Automatically generated file; DO NOT EDIT\./ { whole = 1 }
	/^CONFIG_[A-Za-z0-9_]+=/ { n = index($0, "="); is[substr($0, 8, n - 8)] = substr($0, n + 1) }
	/^# CONFIG_[A-Za-z0-9_]+ is not set$/ { is[substr($2, 8)] = "n" }
	END {
		while ((getline line < needs) > 0) {
			if (line ~ /^#/ || line == "") continue
			if (line !~ /^[A-Z0-9_]+=(y|n|y named)$/) { wrong(needs " has a line that is none: " line); continue }
			n = split(line, w, " ")
			split(w[1], o, "=")
			lines++
			if (o[1] in is) {
				if (is[o[1]] != o[2]) wrong("level " level " needs CONFIG_" w[1] ", and this kernel has " is[o[1]] " (" file ")")
			} else if (o[2] == "n") {
				continue
			} else if (sources && !whole && n == 1) {
				left = left " " o[1]
			} else {
				wrong("level " level " needs CONFIG_" w[1] ", and this kernel does not have it (" file ")")
			}
		}
		if (!lines) wrong(needs " lists nothing")
		if (bad) exit 1
		print level left
	}'

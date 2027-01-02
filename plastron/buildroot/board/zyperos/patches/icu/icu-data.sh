#!/bin/sh
# ICU's data without what the .NET ports never read, before ICU is built with
# it (external.mk):
#
#   sh icu-data.sh ICUPKG DERB GENRB DATA       DATA: icudt<version>l.dat
#
# ICU is on a handheld for PortMaster's .NET runtime alone (ports.config), and
# its data is the largest library of the image: 31.6 MiB, 15 of the packed
# root. .NET calls ICU through a fixed list of functions (dotnet/runtime,
# src/native/libs/System.Globalization.Native/pal_icushim_internal.h, the
# same groups from 8.0.12 to main): names of languages, countries and
# calendars, dates, numbers, currencies, time zones, collation and search,
# normalization, domain names (UTS 46). None of them reads these:
#
#   *.cnv                     tables of old character sets (ucnv_)
#   brkitr/*.dict             words of Chinese, Japanese, Thai, Lao, Khmer and
#                             Burmese, for a line's breaks (ubrk_open; .NET
#                             only has ubrk_openRules, with rules of its own)
#   unit/                     names of units (umeasfmt_, unumf_)
#   translit/                 one script written in another (utrans_)
#   unames.icu                the characters' names (u_charName)
#   confusables.cfu           letters that look alike (uspoof_)
#   *.spp                     the old profiles of host names (usprep_)
#
# Microsoft leaves the same groups out of the ICU it builds for phones and
# browsers (dotnet/icu, icu-filters/). All else stays, every language of it.
#
# brkitr/root.res names the dictionaries, and ICU's tools keep no data whose
# parts are missing, so it is written again without them: from its own text,
# as derb gives it, so a new ICU's rules are never an old one's.
#
# A group that is not there any more, or a result that lacks anything else,
# stops the build: a new ICU keeps its data some other way then.
set -eu
[ $# -eq 4 ] || { echo "usage: icu-data.sh ICUPKG DERB GENRB DATA" >&2; exit 2; }
ICUPKG=$1 DERB=$2 GENRB=$3 DATA=$4
die() { echo "icu-data: $*" >&2; exit 1; }
[ -f "$DATA" ] || die "no $DATA"
for tool in "$ICUPKG" "$DERB" "$GENRB"; do
	[ -x "$tool" ] || die "no $tool: a host-icu from before external.mk asked for it is built again with host-icu-dirclean, or CLEAN=1"
done
# ICU configured again (make icu-reconfigure) finds the data as this left it
done=${DATA%/*}/icu-data.done
[ ! -f "$done" ] || [ "$(cat "$done")" != "$(cksum < "$DATA")" ] || exit 0
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

"$ICUPKG" -l "$DATA" | LC_ALL=C sort > "$W/all"
: > "$W/out.txt"
for group in '\.cnv$' '^brkitr/.*\.dict$' '^unit/' '^translit/' '^unames\.icu$' '^confusables\.cfu$' '\.spp$'; do
	grep -e "$group" "$W/all" >> "$W/out.txt" || die "nothing in $DATA is $group"
done
LC_ALL=C sort -o "$W/out.txt" "$W/out.txt"
LC_ALL=C comm -23 "$W/all" "$W/out.txt" > "$W/keep"

mkdir -p "$W/old" "$W/new/brkitr" "$W/slim"
"$ICUPKG" -d "$W/old" -x brkitr/root.res "$DATA"
"$DERB" -s "$W/old/brkitr" -d "$W" root.res
# Out: the dictionaries, and the list of parts, which genrb writes itself for
# each name it is told is one. Each table of the text is four spaces in
awk '
	/^    (%%DEPENDENCY|dictionaries|lstm) *[:{]/ { skip = 1 }
	/^    boundaries *[:{]/ { part = 1 }
	!skip { if (part) sub(/^        [a-z_]+/, "&:process(dependency)"); print }
	/^    }/ { skip = 0; part = 0 }
' "$W/root.txt" > "$W/new/root.txt"
grep -q 'word:process(dependency) *{ "word.brk" }' "$W/new/root.txt" ||
	die "brkitr/root.res does not read as it did: its rules are not in $(tr '\n' ' ' < "$W/new/root.txt")"
! grep -q '\.dict"' "$W/new/root.txt" || die "brkitr/root.res still names a dictionary"
"$GENRB" -q -e UTF-8 -s "$W/new" -d "$W/new/brkitr" root.txt

# The file keeps its name: it is the name of everything inside it too. And
# icupkg knows a list by its .txt, and looks for all it reads under -s
slim=$W/slim/${DATA##*/}
cp "$DATA" "$slim" && chmod u+w "$slim"
echo brkitr/root.res > "$W/new/add.txt"
(cd "$W/new" && "$ICUPKG" -s . -a add.txt -r ../out.txt "$slim")
"$ICUPKG" -l "$slim" | LC_ALL=C sort > "$W/now"
cmp -s "$W/keep" "$W/now" || die "the new data does not hold what it has to"
was=$(wc -c < "$DATA") now=$(wc -c < "$slim")
cat "$slim" > "$DATA"
cksum < "$DATA" > "$done"
echo "icu-data: $((was / 1024)) KB, now $((now / 1024)): $(grep -c . "$W/out.txt") parts that no .NET port reads are out"

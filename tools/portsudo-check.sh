#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-portsudo: the sudo a port finds at the end of its PATH
# (res/portmaster/sudo), which runs its command as it is.
#
# A port script with the line some are made with, ESUDO=${ESUDO:-sudo}, after
# ZyperOS's own ESUDO="" (read from res/portmaster/control.txt), writes a
# governor through $ESUDO tee with its errors thrown away. It is started with
# the PATH line of launch.sh's run_port, taken from there; without that line
# the same script writes nothing, which is the fault this is for.
set -u
T=$(mktemp -d "${TMPDIR:-/tmp}/portsudo-check.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }
is() { [ "$2" = "$3" ] && ok "$1" || bad "$1: \"$2\", not \"$3\""; }
command -v bash > /dev/null || { echo "check-portsudo: bash is needed (the ports' shell)"; exit 1; }

# As mk/payload.sh lays it out, with its own lines, and a PATH with the
# tools this needs and no sudo of the computer's
export ZYPEROS_DIR="$T/ZyperOS" ROOT="$PWD" P="$T/ZyperOS"
mkdir -p "$T/tools" "$P"
for t in sh bash cat tee env rm mkdir; do
	w=$(command -v $t) && printf '#!/bin/sh\nexec "%s" "$@"\n' "$w" > "$T/tools/$t" && chmod +x "$T/tools/$t"
done
sed -n '/portmaster\/bin"$/p;/portmaster\/bin\/sudo"$/p' mk/payload.sh > "$T/lay.sh"
sh -e "$T/lay.sh"
[ -x "$P/portmaster/bin/sudo" ] && ok "payload.sh puts it on the card" || bad "payload.sh does not put portmaster/bin/sudo there"
line=$(sed -n '/^run_port() {/,/^}/s/^[[:space:]]*\(export PATH=.*[^ ]\) &&$/\1/p' sd/zyperos/launch.sh)
is "run_port gives it to a port, last in its PATH" "$line" 'export PATH="$PATH:$ZYPEROS_DIR/portmaster/bin"'
grep -v '^[[:space:]]*#' sd/zyperos/launch.sh | grep -c 'portmaster/bin' > "$T/n"
is "and to nothing else" "$(cat "$T/n")" 1

{ grep '^ESUDO=' res/portmaster/control.txt; cat << 'EOF'; } > "$T/port.sh"
ESUDO=${ESUDO:-sudo}
echo performance | $ESUDO tee "$1" > /dev/null 2>&1
EOF
start() { ( PATH="$T/tools"; [ "$1" = with ] && eval "$line"; bash "$T/port.sh" "$T/governor" ); }
echo ondemand > "$T/governor"; start without
is "a port's \${ESUDO:-sudo} with no sudo writes nothing" "$(cat "$T/governor")" ondemand
start with
is "with it, the same line writes" "$(cat "$T/governor")" performance

su() { ( PATH="$T/tools"; eval "$line"; sudo "$@" ) 2> "$T/err"; }
# A command that says each word it was given, and ends with 7
printf '#!/bin/sh\nfor a; do printf "[%%s]" "$a"; done\nexit 7\n' > "$T/tools/say"; chmod +x "$T/tools/say"
is "words with spaces and an empty one stay" "$(su say 'a b' '' '*')" '[a b][][*]'
su say > /dev/null; is "its command's result code" $? 7
is "the options ports use" "$(su -E -n -S -H -u root say x)" '[x]'
is "written together or long" "$(su -nE --preserve-env=A,B --user=root -uroot -g root -- say -E)" '[-E]'
is "the command's own options are its own" "$(su say -u nobody -l)" '[-u][nobody][-l]'
is "NAME=value before the command" "$(su A='1 2' B=3 sh -c 'echo "$A,$B"')" '1 2,3'
is "the input is the command's, with -S too" "$(echo in | su -S cat)" in
for w in "-u nobody say" "-g games say" "-i" "-s" "-l" "-e file" "-u" "" "-E"; do
	# shellcheck disable=SC2086
	out=$(su $w); rc=$?
	if [ $rc = 1 ] && [ -z "$out" ] && grep -q '^sudo (ZyperOS): ' "$T/err"; then ok "sudo $w: refused, and said"
	else bad "sudo $w: rc $rc, \"$out\""; fi
done
su nothere 2> /dev/null; is "a command that is not there" $? 127
printf '#!/bin/sh\necho own\n' > "$T/tools/sudo"; chmod +x "$T/tools/sudo"
is "a system's own sudo comes first" "$(su say)" own

[ "$fails" -eq 0 ] && { echo "check-portsudo: ok"; exit 0; }
echo "check-portsudo: $fails failed"; exit 1

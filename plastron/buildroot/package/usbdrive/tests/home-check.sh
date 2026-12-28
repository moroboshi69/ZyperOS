#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# usbdrive mounts a card again in one place, card_home, and only after it
# asked luns_free (src/luns.h) whether a drive still has one open: a card the
# handheld mounts while the computer can write it is wrecked. luns-check
# holds what luns_free answers; this holds that nothing in src/usbdrive.c
# goes past it. Run from the repository's top (make check-usbdrive); another
# usbdrive.c can be named.
F=${1:-plastron/buildroot/package/usbdrive/src/usbdrive.c}
fails=0
fail() { echo "  FAIL $1"; fails=$((fails + 1)); }

# FUNCTION's body, from its line to the closing brace in the first column
body() { awk -v f="$1(" '/^[a-z]/ && index($0, f) { on = 1 } on { print } on && /^}/ { exit }' "$F"; }

for fn in card_on second_release; do
	n=$(grep -cE "[^a-z_]$fn\\(\\)" "$F")
	[ "$n" = 1 ] || fail "$fn() is called in $n places of $F, not in card_home alone"
done
grep -q 'datapart start' "$F" || fail "no datapart start in $F: look for how it mounts the card now"
[ "$(grep -c 'datapart start' "$F")" = 1 ] || fail "the card is mounted outside card_on"
home=$(body card_home)
[ -n "$home" ] || fail "no card_home in $F"
asks=$(echo "$home" | grep -n 'if (!luns_free(GADGET)) held();' | head -n 1 | cut -d: -f1)
mounts=$(echo "$home" | grep -nE 'card_on\(\)|second_release\(\)' | head -n 1 | cut -d: -f1)
[ -n "$asks" ] && [ -n "$mounts" ] && [ "$asks" -lt "$mounts" ] ||
	fail "card_home does not ask luns_free before it mounts"
# held() never comes back: it ends in the power-off
[ "$(body held | grep -vE '^}$' | tail -n 1 | tr -d '\t')" = 'power_off();' ] || fail "held() does not end in the power-off"
if [ "$fails" -gt 0 ]; then
	echo "home-check: $fails failed"
	exit 1
fi
echo "home-check: a card is mounted again in one place, once no drive has one open"

#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# A USB gadget bound with no cable in (SSH over USB on, no computer there), and
# the plug after it. The controller's soft reset ends only with the PHY's
# clock, and the PHY of a port with no cable is off: the reset stayed pending,
# ended at the next plug and wiped the controller's registers, so a dongle was
# never seen. The functions of both drivers, out of the kernel patch, which
# holds them whole, run over a controller and a port that
# tools/usbsetup-check.c plays. The drivers as they were, out of the same
# patch, must fail at the named cases and pass the others. Host compiler only,
# no kernel.
#
#   tools/usbsetup-check.sh
set -eu
cd "$(dirname "$0")/.."
P=plastron/buildroot/board/px2/patches/linux/9-px2-usb2phy-on-for-setup.patch
T=$(mktemp -d)
on_exit() {
	exit_rc=$?
	rm -rf "$T"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap on_exit EXIT
# GNU patch, which a kernel build uses, takes a change with fewer lines on one
# side as the start or the end of the file, and refuses it. macOS's patch and
# git apply take it, so nothing here would show that.
awk '
	function done() { if (hunk && lead != tail) { print "usbsetup-check: unequal context at patch line " hunk " (" lead " before, " tail " after)"; bad = 1 } }
	/^diff / { done(); hunk = 0; next }
	/^@@ / { done(); hunk = NR; lead = tail = changed = 0; next }
	hunk && /^ / { if (!changed) lead++; tail++; next }
	hunk && /^[+-]/ { changed = 1; tail = 0 }
	END { done(); exit bad }' "$P" >&2
# A whole function out of side.c, by its first line
whole() { sed -n "/^$1(.*[^;]\$/,/^}/p" "$T/$v/side.c"; }
for v in new old; do
	mkdir "$T/$v"
	[ $v = new ] && away=- || away=+
	# One side of the patch: the lines both have, and its own
	awk -v away="$away" '/^diff /{on = 0} /^@@ /{on = 1; next} on && substr($0, 1, 1) != away {print substr($0, 2)}' "$P" > "$T/$v/side.c"
	{
		[ $v = old ] || {
			whole 'static void rockchip_usb2phy_otg_power_on'
			whole 'static void rockchip_usb2phy_otg_power_off'
			whole 'static void rockchip_usb2phy_chg_opmode'
			whole 'static int rockchip_usb2phy_set_mode'
			whole 'int dwc2_phy_setup_begin'
			whole 'void dwc2_phy_setup_end'
			whole 'static void dwc2_phy_hcd_added'
		}
		whole 'static void rockchip_usb2phy_otg_sm_work'
		whole 'static void rockchip_chg_detect_work'
		whole 'static int dwc2_hsotg_pullup'
		whole 'int dwc2_hsotg_resume'
		whole 'static void dwc2_conn_id_status_change'
	} > "$T/$v/driver.h"
	[ $v = new ] && n=12 || n=5
	[ "$(grep -c '^}' "$T/$v/driver.h")" = $n ] || { echo "usbsetup-check: the functions are not whole in ${P##*/} ($v)" >&2; exit 1; }
	[ $v = new ] && def=-DNEW || def=
	# shellcheck disable=SC2086
	${CC:-cc} -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Werror -O1 $def -I"$T/$v" -o "$T/$v/check" tools/usbsetup-check.c
done
"$T/new/check"
if "$T/old/check" > "$T/old/out"; then
	echo "usbsetup-check: the drivers without the patch pass too: this check sees nothing" >&2
	exit 1
fi
grep FAIL "$T/old/out" | sort | uniq -c | sed 's/^ *//' > "$T/old/fails"
for w in 'the bind is good, no reset hangs' 'the host starts' 'the PHY is on, and the computer meets the gadget' \
	'the host starts at the next plug' 'the host is there with the power' 'the bind says so, and asks for no reset' \
	"the host starts and the port's own 5 V comes" 'the PHY stays on under the host'; do
	grep -q "FAIL $w\$" "$T/old/fails" || { echo "usbsetup-check: the drivers without the patch do not fail at: $w" >&2; cat "$T/old/out" >&2; exit 1; }
done
echo "usbsetup-check: ok (the drivers without the patch fail as the handheld did)"
DONE=1

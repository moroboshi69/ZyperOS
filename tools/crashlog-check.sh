#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# plastron's /usr/sbin/crashlog against a stand-in pstore folder: a panic's
# dump becomes a crash-*.txt report with the kernel's last lines and is let
# go, a console that ends in the kernel's own restart says nothing, one that
# ends some other way (a reset Linux did not ask for) is a report too, the
# RCU stall panic is set at every start, and only the newest CRASH_KEEP
# reports stay; the launcher's own crash (--launcher RECORD) is a report the
# same way, once, and touches nothing of the kernel's; a start's marker on the
# card (ZYSTART) left by a start that lost its RAM before the home is a report
# too, W when the kernel's line has U-Boot's zyreset=chip; and on a board
# with no pstore (the Brick), the session's marker and the PMIC's word: H W
# after a warm restart, H X after a power-off the PMIC made, nothing for a
# battery that ran out; and a console that lost its power-off line in the RAM
# is no reset after a clean stop (zyperos.init's shutdown.txt, let go at the
# start after). A reset as a USB adapter's Wi-Fi came up says so in the
# summary (wifi=usb). The RK817's reason for a start: E for the reset line
# (0x14, RESET or a dip of the power), W for the chip's watchdog (0x04). A
# record says whose it is only when something in it proves it: ZyperOS's,
# another system's (no summary then), or not known; a packed one is unpacked
# when it is deflate, and else kept whole beside the report; and the version is
# the one that ran, never the next one's. Every record here is made up. The
# boot partition is the device's, so not here. Runs with
# the computer's sh; the device's is busybox 1.37's ash.
set -u
CRASHLOG=plastron/buildroot/board/px2/rootfs-overlay/usr/sbin/crashlog
T=$(mktemp -d "${TMPDIR:-/tmp}/crashlog-check.XXXXXX")
trap 'rm -rf "$T"' EXIT
# As root with the right to mount (a cloud VM, a privileged container),
# crashlog's own `mount -t pstore` put the computer's pstore over the
# stand-in folder: nothing could be written in it, and it stayed mounted.
# This mount refuses, as mount does for a user on CI.
mkdir "$T/bin"
printf '#!/bin/sh\nexit 32\n' > "$T/bin/mount"
# The kernel's log, for the RK817's word where no RK817_ON gives it: each read
# of it is counted
printf '#!/bin/sh\necho read >> "%s"\ncat "%s" 2> /dev/null\n' "$T/log-reads" "$T/kernel-log" > "$T/bin/dmesg"
chmod +x "$T/bin/mount" "$T/bin/dmesg"
PATH=$T/bin:$PATH
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }

run() {
	# "ask": the RK817's word from the kernel's log, as on a handheld
	if [ "$on_source" = ask ]; then unset RK817_ON; else export RK817_ON="$on_source"; fi
	PSTORE=$T/pstore RCU_PANIC=$T/rcu RUN_REPORT=$T/run-report CRASH_DIR=$T/logs CRASH_KEEP=3 \
		LASTBOOT=$T/lastboot ZYSTART=$T/card/.plastron/starting.txt CMDLINE=$T/cmdline SYSTEM_FILE=$T/system \
		ZYSTART_SYNC_PID=$T/sync-pid KMSG=$T/kmsg CRASHLOG_DONE=$T/done sh "$CRASHLOG" > "$T/out" 2>&1
	# the marker's sync, in crashlog's background, done before the next step
	if [ -s "$T/sync-pid" ]; then
		while kill -0 "$(cat "$T/sync-pid")" 2> /dev/null; do sleep 0.05; done
		rm -f "$T/sync-pid"
	fi
}
fresh() {
	rm -rf "$T/pstore" "$T/logs" "$T/run-report" "$T/lastboot" "$T/card" "$T/log-reads" "$T/system"
	mkdir -p "$T/pstore"
	echo 0 > "$T/rcu"
	echo 'root=/dev/mmcblk0p2 rootwait=20 zyperos.slot=a' > "$T/cmdline"
	on_source=
}
MARK=$T/card/.plastron/starting.txt
reports() { ls "$T/logs" 2> /dev/null | grep -c '^crash-.*\.txt$'; }

echo "nothing kept: nothing said"
fresh
run
[ "$(reports)" = 0 ] && ok "no report" || bad "a report with nothing in pstore"
[ "$(cat "$T/rcu")" = 1 ] && ok "the RCU stall panic is on" || bad "panic_on_rcu_stall is $(cat "$T/rcu")"
[ ! -f "$T/lastboot" ] && ok "no summary for the launcher" || bad "a summary with nothing in pstore"

echo "a panic"
fresh
printf '<0>[  61.2] watchdog: BUG: soft lockup - CPU#2 stuck for 22s! [zyperos.elf:412]\n<0>[  61.3] Kernel panic - not syncing: softlockup: hung tasks\n' > "$T/pstore/dmesg-ramoops-0"
printf '[  40.0] usb 1-1: new device\r\n[  61.3] Kernel panic - not syncing: softlockup: hung tasks\r\n' > "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 1 ] && ok "one report" || bad "$(reports) reports for one panic: $(cat "$T/out")"
r=$(ls "$T/logs"/crash-*.txt 2> /dev/null | head -n 1)
grep -q 'stopped with a panic' "$r" 2> /dev/null && grep -q 'soft lockup - CPU#2' "$r" &&
	ok "it says a panic, with the dump" || bad "the report lacks the panic or its dump"
grep -q 'new device' "$r" 2> /dev/null && ok "and the end of the console" || bad "no console in the report"
grep -q "$(printf '\r')" "$r" 2> /dev/null && bad "carriage returns left in the report" || ok "plain line ends"
[ ! -f "$T/pstore/dmesg-ramoops-0" ] && ok "the dump is let go" || bad "the dump is still in pstore"
[ -f "$T/run-report" ] && ok "the report stays for setuplog" || bad "no report left for setuplog"
# The start after, as the kernel leaves it: the dump gone, and its console
# that start's own, which ended in a restart asked for
printf '[  90.0] reboot: Restarting system\n' > "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 1 ] && ok "said once: the next start adds nothing" || bad "the next start said it again"
# Two reports in one second each keep their own file
printf 'Kernel panic\n' > "$T/pstore/dmesg-ramoops-0"
run
printf 'Kernel panic\n' > "$T/pstore/dmesg-ramoops-0"
run
[ "$(reports)" -ge 2 ] && ok "a second report in the same second is a file of its own" ||
	bad "$(reports) reports after two more panics"

echo "a console that ends in the kernel's own restart"
fresh
printf '[ 200.1] zyperos: restart for System Update\n[ 201.0] reboot: Restarting system\n' > "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 0 ] && ok "no report after a restart asked for" || bad "a report after a normal restart"
printf '[ 300.0] reboot: Power down\n' > "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 0 ] && ok "nor after a power-off" || bad "a report after a power-off"

echo "a reset without the kernel's restart"
fresh
printf '[  52.7] mmc0: card status 0x900\n[  53.0] rockchip-thermal: thermal shutdown\n' > "$T/pstore/console-ramoops-0"
run
r=$(ls "$T/logs"/crash-*.txt 2> /dev/null | head -n 1)
grep -q 'reset before this start' "$r" 2> /dev/null && grep -q 'thermal shutdown' "$r" &&
	ok "a report of the reset, with the console" || bad "no report of a reset: $(cat "$T/out")"

echo "a clean stop whose kernel line the RAM lost (an R36H off and on within seconds)"
STOP=$T/card/.plastron/shutdown.txt
# zyperos.init's stop ran: its file on the card. The console's end, as the
# R36H's RAM kept it: the power-off line with bits gone, or not there at all
fresh
mkdir -p "${STOP%/*}"
echo 'stop at 2026-12-15 01:18:50, uptime 18.69 s: the start'"'"'s marker gone' > "$STOP"
printf '[   18.687344] cardslot: stopped\n[   19.043770] panel-generic-dsi ff450000.dsi.0: Skipping unprepare of already unprepared panel[   11.04<652] reboot: Xowes eown\n' \
	> "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 0 ] && [ ! -f "$T/lastboot" ] && ok "a power-off line with bits gone after a clean stop: nothing" ||
	bad "a report after a clean stop: $(cat "$T/out")"
[ ! -f "$STOP" ] && ok "  ...the stop's file let go" || bad "  ...the stop's file is still there"
grep -q 'ended with a clean stop' "$T/kmsg" 2> /dev/null && ok "  ...said in the kernel's log" || bad "  ...not said in the kernel's log"
fresh
mkdir -p "${STOP%/*}"
echo 'stop at 2026-12-15 01:18:30, uptime 13.53 s' > "$STOP"
printf '[   11.780504] zyperos: power: POWER pressed\n[   13.528070] hwdog: stopped at the shutdown\n[   13.850931] panel-generic-dsi ff450000.dsi.0: Skipping unprepare of already unprepared panel\n' \
	> "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 0 ] && ok "no power-off line at all after a clean stop: nothing" || bad "a report after a clean stop with no last line"
# The same console with no clean stop: a reset, as before; and the file a
# start before left is no word on the start after
printf '[   11.780504] zyperos: power: POWER pressed\n[   13.528070] hwdog: stopped at the shutdown\n' > "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 1 ] && grep -q 'reset before this start' "$(ls "$T/logs"/crash-*.txt | head -n 1)" &&
	ok "the same console with no clean stop since: a reset" ||
	bad "no reset report without a clean stop: $(reports) reports"

echo "the newest three kept"
fresh
mkdir -p "$T/logs"
for d in 20261101-000000 20261102-000000 20261103-000000 20261104-000000; do
	echo old > "$T/logs/crash-$d.txt"
done
echo "not a report" > "$T/logs/zyperos.log"
printf 'Kernel panic\n' > "$T/pstore/dmesg-ramoops-1"
run
[ "$(reports)" = 3 ] && ok "three reports left" || bad "$(reports) reports left, not 3"
[ ! -f "$T/logs/crash-20261101-000000.txt" ] && [ ! -f "$T/logs/crash-20261102-000000.txt" ] &&
	[ -f "$T/logs/crash-20261104-000000.txt" ] && ok "the oldest went" || bad "the wrong ones went: $(ls "$T/logs")"
[ -f "$T/logs/zyperos.log" ] && ok "other files left alone" || bad "zyperos.log went"

echo "the launcher's own crash (crashlog --launcher, src/crashrec.h)"
fresh
printf 'crash: SIGSEGV (code 1) at 0x10 in thread zyperos, pid 812, ZyperOS 1.1.1\ncrash: backtrace, each frame the binary and its offset (addr2line -e with this build):\n/mnt/SDCARD/ZyperOS/zyperos(+0x8a1c4)[0x5585e8a1c4]\r\n/lib/libc.so.6(+0x2773c)[0x7f9a12773c]\n' > "$T/record"
launcher() {
	PSTORE=$T/pstore RCU_PANIC=$T/rcu RUN_REPORT=$T/run-report CRASH_DIR=$T/logs CRASH_KEEP=3 CRASHLOG_DONE=$T/done \
		sh "$CRASHLOG" --launcher "$T/record" > "$T/out" 2>&1
}
launcher
[ "$(reports)" = 1 ] && ok "one report" || bad "$(reports) reports for the launcher's crash: $(cat "$T/out")"
r=$(ls "$T/logs"/crash-*.txt 2> /dev/null | head -n 1)
grep -q "launcher stopped with SIGSEGV" "$r" 2> /dev/null && ok "it says the launcher stopped, and with which signal" ||
	bad "the report does not say the launcher's signal"
grep -q 'at 0x10 in thread zyperos' "$r" 2> /dev/null && grep -q 'zyperos(+0x8a1c4)' "$r" &&
	ok "with the record: the address, the thread and the backtrace" || bad "the record is not in the report"
grep -q "$(printf '\r')" "$r" 2> /dev/null && bad "carriage returns left in the report" || ok "plain line ends"
[ ! -f "$T/record" ] && ok "the record is let go" || bad "the record is still there"
[ ! -f "$T/run-report" ] && ok "setuplog's report left alone" || bad "a launcher's crash became setuplog's report"
[ "$(cat "$T/rcu")" = 0 ] && ok "nothing of the kernel's done" || bad "the launcher's crash set the RCU panic"
launcher
[ "$(reports)" = 1 ] && ok "said once: no record, nothing more" || bad "a report with no record"
: > "$T/record"
launcher
[ "$(reports)" = 1 ] && ok "an empty record says nothing" || bad "a report of an empty record"
printf 'Kernel panic\n' > "$T/pstore/dmesg-ramoops-0"
printf 'crash: SIGBUS (code 2) at 0x7f00 in thread zyperos-after\n' > "$T/record"
launcher
[ "$(reports)" = 2 ] && [ -f "$T/pstore/dmesg-ramoops-0" ] &&
	ok "the kernel's dumps are left for the boot's own run" || bad "the launcher mode took the kernel's dump"

# The summary the launcher says (ZyperOS's src/lastboot.h): reason, stage,
# the kernel's time and its last line, from what the kernel kept
summary_is() {   # what, reason, stage, kernel_time
	if grep -qx "reason=$2" "$T/lastboot" 2> /dev/null && grep -qx "stage=$3" "$T/lastboot" &&
	   grep -qx "kernel_time=$4" "$T/lastboot" && grep -q '^time=' "$T/lastboot" && grep -q '^last=' "$T/lastboot"; then
		ok "$1: $2 $3 at $4"
	else
		bad "$1: the summary is $(tr '\n' ' ' < "$T/lastboot" 2> /dev/null)"
	fi
}
echo "the summary for the launcher"
fresh
printf '[    0.430312] Waiting for root device /dev/mmcblk0p2...\r\n[    0.556257] mmcblk0: mmc0:aaaa SN128 119 GiB\r\n' > "$T/pstore/console-ramoops-0"
run
summary_is "stopped in the kernel before the card's partitions: the chip's watchdog" W K1 0.556257
grep -qx 'last=\[    0.556257\] mmcblk0: mmc0:aaaa SN128 119 GiB' "$T/lastboot" && ok "the last line, plain" ||
	bad "the last line: $(grep last= "$T/lastboot")"
fresh
printf '[    0.558306]  mmcblk0: p1 p2 p3 p4\n[    0.570133] VFS: Mounted root (squashfs filesystem) readonly\n' > "$T/pstore/console-ramoops-0"
run
summary_is "the card found, not init" W K2 0.570133
fresh
printf '[    0.558306]  mmcblk0: p1 p2 p3 p4\n[    0.572807] Run /sbin/init as init process\n[    0.701220] zyboot: stage=C1\n[    0.903400] zyboot: stage=C3\n[   14.200000] exfat: something\n' > "$T/pstore/console-ramoops-0"
run
summary_is "the card's check, a reset" W C3 14.200000
fresh
printf '[    0.720000] zyboot: stage=L1\n[    1.736000] zyperos: first frame at 1.736 s\n[  121.000000] zyperos: watchdog: the loop has not come round for 60 s: the screen off, a restart at 120 s\n[  181.000000] zyperos: watchdog: the loop has not come round for 120 s: an emergency sync, and a restart\n[  181.050000] sysrq: Emergency Sync\n[  181.100000] sysrq: Resetting\n' > "$T/pstore/console-ramoops-0"
run
summary_is "the launcher's watchdog after the home" W H 181.100000
fresh
printf '<3>[  243.1] INFO: task zyperos.elf:412 blocked for more than 120 seconds.\n<0>[  243.2] Kernel panic - not syncing: hung_task: blocked tasks\n' > "$T/pstore/dmesg-ramoops-0"
printf '[    0.720000] zyboot: stage=L1\n[  243.2] Kernel panic - not syncing: hung_task: blocked tasks\n' > "$T/pstore/console-ramoops-0"
run
summary_is "hung_task's panic" T L1 243.2
# The kernel's line from the start holds the hung_task settings
# (boot-prelude.cmd's sysctl.kernel.hung_task_panic=1): a console from the
# start is an oops's P, not a T. Every report said T (a Pixel 2, 2026-11-30).
fresh
printf '<1>[    2.190511] Unable to handle kernel NULL pointer dereference at virtual address 00000000000000f1\n<0>[    2.193607] Kernel panic - not syncing: Oops: Fatal exception in interrupt\n' > "$T/pstore/dmesg-ramoops-0"
printf '[    0.000000] Kernel command line: root=/dev/mmcblk0p2 panic=10 sysctl.kernel.hung_task_timeout_secs=60 sysctl.kernel.hung_task_panic=1\n[    1.989294] zyperos: first frame at 1.987 s\n[    2.193607] Kernel panic - not syncing: Oops: Fatal exception in interrupt\n' > "$T/pstore/console-ramoops-0"
run
summary_is "an oops, the hung_task settings on the kernel's line" P H 2.193607
fresh
printf '<4>[   20.43] Waiting for root device /dev/mmcblk0p2...\n<0>[   20.44] VFS: Cannot open root device "mmcblk0p2"\n<0>[   20.45] Kernel panic - not syncing: VFS: Unable to mount root fs\n' > "$T/pstore/dmesg-ramoops-0"
run
summary_is "rootwait gave up" R K1 20.45
fresh
printf '<0>[ 3600.1] watchdog: BUG: soft lockup - CPU#2 stuck for 22s! [retroarch:812]\n<0>[ 3600.2] Kernel panic - not syncing: softlockup: hung tasks\n' > "$T/pstore/dmesg-ramoops-0"
run
summary_is "a lockup an hour in, its start's lines gone" P H 3600.2
fresh
printf '[    1.736000] zyperos: first frame at 1.736 s\n[  900.000000] rk817: battery 3%%\n' > "$T/pstore/console-ramoops-0"
run
summary_is "a reset after the home with nothing to say" X H 900.000000
fresh
printf '[    1.736000] zyperos: first frame at 1.736 s\n[  300.000000] zyperos: watchdog: the loop came round again after 64 s: the screen on\n[  900.000000] rk817: battery 3%%\n' > "$T/pstore/console-ramoops-0"
run
summary_is "the launcher's watchdog came back, then a reset" X H 900.000000
grep -q '^report=crash-.*\.txt$' "$T/lastboot" && ok "the report's name" || bad "no report= in the summary"

fresh
printf '<0>[  121.4] Kernel panic - not syncing: watchdog pretimeout event\n' > "$T/pstore/dmesg-ramoops-0"
printf '[    0.572807] Run /sbin/init as init process\n[  121.4] Kernel panic - not syncing: watchdog pretimeout event\n' > "$T/pstore/console-ramoops-0"
run
summary_is "the chip's watchdog's first stage, its pre-timeout panic" W C1 121.4

echo "the chip's watchdog, from U-Boot"
fresh
echo 'root=/dev/mmcblk0p2 zyperos.slot=a zyreset=chip' > "$T/cmdline"
printf '[    1.736000] zyperos: first frame at 1.736 s\n[  900.000000] rk817: battery 3%%\n' > "$T/pstore/console-ramoops-0"
run
summary_is "a reset after the home that U-Boot read as the chip's own" W H 900.000000
r=$(ls "$T/logs"/crash-*.txt 2> /dev/null | head -n 1)
grep -q "U-Boot read the reset as: chip" "$r" 2> /dev/null && ok "the report names the chip's reset" || bad "no chip's reset in the report"
fresh
echo 'root=/dev/mmcblk0p2 zyreset=wdt' > "$T/cmdline"
printf '[  10.0] zyboot: stage=L1\n[  30.0] reboot: Restarting system\n' > "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 0 ] && [ ! -f "$T/lastboot" ] && ok "a console that ends in a restart says nothing, zyreset or not" ||
	bad "a report after a restart asked for"

echo "a USB adapter's Wi-Fi, as the reset came"
usb_reset() {   # what, the summary's wifi= line or none, the console's lines after the home
	fresh
	echo 'root=/dev/mmcblk0p2 zyperos.slot=a zyreset=chip' > "$T/cmdline"
	printf "[    4.451000] zyperos: first frame at 4.451 s\n$3" > "$T/pstore/console-ramoops-0"
	run
	got=$(sed -n '/^wifi=/p' "$T/lastboot" 2> /dev/null)
	[ -f "$T/lastboot" ] && [ "$got" = "$2" ] && ok "$1: ${2:-no wifi=}" ||
		bad "$1: '$got', wanted '$2': $(cat "$T/lastboot" 2> /dev/null)"
}
UP='[    4.700000] wifi: a USB adapter comes up\n[    4.924275] RTW: Invalid Channel 0 of Band 0\n'
usb_reset "a reset as it comes up" wifi=usb "$UP"
usb_reset "a reset as it came up, the battery's line ahead of it" wifi=usb "[    4.690000] battery: 3862 mV, -412 mA as a USB adapter's Wi-Fi comes up\n$UP"
usb_reset "a reset once it was up for its time" "" "$UP"'[   34.700000] wifi: a USB adapter up for 30 s\n'
usb_reset "a reset after it went down" "" "$UP"'[   20.000000] wifi: a USB adapter goes down\n'
usb_reset "a reset as it comes up a second time" wifi=usb \
	"$UP"'[   20.000000] wifi: a USB adapter goes down\n[   40.000000] wifi: a USB adapter comes up\n'
usb_reset "a reset with no adapter" "" '[    9.000000] rk817: battery 87\n'
usb_reset "the launcher's own watchdog as it comes up" "" \
	"$UP"'[  121.000000] zyperos: watchdog: the loop has not come round for 60 s: the screen off, an emergency sync, and a restart\n'
# Its Bluetooth says the same with lines of its own, beside Wi-Fi's
BT='[    6.100000] bluetooth: a USB adapter comes up\n'
bt_reset() {
	usb_reset "$1" "$2" "$4"
	got=$(sed -n '/^bt=/p' "$T/lastboot")
	[ "$got" = "$3" ] && ok "$1: ${3:-no bt=}" || bad "$1: '$got', wanted '$3'"
}
bt_reset "Bluetooth, as it comes up" "" bt=usb "$BT"
bt_reset "Bluetooth, up for its time" "" "" "$BT"'[   36.100000] bluetooth: a USB adapter up for 30 s\n'
bt_reset "Bluetooth, turned off" "" "" "$BT"'[   12.000000] bluetooth: a USB adapter goes down\n'
bt_reset "both as they come up" wifi=usb bt=usb "$UP$BT"
fresh
printf '<0>[    4.9] Kernel panic - not syncing: Fatal exception\n' > "$T/pstore/dmesg-ramoops-0"
printf "[    4.451000] zyperos: first frame at 4.451 s\n$UP" > "$T/pstore/console-ramoops-0"
run
[ -f "$T/lastboot" ] && ! grep -q '^wifi=' "$T/lastboot" && ok "a panic as it comes up is the panic's: no wifi=" ||
	bad "a panic as it comes up: $(cat "$T/lastboot" 2> /dev/null)"
echo "the reset line, as the RK817 says"
fresh
echo 'root=/dev/mmcblk0p2 zyperos.slot=b zyreset=chip' > "$T/cmdline"
printf '[    1.736000] zyperos: first frame at 1.736 s\n[   49.511022] usbrole: lines now\n' > "$T/pstore/console-ramoops-0"
on_source=0x14
run
summary_is "RESET pressed on the home" E H 49.511022
r=$(ls "$T/logs"/crash-*.txt 2> /dev/null | head -n 1)
grep -q "the reset line was pulled low (0x14)" "$r" 2> /dev/null && ! grep -q "watchdog or its thermal" "$r" &&
	ok "the report names the reset line, not the watchdog" || bad "the report: $(head -5 "$r" 2> /dev/null)"
fresh
echo 'root=/dev/mmcblk0p2 zyreset=chip' > "$T/cmdline"
printf '[    2.1] zyboot: stage=L1\n[    4.901000] 8188eu: up\n' > "$T/pstore/console-ramoops-0"
on_source=0x14
run
summary_is "the reset line in a start" E L1 4.901000
fresh
echo 'root=/dev/mmcblk0p2 zyreset=chip' > "$T/cmdline"
printf '[    2.1] zyboot: stage=L1\n[    4.700000] wifi: a USB adapter comes up\n[    4.901000] 8188eu: up\n' > "$T/pstore/console-ramoops-0"
on_source=0x14
run
summary_is "the reset line as a USB adapter's Wi-Fi comes up" E L1 4.901000
grep -q '^wifi=usb$' "$T/lastboot" && ok "and the summary keeps the adapter: Wi-Fi off this start" || bad "no wifi=usb: $(cat "$T/lastboot")"
fresh
echo 'root=/dev/mmcblk0p2 zyreset=chip' > "$T/cmdline"
printf '[    1.736000] zyperos: first frame at 1.736 s\n[  900.000000] end\n' > "$T/pstore/console-ramoops-0"
on_source=0x04
run
summary_is "the chip's own watchdog, 0x04" W H 900.000000
for on in 0x94 0x54 0x80 junk ""; do
	fresh
	printf '[    1.736000] zyperos: first frame at 1.736 s\n[  900.000000] end\n' > "$T/pstore/console-ramoops-0"
	on_source=$on
	run
	summary_is "started by \"$on\": not the reset line's" X H 900.000000
done
fresh
printf '[    1.736000] zyperos: first frame at 1.736 s\n[  900.000000] zyperos: watchdog: 64 s without the loop: an emergency sync, and a restart\n' > "$T/pstore/console-ramoops-0"
on_source=0x14
run
summary_is "the launcher's watchdog said it: its own" W H 900.000000

echo "the kernel's log, read for the RK817's word only when there is something to report"
printf '[    0.9] rk817-charger rk817-charger: battery at start: 49%% from the voltage; off 0 min, on 0x14, sampled 3815 mV\n' > "$T/kernel-log"
reads() { [ -f "$T/log-reads" ] && wc -l < "$T/log-reads" | tr -d ' ' || echo 0; }
fresh
on_source=ask
run
[ "$(reads)" = 0 ] && [ "$(reports)" = 0 ] && ok "nothing kept: not read" || bad "nothing kept: read $(reads) times, $(reports) reports"
fresh
printf '[  900.0] zyperos: first frame\n[  901.0] reboot: Power down\n' > "$T/pstore/console-ramoops-0"
on_source=ask
run
[ "$(reads)" = 0 ] && [ "$(reports)" = 0 ] && ok "a power-off that was asked for: not read" || bad "a power-off: read $(reads) times, $(reports) reports"
fresh
printf '[    1.736000] zyperos: first frame at 1.736 s\n[   49.511022] end\n' > "$T/pstore/console-ramoops-0"
on_source=ask
run
summary_is "RESET pressed, with no word from U-Boot" E H 49.511022
[ "$(reads)" = 1 ] && ok "and the log read once" || bad "the log read $(reads) times"

echo "the start's marker, for a reset that took the RAM"
fresh
run
grep -qx 'stage=C1' "$MARK" 2> /dev/null && grep -q '^start=' "$MARK" && ok "every start makes its marker, C1" ||
	bad "no marker made: $(cat "$MARK" 2> /dev/null)"
[ "$(reports)" = 0 ] && ok "and a start with no marker before it says nothing" || bad "a report with no marker"
printf 'stage=L1\n' >> "$MARK"
run
summary_is_nt() {   # what, reason, stage: a summary with no kernel_time
	if grep -qx "reason=$2" "$T/lastboot" 2> /dev/null && grep -qx "stage=$3" "$T/lastboot" &&
	   ! grep -q '^kernel_time=' "$T/lastboot" && grep -q '^time=' "$T/lastboot"; then
		ok "$1: $2 $3, no kernel time"
	else
		bad "$1: the summary is $(tr '\n' ' ' < "$T/lastboot" 2> /dev/null)"
	fi
}
summary_is_nt "a start that stopped at L1, nothing kept, no chip's reason" X L1
r=$(ls "$T/logs"/crash-*.txt 2> /dev/null | head -n 1)
grep -q "did not reach ZyperOS's home" "$r" 2> /dev/null && grep -q 'its last step L1' "$r" &&
	ok "the report says the start and its step" || bad "the report: $(cat "$r" 2> /dev/null)"
[ "$(grep -c '^stage=' "$MARK")" = 1 ] && grep -qx 'stage=C1' "$MARK" && ok "the marker is this start's now" ||
	bad "the marker: $(cat "$MARK")"
fresh
run
echo 'root=/dev/mmcblk0p2 zyreset=wdt' > "$T/cmdline"
printf 'stage=U2\nstage=L' >> "$MARK"
run
summary_is_nt "the chip's watchdog, a cut last line" W U2
fresh
run
rm -f "$MARK"
run
[ "$(reports)" = 0 ] && ok "a marker the home removed: nothing" || bad "a report after a start that reached the home"
fresh
run
printf '[  10.0] zyboot: stage=L1\n[  12.0] reboot: Power down\n' > "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 0 ] && ok "a marker with a console that ends in a power-off: the console says" ||
	bad "a report from the marker with the kernel's power-off kept"

fresh
run
echo 'root=/dev/mmcblk0p2 zyreset=chip' > "$T/cmdline"
printf 'stage=L1\n' >> "$MARK"
on_source=0x14
run
summary_is_nt "a start that stopped at L1, the reset line" E L1

echo "a board with no pstore: the session's marker and the PMIC's word (the Brick's)"
SESS=$T/card/.plastron/session.txt
brick() {   # the PMIC's two registers
	SESSION=$SESS PMIC_STATUS="$1" PMIC_OFF_KEY=0x01 PMIC_OFF_LOW=0x08 PMIC_OFF_HEAT=0x80 run
}
fresh
brick "0x01 0x02"
[ -f "$SESS" ] && grep -q '^start=' "$SESS" && ok "every start makes its session's marker too" ||
	bad "no session's marker: $(cat "$SESS" 2> /dev/null)"
[ "$(reports)" = 0 ] && ok "a first start says nothing" || bad "a report at a first start"
grep -q 'power-on status 0x01, power-off status 0x02' "$T/kmsg" 2> /dev/null &&
	ok "the PMIC's registers said in the kernel's log" || bad "the kernel's log: $(cat "$T/kmsg" 2> /dev/null)"
rm -f "$MARK" "$SESS"
brick "0x01 0x02"
[ "$(reports)" = 0 ] && ok "after a clean stop (both markers gone): nothing" || bad "a report after a clean stop"
rm -f "$MARK"
brick "0x00 0x00"
summary_is_nt "the home reached, then a warm restart (the chip's watchdog)" W H
r=$(ls "$T/logs"/crash-*.txt 2> /dev/null | head -n 1)
grep -q "reached ZyperOS's home and ended without" "$r" 2> /dev/null && grep -q "the chip's own reset" "$r" &&
	ok "the report says the session and the PMIC's word" || bad "the report: $(cat "$r" 2> /dev/null)"
[ -f "$SESS" ] && [ -f "$MARK" ] && ok "this start's markers made again" || bad "the markers were not made again"
fresh
brick "0x01 0x02"
rm -f "$MARK"
brick "0x01 0x01"
summary_is_nt "the home reached, then POWER held until the PMIC turned it off" X H
r=$(ls "$T/logs"/crash-*.txt 2> /dev/null | head -n 1)
grep -q "POWER held until the PMIC" "$r" 2> /dev/null && ok "the report says POWER was held" || bad "the report: $(cat "$r" 2> /dev/null)"
fresh
brick "0x01 0x02"
rm -f "$MARK"
brick "0x01 0x08"
[ "$(reports)" = 0 ] && [ ! -f "$T/lastboot" ] && ok "a battery that ran out is no crash" ||
	bad "a report for an empty battery: $(cat "$T/lastboot" 2> /dev/null)"
fresh
brick "0x01 0x02"
printf 'stage=L1\n' >> "$MARK"
brick "0x00 0x00"
summary_is_nt "a start that stopped at L1, the PMIC saying a warm restart" W L1
fresh
brick "0x01 0x02"
printf 'stage=L1\n' >> "$MARK"
brick "0x01 0x80"
summary_is_nt "a start that stopped at L1, then the PMIC's heat" X L1
r=$(ls "$T/logs"/crash-*.txt 2> /dev/null | head -n 1)
grep -q "for the heat" "$r" 2> /dev/null && ok "the report says the heat" || bad "the report: $(cat "$r" 2> /dev/null)"
fresh
brick "0x01 0x02"
rm -f "$MARK"
brick "junk"
summary_is_nt "the home reached, no PMIC's word to read" X H
fresh
run
rm -f "$MARK"
SESSION= run
[ ! -f "$SESS" ] && [ "$(reports)" = 0 ] && ok "a board with no SESSION makes none and says nothing (the Pixel 2)" ||
	bad "a session's marker or a report without SESSION"
grep -q "nothing to report" "$T/kmsg" 2> /dev/null && bad "a battery line without the PMIC" || ok "no PMIC, no PMIC's lines"

echo "whose record it is, and which version ran"
# A start of ZyperOS's, its version line with it or not, and one of another
# system's, each with a panic at its end. The system that starts now is always
# the one after, 9.9.9-next
START='[    0.000000] Linux version 7.1.2 (someone@somewhere) (gcc 14) #1 SMP\n[    0.000000] Kernel command line: root=/dev/mmcblk0p2 zyperos.slot=b zyperos.trial=1\n[    0.558306]  mmcblk0: p1 p2 p3 p4\n[    0.701220] zyboot: stage=C1\n'
RAN='[    0.790000] zyboot: version=9.9.8-ran\n'
HOME_='[    1.736000] zyperos: first frame at 1.736 s\n'
PANIC='[  900.100000] Kernel panic - not syncing: Fatal exception\n'
OTHER='[    0.000000] Linux version 5.5.5 (made@up) (gcc 9) #7 SMP PREEMPT\n[    0.000000] Kernel command line: root=/dev/mmcblk1p9 quiet\n[   12.000000] elsewhere: a service of its own\n[   64.000000] INFO: task kworker/0:1:22 blocked for more than 30 seconds.\n[   64.100000] Kernel panic - not syncing: hung_task: blocked tasks\n'
next_starts() { fresh; printf 'version 9.9.9-next\nupdate 1\ndevice handheld\n' > "$T/system"; }
newest() { ls "$T/logs"/crash-*.txt 2> /dev/null | tail -n 1; }
has() { grep -q -- "$2" "$1" 2> /dev/null; }
# A record packed as a kernel packs it: "zlib" in zlib's own wrapper with a
# 4 KB window, "raw" with no wrapper (Linux 7.1.2's pstore_compress)
packed_as() {
	python3 -I -c 'import sys, zlib
way = {"zlib": (12, 4), "raw": (-15, 8)}[sys.argv[1]]
c = zlib.compressobj(6, zlib.DEFLATED, *way)
sys.stdout.buffer.write(c.compress(sys.stdin.buffer.read()) + c.flush())' "$1"
}

next_starts
printf "$START$RAN$HOME_$PANIC" > "$T/pstore/dmesg-ramoops-0"
run
r=$(newest)
has "$r" "^ZyperOS's kernel stopped with a panic" && has "$r" "^Whose: ZyperOS's" && ok "a panic of ZyperOS's says so" ||
	bad "ZyperOS's own panic: $(head -12 "$r" 2> /dev/null)"
has "$r" '^System version: 9.9.8-ran$' && has "$r" '^Kernel: 7.1.2$' && ok "with the version and the kernel that ran" ||
	bad "the version that ran: $(grep -E 'ersion|Kernel:' "$r" 2> /dev/null)"
has "$r" '^The system that starts now: version 9.9.9-next' && ok "and the one that starts now, said as that" || bad "no word on the system that starts now"
has "$T/lastboot" '^version=9.9.8-ran$' && has "$T/lastboot" '^device=handheld$' && ok "the summary has the version that ran" ||
	bad "the summary: $(tr '\n' ' ' < "$T/lastboot" 2> /dev/null)"
next_starts
run
has "$T/kmsg" '^zyboot: version=9.9.9-next$' && ok "every start says its version in the kernel's log" ||
	bad "the kernel's log at a start: $(cat "$T/kmsg" 2> /dev/null)"

next_starts
printf "$START$HOME_$PANIC" > "$T/pstore/dmesg-ramoops-0"
touch -t 202612010203.04 "$T/pstore/dmesg-ramoops-0"
run
r=$(newest)
has "$r" '^System version: not known' && ! has "$r" '^System version: 9' && has "$r" '^The system that starts now: version 9.9.9-next' &&
	ok "a record with no version in it: not known, and the next one named as the next" || bad "no version in the record: $(grep -i version "$r" 2> /dev/null)"
[ -f "$T/lastboot" ] && ! has "$T/lastboot" '^version=' && ok "and none in the summary" || bad "the summary: $(tr '\n' ' ' < "$T/lastboot" 2> /dev/null)"
has "$r" '^Made: 2026-12-01 02:03:04' && ok "the time the record was made, which the kernel gives its file" || bad "no time: $(grep Made "$r" 2> /dev/null)"

others() {   # what: a report of another system's record, and no restart of ZyperOS's
	r=$(newest)
	! has "$r" "ZyperOS's kernel stopped" && ! has "$r" "^System version:" && has "$r" "^Whose: another system's" &&
		has "$r" '^Kernel: 5.5.5$' && ok "$1: another system's, its kernel named" || bad "$1: $(head -12 "$r" 2> /dev/null)"
	[ ! -f "$T/lastboot" ] && ok "  ...and no restart for the launcher to say" || bad "  ...a summary: $(tr '\n' ' ' < "$T/lastboot")"
}
next_starts
printf "$OTHER" > "$T/pstore/dmesg-ramoops-0"
run
others "another system's panic"
has "$r" 'hung_task: blocked tasks' && [ ! -f "$T/pstore/dmesg-ramoops-0" ] && ok "  ...kept in the report, and let go" || bad "  ...not kept, or still in pstore"
next_starts
printf "$OTHER" | sed 's/^\(\[[^]]*\]\)/<5>\1[    T1]/' > "$T/pstore/dmesg-ramoops-0"
run
others "the same from a kernel that says each line's thread"
for way in zlib raw; do
	next_starts
	printf "$OTHER" | packed_as $way > "$T/pstore/dmesg-ramoops-0.enc.z"
	run
	others "the same, packed ($way)"
	has "$r" 'elsewhere: a service of its own' && has "$r" 'hung_task: blocked tasks' && has "$r" 'unpacked here' &&
		[ ! -f "$T/pstore/dmesg-ramoops-0.enc.z" ] && ok "  ...unpacked, and let go" || bad "  ...not unpacked: $(wc -c < "$r") bytes of report"
done
next_starts
printf "$START$RAN$HOME_$PANIC" | packed_as raw > "$T/pstore/dmesg-ramoops-0.enc.z"
run
r=$(newest)
has "$r" "^ZyperOS's kernel stopped with a panic" && has "$r" '^System version: 9.9.8-ran$' && summary_is "a packed panic of ZyperOS's" P H 900.100000 ||
	bad "a packed panic of ZyperOS's: $(head -12 "$r" 2> /dev/null)"

# Packed in a way that is not deflate, carriage returns and all
whole() {   # what, the record kept whole beside its report
	r=$(newest)
	k=$(sed -n 's/^Kept whole beside this report: //p' "$r" 2> /dev/null)
	[ -n "$k" ] && cmp -s "$T/packed" "$T/logs/$k" && ok "$1: kept whole beside the report" || bad "$1: not kept whole: $(ls "$T/logs" 2> /dev/null)"
	has "$r" "^Type: dmesg, .* Size: $(($(wc -c < "$T/packed"))) bytes" && ok "  ...its type and its size said" || bad "  ...no type and size"
	[ "$(LC_ALL=C tr -d '\n\040-\176' < "$r" | wc -c | tr -d ' ')" = 0 ] && ok "  ...and none of it put through as text" || bad "  ...its bytes are in the report"
	[ ! -f "$T/pstore/dmesg-ramoops-0.enc.z" ] && ok "  ...and let go of" || bad "  ...still in pstore"
	[ ! -f "$T/lastboot" ] && ok "  ...and no restart for the launcher to say" || bad "  ...a summary: $(tr '\n' ' ' < "$T/lastboot")"
}
next_starts
python3 -I -c 'import sys
sys.stdout.buffer.write(b"\x28\xb5\x2f\xfd" + bytes((i * 167 + i // 7) & 255 for i in range(30000)))' > "$T/packed"
cp "$T/packed" "$T/pstore/dmesg-ramoops-0.enc.z"
run
whole "packed in another way"
has "$r" '^Whose: not known' && ! has "$r" "ZyperOS's kernel stopped" && has "$r" 'It begins with 28 b5 2f fd' && ok "  ...whose: not known" ||
	bad "  ...whose: $(grep Whose "$r" 2> /dev/null)"
# Its file goes with its report
for d in 20991101-000000 20991102-000000 20991103-000000; do echo new > "$T/logs/crash-$d.txt"; done
printf 'Kernel panic\n' > "$T/pstore/dmesg-ramoops-0"
run
[ -z "$(ls "$T/logs" | grep '^packed-')" ] && [ "$(reports)" = 3 ] && ok "  ...and gone once its report is" || bad "  ...left behind: $(ls "$T/logs")"

next_starts
i=0
{ printf "$OTHER"; while [ $i -lt 400 ]; do echo "[  100.$i] line $i of $((i * 7919 % 1000))"; i=$((i + 1)); done; } | packed_as zlib |
	python3 -I -c 'import sys
b = bytearray(sys.stdin.buffer.read()); n = len(b) * 2 // 3; b[n:n + 40] = b"\xff" * 40; sys.stdout.buffer.write(b)' > "$T/packed"
cp "$T/packed" "$T/pstore/dmesg-ramoops-0.enc.z"
run
whole "packed, with bits lost in the RAM"
has "$r" "^Whose: another system's" && ok "  ...whose, from what could be read before them" || bad "  ...whose: $(grep Whose "$r" 2> /dev/null)"

# A card that takes nothing: the one copy is the RAM's
next_starts
cp "$T/packed" "$T/pstore/dmesg-ramoops-0.enc.z"
echo "no folder" > "$T/logs"
run
cmp -s "$T/packed" "$T/pstore/dmesg-ramoops-0.enc.z" && has "$T/run-report" 'Left where it is, in the RAM' &&
	ok "a card that takes no copy: left in the RAM, and said" || bad "a packed record lost with a card that takes nothing"

next_starts
printf '<0>[  900.1] Kernel panic - not syncing: Fatal exception\n' > "$T/pstore/dmesg-ramoops-0"
run
r=$(newest)
has "$r" "whose it was is not known" && ! has "$r" "ZyperOS's kernel stopped" && has "$r" '^Whose: not known' &&
	summary_is "a panic that says nothing of whose it is: not known, and the restart said" P H 900.1 ||
	bad "a record with no proof: $(head -5 "$r" 2> /dev/null)"

next_starts
printf "$OTHER" | sed '$d' > "$T/pstore/console-ramoops-0"
run
others "another system's log, reset without its kernel's restart"
next_starts
{ printf "$OTHER" | sed '$d'; echo '[   65.0] reboot: Power down'; } > "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 0 ] && ok "another system's log that ends in a power-off: nothing" || bad "a report of another system's power-off"

next_starts
printf "$OTHER" > "$T/pstore/dmesg-ramoops-0"
printf "$START$RAN$HOME_" > "$T/pstore/console-ramoops-0"
run
r=$(newest)
summary_is "another system's old panic beside a reset of ZyperOS's: the reset's" X H 1.736000
has "$r" '^The handheld was reset before this start' && has "$r" '^System version: 9.9.8-ran$' && has "$r" "^Whose: another system's" &&
	has "$r" "^Whose: ZyperOS's" && ok "  ...and each record's owner" || bad "  ...the report: $(grep -E 'Whose|reset|version' "$r" 2> /dev/null)"
next_starts
printf "$OTHER" > "$T/pstore/dmesg-ramoops-0"
printf "$START$RAN$HOME_"'[   90.0] reboot: Restarting system\n' > "$T/pstore/console-ramoops-0"
run
[ "$(reports)" = 1 ] && [ ! -f "$T/lastboot" ] && has "$(newest)" "^No panic and no reset of ZyperOS's" &&
	ok "the same after a restart ZyperOS asked for: kept, and nothing of ZyperOS's" || bad "another system's old panic after a restart asked for"

# A console whose start went under the lines of a card that reads nothing
next_starts
printf '[  130.689260] hwdog: watching the launcher'"'"'s heartbeat, /run/zyperos-heartbeat: 150 s unchanged is a stuck launcher\n[  130.700000] SQUASHFS error: Unable to read a block\n' > "$T/pstore/console-ramoops-0"
run
has "$(newest)" "^Whose: ZyperOS's" && ok "only the watchdog's line on the launcher left: ZyperOS's" || bad "the watchdog's line: $(grep Whose "$(newest)" 2> /dev/null)"

# The marker on the card says the version that ran too, with nothing in the RAM
next_starts
echo 'version 9.9.8-ran' > "$T/system"
run
echo 'version 9.9.9-next' > "$T/system"
printf 'stage=L1\n' >> "$MARK"
run
r=$(newest)
has "$r" '^System version: 9.9.8-ran$' && has "$T/lastboot" '^version=9.9.8-ran$' && ok "a start that lost its RAM: the version its marker has" ||
	bad "the marker's version: $(grep -i version "$r" "$T/lastboot" 2> /dev/null)"
next_starts
run
printf 'stage=L1\n' >> "$MARK"
printf "$OTHER" | sed '$d' > "$T/pstore/console-ramoops-0"
echo 'root=/dev/mmcblk0p2 zyreset=chip' > "$T/cmdline"
run
r=$(newest)
summary_is_nt "a start that stopped at L1, then another system reset by the chip" X L1
has "$r" 'another system ran after it' && ! has "$r" 'U-Boot read the reset' && ok "  ...the chip's reset is not that start's" ||
	bad "  ...the report: $(head -4 "$r" 2> /dev/null)"
next_starts
echo 'version 9.9.8-ran' > "$T/system"
brick "0x01 0x02"
rm -f "$MARK"
echo 'version 9.9.9-next' > "$T/system"
brick "0x00 0x00"
has "$(newest)" '^System version: 9.9.8-ran$' && ok "a session that ended badly with no pstore: its marker's version" ||
	bad "the session's version: $(grep -i version "$(newest)" 2> /dev/null)"

echo "one record, for the setup's log (crashlog --record)"
one() { PSTORE=$T/pstore KMSG=$T/kmsg CRASHLOG_DONE=$T/done sh "$CRASHLOG" --record "$1" > "$T/out" 2>&1; }
fresh
printf "$OTHER" | packed_as zlib > "$T/pstore/dmesg-ramoops-0.enc.z"
one "$T/pstore/dmesg-ramoops-0.enc.z" && has "$T/out" "^Whose: another system's" && has "$T/out" 'hung_task: blocked tasks' &&
	[ -f "$T/pstore/dmesg-ramoops-0.enc.z" ] && ok "whose it is and its lines, the record left to its caller" || bad "a record: $(head -5 "$T/out")"
cp "$T/packed" "$T/pstore/dmesg-ramoops-1.enc.z"
! one "$T/pstore/dmesg-ramoops-1.enc.z" && has "$T/out" 'Left where it is, in the RAM' && ok "false for one it cannot show" || bad "a record it cannot read: $(head -5 "$T/out")"
grep -q 'CRASHLOG --record "\$f" && rm -f' "${CRASHLOG%crashlog}setuplog" && ! grep -q 'tail -c [0-9]* "*\$f' "${CRASHLOG%crashlog}setuplog" &&
	ok "and setuplog reads a record no other way" || bad "setuplog cuts a record as text"

[ "$fails" = 0 ] && echo "ok: crashlog keeps a panic's and a reset's report, once, and its summary for the launcher, and the launcher's own report" && exit 0
exit 1

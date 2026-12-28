#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-portcpu: the CPU's settings after a port (launch.sh's cpu_keep
# and cpu_back, taken from there), over a folder that does what Linux does:
# ondemand's settings go with it and come back as the kernel's own.
set -u
T=$(mktemp -d "${TMPDIR:-/tmp}/portcpu-check.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
fails=0
is() {
	if [ "$2" = "$3" ]; then echo "  ok   $1"
	else echo "  FAIL $1: \"$2\", not \"$3\""; fails=$((fails + 1)); fi
}
S=sd/zyperos/launch.sh
sed -n '/^CPUFREQ=/,/^run_port() {/p' $S | sed '$d' > "$T/cpu.sh"
grep -q '^cpu_back() {' "$T/cpu.sh" || { echo "check-portcpu: FAIL no cpu_back in $S"; exit 1; }
. "$T/cpu.sh"
CPUFREQ=$T/cpufreq
LOG=$T/log
P=$CPUFREQ/policy0

# A write as Linux takes it
governor() {
	[ "$(cat "$P/scaling_governor")" = "$1" ] && return
	echo "$1" > "$P/scaling_governor"
	rm -rf "$O"
	[ "$1" != ondemand ] || { mkdir -p "$O"; echo 10000 > "$O/sampling_rate"; echo 95 > "$O/up_threshold"; }
}
# The highest clock: what was set, and what Linux shows, cut by the heat
top() {
	echo "$1" > "$T/set"
	if [ "$HEAT" -lt "$1" ]; then echo "$HEAT"; else echo "$1"; fi > "$P/scaling_max_freq"
}
heat() { HEAT=$1; top "$(cat "$T/set")"; }
cpu_put() {
	echo "${1#"$CPUFREQ"/}" >> "$T/written"
	case $1 in
	*/scaling_governor) governor "$2" ;;
	*/ignore_nice_load) ;;   # one the kernel does not take
	*/scaling_max_freq) [ "$2" -ge "$(cat "$P/scaling_min_freq")" ] && top "$2" ;;
	*/scaling_min_freq) [ "$2" -le "$(cat "$P/scaling_max_freq")" ] && echo "$2" > "$1" ;;
	*) [ -f "$1" ] && echo "$2" > "$1" ;;
	esac
}
boot() {
	rm -rf "$CPUFREQ" "$T/written" "$LOG"
	mkdir -p "$P" "$O"
	echo ondemand > "$P/scaling_governor"; echo 1296000 > "$P/cpuinfo_max_freq"; HEAT=9999999; top 1296000; echo 408000 > "$P/scaling_min_freq"
	echo 50000 > "$O/sampling_rate"; echo 80 > "$O/up_threshold"
	: > "$T/written"; : > "$LOG"
}
now() { echo $(cat "$P/scaling_governor" "$P/scaling_max_freq" "$P/scaling_min_freq" "$O/sampling_rate" "$O/up_threshold" 2>&1); }
AS="ondemand 1296000 408000 50000 80"

# Where the kernel keeps them: one folder for all, or one a policy (Linux
# makes the second where the policies have governors of their own)
for O in "$CPUFREQ/ondemand" "$P/ondemand"; do
	echo "ondemand's settings in ${O#"$T"/}:"
	boot; cpu_keep; cpu_back
	is "a port that touches nothing: nothing written, nothing said" "$(now) $(cat "$T/written" "$LOG")" "$AS "
	boot; cpu_keep; governor performance; governor ondemand
	is "(performance and back leaves the kernel's own)" "$(now)" "ondemand 1296000 408000 10000 95"
	cpu_back
	is "a port that puts its governor back: ondemand's settings are ours again" "$(now)" "$AS"
	is "and the governor is not written" "$(grep -c governor "$T/written")" 0
	is "said in the log, in one line" "$(grep -c "the CPU's settings put back: .*sampling_rate 10000 to 50000, .*up_threshold 95 to 80$" "$LOG")" 1
	boot; cpu_keep; governor performance; cpu_back
	is "one killed under performance: ondemand, and its settings" "$(now)" "$AS"
	boot; cpu_keep; top 1200000; echo 1200000 > "$P/scaling_min_freq"; cpu_back
	is "one that set the limits" "$(now)" "$AS"
	boot; echo 1008000 > "$P/scaling_min_freq"; cpu_keep; echo 408000 > "$P/scaling_min_freq"; top 600000; cpu_back
	is "a highest clock under our lowest" "$(now)" "ondemand 1296000 1008000 50000 80"
	boot; heat 1008000; cpu_keep; heat 9999999; cpu_back
	is "started hot and ended cool: the heat's cut is no setting" "$(now) $(cat "$T/set")" "$AS 1296000"
	is "and nothing is said" "$(cat "$LOG")" ""
	boot; cpu_keep; heat 1008000; cpu_back; is "ended hot: nothing is said" "$(cat "$LOG")" ""
	heat 9999999; is "and all is there once it is cool" "$(now) $(cat "$T/set")" "$AS 1296000"
	boot; top 816000; cpu_keep; cpu_back
	is "a lower highest clock that a killed game left" "$(now)" "$AS"
	boot; echo 0 > "$O/ignore_nice_load"; cpu_keep; echo 1 > "$O/ignore_nice_load"; cpu_back
	is "one the kernel does not take is not said to be back" "$(cat "$LOG")" ""
done
rm -rf "$CPUFREQ"; : > "$LOG"; cpu_keep; cpu_back
is "a computer without cpufreq: nothing" "$(cat "$LOG")" ""

# port_strays ends what the port left running, by its group
is "run_port keeps them before MP4's follower, and puts them back once, after the port, what it left and the follower" \
	"$(sed -n '/^run_port() {/,/^}/p' $S | grep -v '^[[:space:]]*#' | grep -oE '^	+cpu_keep$|--mp4-follow|port_strays port$|wait "\$follow"|^	+cpu_back$' | tr -d '\t"$' | tr '\n' ',')" \
	"cpu_keep,--mp4-follow,port_strays port,wait follow,cpu_back,"
is "port_strays ends its whole group" \
	"$(sed -n '/^port_strays() {/,/^}/p' $S | grep -v '^[[:space:]]*#' | grep -oE 'kill -(TERM|KILL) -"\$PORT_PID"' | tr -d '"$' | tr '\n' ',')" \
	"kill -TERM -PORT_PID,kill -KILL -PORT_PID,"

[ "$fails" -eq 0 ] && { echo "check-portcpu: ok"; exit 0; }
echo "check-portcpu: $fails failed"; exit 1

#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-appsound: an app's sound beside MP4's (tools/appsound.h), on
# Linux with real alsa-lib. What it does is in tools/appsound-check.c.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
if [ "$(uname -s)" != Linux ]; then
	echo "check-appsound: skipped here, not Linux (sockets with their files, sealed memory, alsa-lib)"
	exit 0
fi
CC=${CC:-cc}
W=$(mktemp -d)
# Ends 1 unless it reached DONE=1, also where bash 3.2 ends 0 (tools/exit-trap-check.py)
on_exit() {
	exit_rc=$?
	rm -rf "$W"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap on_exit EXIT
$CC -O2 -g -std=gnu11 -fPIC -DPIC -shared -Wall -Wextra -Werror -Isrc -o "$W/zymix.so" \
	plastron/buildroot/package/zyperos-eq/src/zymix.c -lasound -lm
$CC -O2 -g -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror -Isrc -ffunction-sections -Wl,--gc-sections \
	${APPSOUND_CFLAGS:-} -o "$W/appsound" tools/appsound-check.c src/pcmmix.c src/spawn.c -lasound -lm -lpthread
$CC -O2 -Wall -Wextra -o "$W/chain" tools/eqchain-try.c -lasound
export ZYPEROS_MIX_V1="mix-app-$$" ZYPEROS_MIX_PCM=1 ZYPEROS_EQ_FILE="$W/eq" MIX_FAKE="$W/fake" MIX_RECORD="$W/heard"
printf 'ZEQ1\002\000\000\000\000\000\000\000\000\000\000\000' > "$W/eq"
: > "$W/heard"
sh sd/zyperos/eq-port.sh --door 40 "$W/zymix.so" > "$W/app.conf"
sh sd/zyperos/eq-port.sh --after "$W/app.conf" > "$W/app.hook"
! grep -q 'session\|zyrelay' "$W/app.conf" || { echo "  FAIL an app's ALSA file names the session, or has the relay"; exit 1; }
HOME=$W XDG_CONFIG_HOME=$W/xdg ALSA_CONFIG_PATH=${ALSA_CONF:-/usr/share/alsa/alsa.conf}:$W/app.hook \
	"$W/appsound" "$W/chain" 2> "$W/err" || { rc=$?; sed 's/^/  said: /' "$W/err" | tail -n 30; echo "check-appsound: FAILED ($rc)"; exit 1; }
DONE=1

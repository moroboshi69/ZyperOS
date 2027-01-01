#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# /etc/init.d/bluetooth's lock (TrimUI's two scripts): what the script starts
# and leaves running must not keep it, or the launcher shows "Turning on..."
# for as long as Bluetooth is on (src/btjob.h). Each script's own lock() and
# daemon() are run, with a daemon that stays, and the lock is asked for once
# that daemon runs: until then the shell's child still has the lock, as 8>&- is
# done in it, after the fork, and the script can have ended before. And once
# with the 8>&- taken out, which must be found.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d /tmp/zyperos-bt-script-XXXXXX) || exit 1
trap 'for p in "$T"/*.pid; do [ -f "$p" ] && kill "$(cat "$p")" 2> /dev/null; done; rm -rf "$T"' EXIT
fails=0
fail() { echo "  FAIL $1"; fails=$((fails + 1)); }

# The computer's flock where it has one, else perl's, as in wifi-start-check.sh
mkdir "$T/bin"
command -v flock > /dev/null || {
	cat > "$T/bin/flock" << 'EOF'
#!/bin/sh
exec perl -MFcntl=:flock -e 'open(my $f, ">&=", $ARGV[0]) or die "flock: $!\n"; flock($f, LOCK_EX) or die "flock: $!\n"' "$1"
EOF
	chmod +x "$T/bin/flock"
}
PATH="$T/bin:$PATH"
free() { perl -MFcntl=:flock -e 'open(my $f, "<", $ARGV[0]) or exit 2; exit(flock($f, LOCK_SH | LOCK_NB) ? 0 : 1)' "$1"; }

# The daemon: it says that it runs, which is after its shell closed what it was
# told to close, and stays
cat > "$T/bin/stays" << 'EOF'
#!/bin/sh
echo runs > "$1"
exec sleep 60
EOF
chmod +x "$T/bin/stays"
# Waits for that word; false where none came in 30 s, far beyond a loaded
# computer's answer
runs() { perl -e 'alarm 30; open(my $f, "<", $ARGV[0]) or exit 1; exit(defined(<$f>) ? 0 : 1)' "$1"; }

# one SCRIPT NAME: its lock() and daemon(), run with the check's folder, until
# the daemon runs
one() {
	{
		echo "RUN=$T; LOCK=$T/$2.lock"
		sed -n '/^running() {/,/^}/p; /^daemon() {/,/^}/p; /^lock() {/,/^}/p' "$1"
		echo "lock start; daemon $2 stays $T/$2.up; echo ran > $T/$2.ran"
	} > "$T/$2.sh"
	mkfifo "$T/$2.up" || return 1
	sh "$T/$2.sh" 2> "$T/$2.err"
	[ -f "$T/$2.ran" ] && [ -s "$T/$2.pid" ] && kill -0 "$(cat "$T/$2.pid")" 2> /dev/null && runs "$T/$2.up"
}

for b in brick smartpros; do
	s=plastron/buildroot/board/$b/rootfs-overlay/etc/init.d/bluetooth
	one "$s" "$b" || { fail "$b: the script's lock() and daemon() did not run"; cat "$T/$b.err"; }
	grep -q '^start' "$T/$b.lock" || fail "$b: the lock says what runs"
	free "$T/$b.lock" || fail "$b: a daemon keeps the lock after the script has ended"
	sed 's/ 8>&-//' "$s" > "$T/open-$b"
	one "$T/open-$b" "open$b" || fail "$b: the wrong version did not run"
	free "$T/open$b.lock" && fail "$b: a daemon that keeps the lock was not found"
	# Every program left running goes through daemon()
	left=$(grep -nE '[^&]&$' "$s" | grep -v '8>&- &$')
	[ -z "$left" ] || fail "$b: left running with the lock: $left"
done
[ $fails = 0 ] || { echo "$fails FAILED"; exit 1; }
echo "ok: nothing the Bluetooth script leaves running keeps its lock"

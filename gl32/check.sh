#!/bin/sh
# check.sh: the forwarder's two sides against each other, with no GPU.
# Builds both for this machine (Linux), runs the script on the test's GL
# directly and through the ring, and compares every call and every answer;
# then the forwarder's own rules, and what each side does when the other dies.
#   sh gl32/check.sh [OUT]     OUT defaults to a new folder under /tmp
set -e
S=$(cd "$(dirname "$0")" && pwd)
# The shared memory, the futex waits and the pipes are Linux's
[ "$(uname -s)" = Linux ] || { echo "gl32 check: skipped, gl32 is a Linux program (this is $(uname -s))"; exit 0; }
O=${1:-$(mktemp -d /tmp/gl32-check.XXXXXX)}
CC=${CC:-gcc}
F="-O2 -Wall -Wextra -Werror -I$O -I$S"
mkdir -p "$O"
python3 "$S/gen.py" "$S/gles2.list" "$O"
$CC $F -DGL32_TEST -o "$O/gl32-server" "$S/serve.c" "$S/test/server_main.c" "$S/test/fake.c"
$CC $F -o "$O/script-direct" "$S/test/script.c" "$S/test/fake.c"
$CC $F -DFORWARD -o "$O/script-forward" "$S/test/script.c" "$S/client.c"
$CC $F -o "$O/extra" "$S/test/extra.c" "$S/client.c"

FAKE_LOG="$O/direct.log" "$O/script-direct" > "$O/direct.out"
GL32_SERVER="$O/gl32-server" FAKE_LOG="$O/forward.log" "$O/script-forward" > "$O/forward.out" 2> "$O/forward.err"
cmp "$O/direct.out" "$O/forward.out" || { echo "gl32 check: FAULT, the answers differ"; diff "$O/direct.out" "$O/forward.out" | head -20; exit 1; }
cmp "$O/direct.log" "$O/forward.log" || { echo "gl32 check: FAULT, the calls differ"; diff "$O/direct.log" "$O/forward.log" | head -20; exit 1; }
echo "gl32 check: $(wc -l < "$O/direct.log" | tr -d ' ') calls and $(wc -l < "$O/direct.out" | tr -d ' ') answers are the same through the ring"

GL32_RING_MB=1 GL32_SERVER="$O/gl32-server" FAKE_LOG="$O/extra.log" "$O/extra" 2> "$O/extra.err"
# What the server must not have made of it: the draws over too few vertices, and glPixelStorei's other names
for never in "glDrawArrays 4 70000" "glDrawArrays 4 1000" "glDrawArrays 4 1 " "glDrawElements 0 2 5123" "glPixelStorei 3331" "glPixelStorei 3314" "glPixelStorei 3317 3" "glBufferData 8 34963 6 6:[0-9a-f]* 4660"; do
	if grep -q "^$never" "$O/extra.log"; then echo "gl32 check: FAULT, the driver was called with \"$never\""; exit 1; fi
done
echo "ok none of the refused calls reached the driver"
# The two draws with an array the program does not read went out; the two with one it reads did not, and the log says why, once
[ "$(grep -c '^glDrawArrays 0 1 ' "$O/extra.log")" = 5 ] || { echo "gl32 check: FAULT, $(grep -c '^glDrawArrays 0 1 ' "$O/extra.log") draws of one vertex reached the driver, not 5"; exit 1; }
grep -q '^glDrawElements 1 2 5123 ' "$O/extra.log" || { echo "gl32 check: FAULT, the draw after an older error of the port did not reach the driver"; exit 1; }
[ "$(grep -c 'a draw was not made: array 2 is enabled and the program reads it' "$O/extra.err")" = 1 ] || { echo "gl32 check: FAULT, the log does not say once why a draw was not made"; cat "$O/extra.err"; exit 1; }
echo "ok a draw that a program's own array stops is said once in the log, with the array's number"
# A display driver that the port handed down and the server's display does not have
SDL_VIDEODRIVER=nosuch GL32_SERVER="$O/gl32-server" "$O/extra" window 2> "$O/window.err"
grep -q "no window with SDL_VIDEODRIVER=nosuch" "$O/window.err" || { echo "gl32 check: FAULT, the server did not say that it tried without the handed-down driver"; exit 1; }
# The ring as a handheld has it: a 2048 x 2048 RGBA picture in one call
GL32_SERVER="$O/gl32-server" "$O/extra" atlas 2>> "$O/extra.err"

# The port ends: the server must end by itself, and say what it did
sleep 1
grep -q "the port ended" "$O/extra.err" || { echo "gl32 check: FAULT, the server did not end with its port"; cat "$O/extra.err"; exit 1; }
# By /proc, which every Linux has; pgrep is not in every builder
for p in /proc/[0-9]*; do
	if tr '\0' ' ' < "$p/cmdline" 2> /dev/null | grep -q "^$O/gl32-server"; then
		echo "gl32 check: FAULT, a server is still there (${p#/proc/})"; exit 1
	fi
done
echo "ok the server ends when its port ends"

# The server dies: the port must end with status 70 and a line in its log
set +e
GL32_SERVER="$O/gl32-server" "$O/extra" server-dies > /dev/null 2> "$O/dies.err"
rc=$?
set -e
[ "$rc" = 70 ] && grep -q "the drawing server ended" "$O/dies.err" || { echo "gl32 check: FAULT, the port did not end as it must when its server died (status $rc)"; exit 1; }
echo "ok the port ends with a clear line when its server died"
echo "gl32 check: all right"

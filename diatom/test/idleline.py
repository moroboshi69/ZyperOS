"""The line before Auto Off in a game, end to end against the stub core: ALONE
so long before IDLE, and the press that answers it is nobody else's.

A cutscene has no press in it for minutes and somebody is watching
(zyperos.com/board/341), so the launcher asks for a warning with SETIDLE's `warn`, and puts a
line over the game when ALONE comes. Any button says "I am here": the count
starts again, ALONE ms=0 takes the line away, and the game, which knows
nothing of the line, must not jump, skip the scene or open its menu for it.
Here the script answers three lines in turn: with A, which the core must
never read and which it reads again on its next press; with MENU, which must
not pause; and with a tap of SELECT, which is given to the game late when it
is let go alone, and must not be here. The fourth line nobody answers, and
IDLE comes at its time.

On Diatom's test clock (port/desktop.c, DIATOM_TEST_CLOCK), as idlesticks.py.
Needs build/desktop (diatom and stubcore.so) and SKIPS without it.

    python3 test/idleline.py
"""
import os, socket, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, f"{ROOT}/../tools")
import scratch  # noqa: E402
BIN = f"{ROOT}/build/desktop/diatom"
STUB = f"{ROOT}/build/desktop/stubcore.so"
if not (os.path.exists(BIN) and os.path.exists(STUB)):
    print("skipped: no build/desktop/diatom and stubcore.so (make; make stub)")
    sys.exit(0)

TMP = scratch.folder("diatom-idleline-")
SOCK, LOG = f"{TMP}/d.sock", f"{TMP}/input.log"

WAIT_MS, WARN_MS = 600, 300     # IDLE 36 frames after the last press, ALONE 18 before it
LAST = 149                      # the poll nobody presses anything from
# UP to 40, whenever SETIDLE is read: every count here is from a release.
# The lines are due at 58, 113, 142 and 167.
SCRIPT = f"1:up;40:;65:a;75:;90:b;95:;118:menu;124:;146:select;{LAST}:"
A, B, SELECT = 1 << 8, 1 << 0, 1 << 2      # RETRO_DEVICE_ID_JOYPAD_*

fails = []
def check(name, ok, got=None):
    print(("  ok   " if ok else "  FAIL ") + name + ("" if ok else f"\n         got  {got}"))
    if not ok: fails.append(name)

p = subprocess.Popen([BIN, "--socket", SOCK, "--save", TMP, "--system", TMP],
                     env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software",
                              SDL_AUDIODRIVER="dummy", DIATOM_TEST_CLOCK="0", DIATOM_INPUT_SCRIPT=SCRIPT,
                              STUBCORE_INPUT_LOG=LOG),
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
end = time.time() + 30
while not os.path.exists(SOCK) and time.time() < end:
    time.sleep(0.05)
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(SOCK)
s.settimeout(0.05)
buf, got = b"", []
said = []            # (the frame the core had read, the line), ALONE's and IDLE's

def pads():
    try:
        with open(LOG) as f: return [int(l.split()[1]) for l in f if l.count(" ") >= 4]
    except OSError: return []

def frames_logged(): return len(pads())

def pump(seconds, until=None):
    global buf
    end = time.time() + seconds
    while time.time() < end and not (until and any(l.startswith(until) for l in got)):
        try:
            d = s.recv(65536)
            if not d: return
            buf += d
        except socket.timeout:
            pass
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1)
            l = l.decode().strip()
            got.append(l)
            if l == "IDLE" or l.startswith("ALONE"): said.append((frames_logged(), l))
            elif l == "PAUSED" or l.startswith("PAUSED\t"): s.sendall(b"RESUME\n")

pump(30, "READY")
s.sendall(f"RUN\tcore={STUB}\n".encode())
s.sendall(f"SETIDLE\tms={WAIT_MS}\twarn={WARN_MS}\n".encode())
# Until the core has read every poll of the script and a good deal more,
# or an IDLE and a second's frames past it
end = time.time() + 90
while frames_logged() < LAST + 120 and time.time() < end:
    pump(0.2)
s.sendall(b"STOP\n")
pump(30, "EXIT")
s.sendall(b"QUIT\n")
try: p.wait(30)
except subprocess.TimeoutExpired: p.kill()

log = pads()
up, down = f"ALONE\tms={WARN_MS}", "ALONE\tms=0"
check("the game ran", len(log) >= LAST + 60, len(log))
check("three lines, each answered, then one that is not and IDLE",
      [l for _, l in said] == [up, down] * 3 + [up, "IDLE"], said)
check("the A that answers never reaches the game, held or let go", not any(p & A for p in log), [i for i, p in enumerate(log) if p & A])
check("the next press does", any(p & B for p in log))
check("nor does SELECT, late", not any(p & SELECT for p in log), [i for i, p in enumerate(log) if p & SELECT])
check("MENU answers and opens nothing", not any(l.startswith("PAUSED") for l in got), got)
if said and said[-1][1] == "IDLE":
    idle = LAST + WAIT_MS * 60 // 1000
    check(f"and IDLE no sooner than without the line (frame {idle})", idle - 2 <= said[-1][0] <= idle + 8, said[-1])

print("FAIL" if fails else "pass")
sys.exit(1 if fails else 0)

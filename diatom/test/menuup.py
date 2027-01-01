"""How soon MENU let go is a pause, end to end against the stub core on the
wall clock: the launcher's menu can be no sooner than Diatom's PAUSED, and a
second MENU, for Quick Settings, is only the menu's once the menu is there.

  - MENU let go while the frame loop sleeps to its next turn: PAUSED with no
    frame of the game more. The core's poll said it before, at the next
    frame's start, and that whole frame was run and shown first: 16 ms at 60
    fps, and two frames' time in a game that fills its own. Counted in frames
    on the panel (the desk's frame file), not in milliseconds, so a busy
    machine changes nothing; the times are printed for a reader. The openings
    are each at another moment of a frame. Let go while Diatom works on a
    frame, that frame is the last, and how many of them that are is the
    computer's speed: half, on one that draws slowly. The frame file's `waits`
    says which were let go between two frames. Those have none, each of them,
    there are six of them at least, and none of the others has more than one.
  - SELECT tapped under MENU between two frames (RUN menuquick=1) is still
    MENU+SELECT, one pause for Quick Settings, and MENU let go after it opens
    nothing more: what the look at MENU reads besides is the next poll's. The
    tap ends once Diatom has read it (the frame file's `read`), not after some
    milliseconds: the file holds the buttons of now, with no queue as a pad's
    device has, and on a busy computer a tap of 4 ms came and went before
    Diatom had a turn. Six of them end before another frame is shown, and
    every tap made on the way to six has to be Quick Settings' too.
  - A button pressed as MENU is down reaches the game as ever.

Needs build/desktop (diatom and stubcore.so) and SKIPS without them, as
test/startpaused.py does. SDL's dummy drivers; the buttons and the frames go
through a desk frame file (DIATOM_DESKFB).

    python3 test/menuup.py [diatom stubcore.so]
"""
import mmap, os, socket, statistics, struct, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, f"{ROOT}/../tools")
import scratch  # noqa: E402
BIN = sys.argv[1] if len(sys.argv) > 2 else f"{ROOT}/build/desktop/diatom"
STUB = sys.argv[2] if len(sys.argv) > 2 else f"{ROOT}/build/desktop/stubcore.so"
if not (os.path.exists(BIN) and os.path.exists(STUB)):
    print("skipped: no build/desktop/diatom and stubcore.so (make; make stub)")
    sys.exit(0)

TMP = scratch.folder("diatom-menuup-")
FB, SOCK, ERR, PAD = f"{TMP}/d.fb", f"{TMP}/d.sock", f"{TMP}/d.err", f"{TMP}/pad.log"
ROM = f"{TMP}/A Game.stub"
with open(ROM, "wb") as f:
    f.write(b"STUB" + bytes(range(60)))
A, SELECT, MENU = 1 << 4, 1 << 12, 1 << 14     # DIATOM_BIT, diatom_port.h
PAD_A = 1 << 8                                 # RETRO_DEVICE_ID_JOYPAD_A
OPENINGS = 24
fails = []

def check(name, ok, got=""):
    print(("  ok   " if ok else "  FAIL ") + name + ("" if ok else f"\n         got  {got}"))
    if not ok: fails.append(name)

err = open(ERR, "w")
p = subprocess.Popen([BIN, "--socket", SOCK, "--save", TMP, "--system", TMP],
                     env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software",
                              SDL_AUDIODRIVER="dummy", DIATOM_DESKFB=FB, DIATOM_SURFACE="640x480",
                              STUBCORE_FRAME_US="1500", STUBCORE_INPUT_LOG=PAD),
                     stdout=err, stderr=err)
end = time.time() + 30
while not os.path.exists(SOCK) and time.time() < end:
    time.sleep(0.02)
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(SOCK)
buf = b""

def send(line):
    s.sendall((line + "\n").encode())

def lines(until, timeout=15):
    """The lines Diatom says until one starts with `until` (that one too)"""
    global buf
    out, end = [], time.time() + timeout
    while time.time() < end:
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1)
            out.append(l.decode(errors="replace").strip())
            if out[-1].startswith(until): return out
        s.settimeout(max(0.001, end - time.time()))
        try:
            d = s.recv(65536)
        except socket.timeout:
            break
        if not d: break
        buf += d
    return out

def until(cond, timeout=15):
    end = time.time() + timeout
    while time.time() < end:
        if cond(): return True
        time.sleep(0.001)
    return cond()

lines("READY")
send(f"RUN\tcore={STUB}\trom={ROM}\tmenuquick=1")
lines("RUNNING")
until(lambda: os.path.exists(FB) and os.path.getsize(FB) > 64)
fb = mmap.mmap(os.open(FB, os.O_RDWR), 64)
polled = lambda: struct.unpack_from("<I", fb, 24)[0]
seen = lambda: struct.unpack_from("<I", fb, 32)[0]
frames = lambda: struct.unpack_from("<I", fb, 28)[0]
waits = lambda: struct.unpack_from("<I", fb, 36)[0]
def hold(buttons): struct.pack_into("<I", fb, 20, buttons)
until(lambda: frames() > 30)

# ---- MENU let go, at many moments of a frame -------------------------------
between, within, ms, bad = [], [], [], []
while len(ms) < OPENINGS or (len(between) < 6 and len(ms) < 60):
    hold(MENU)
    if not until(lambda: polled() & MENU): bad.append("MENU not read")
    time.sleep(0.030 + len(ms) % OPENINGS * 0.0031)
    w0, t0 = waits(), time.monotonic()
    hold(0)
    w1, f0 = waits(), frames()
    got = lines("PAUSED")
    ms.append((time.monotonic() - t0) * 1000)
    (between if w0 & 1 and w1 == w0 else within).append(frames() - f0)
    if not got or got[-1] != "PAUSED": bad.append(got[-2:])
    send("RESUME")
    lines("RUNNING")
    f0 = frames()
    until(lambda: frames() > f0 + 5)
print(f"         MENU let go to PAUSED: median {statistics.median(ms):.1f} ms, "
      f"{min(ms):.1f} to {max(ms):.1f}; frames shown in it: between two frames {sorted(between)}, "
      f"in one {sorted(within)}")
check(f"MENU let go opens the menu, {len(ms)} times", not bad, bad[:3])
check("...and the game's next frame is not run and shown first", len(between) >= 6 and not any(between), sorted(between))
check("...at no moment of a frame more than the one the core was in", max(between + within) <= 1, sorted(between + within))

# ---- SELECT tapped under MENU between two frames ---------------------------
bad, between, taps = [], 0, 0
while between < 6 and taps < 60:
    hold(MENU)
    until(lambda: polled() & MENU)
    time.sleep(0.030 + taps % 6 * 0.0031)
    taps += 1
    f0 = frames()
    hold(MENU | SELECT)
    if not until(lambda: seen() & SELECT): bad.append("SELECT not read")
    hold(0)
    between += frames() == f0
    got = lines("PAUSED")
    if not got or "for=quick" not in got[-1]: bad.append(got[-1:])
    send("RESUME")
    got = lines("PAUSED", 0.3)
    if any(l.startswith("PAUSED") for l in got): bad.append(["a second pause", got[-1]])
print(f"         SELECT taps: {taps}, {between} of them between two frames")
check("SELECT tapped under MENU between two frames: one pause, Quick Settings'", not bad and between == 6, (bad[:3], between, taps))

# ---- and a button pressed as MENU is down is the game's ----------------------
def pads():
    with open(PAD) as f: return [int(l.split()[1]) for l in f if l.count(" ") >= 4 and l.endswith("\n")]
n = len(pads())
hold(MENU)
until(lambda: polled() & MENU)
hold(MENU | A)
until(lambda: any(v & PAD_A for v in pads()[n:]), 3)
check("a button pressed as MENU is down reaches the game", any(v & PAD_A for v in pads()[n:]), pads()[n:][-5:])
hold(0)
lines("PAUSED")

send("STOP")
lines("EXIT")
send("QUIT")
try:
    p.wait(30)
except subprocess.TimeoutExpired:
    p.kill()
err.close()
print("menuup: " + (f"{len(fails)} failed" if fails else "all passed"))
sys.exit(1 if fails else 0)

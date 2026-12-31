"""SELECT under MENU in a game (RUN menuquick=1, src/chord.h), end to end: the
launcher's Quick Settings over the paused game. Against the stub core, the pad
by script (DIATOM_INPUT_SCRIPT), the launcher's lines by this script, and what
the core read by the stub (STUBCORE_INPUT_LOG):

  - menuquick=1: SELECT pressed under a held MENU pauses the game once, said as
    PAUSED for=quick, the core never reads that SELECT, both let go open
    nothing, and the game goes on after RESUME. MENU alone still opens its
    menu, SELECT alone is still the game's, and MENU+L1 is still the
    screenshot. Down with a direction it is the same.
  - No menuquick=: SELECT under MENU is no chord, and MENU opens its menu.

Nothing here needs the recorder: what a recording does with that pause is its
own test's to say. Needs a desktop build (diatom and stubcore.so) and SKIPS
without it. SDL's dummy drivers: no window, no sound.

    python3 test/menuquick.py [BUILD]
"""
import os, socket, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, f"{ROOT}/../tools")
import scratch  # noqa: E402
BUILD = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else f"{ROOT}/build/desktop"
BIN, STUB = f"{BUILD}/diatom", f"{BUILD}/stubcore.so"
if not (os.path.exists(BIN) and os.path.exists(STUB)):
    print(f"skipped: no {BUILD}/diatom and stubcore.so (make; make stub)")
    sys.exit(0)

TMP = scratch.folder("diatom-menuquick-")
SELECT = 1 << 2                               # RETRO_DEVICE_ID_JOYPAD_SELECT, in the stub's log
RIGHT = 1 << 7                                # and ..._RIGHT

fails = []
def check(name, ok, got=None):
    print(("  ok   " if ok else "  FAIL ") + name + ("" if ok else f"\n         got  {got}"))
    if not ok: fails.append(name)

def pads(path):
    """Port 0 of each frame the core read"""
    try:
        with open(path) as f: return [int(l.split()[1]) for l in f if l.endswith("\n")]
    except OSError: return []

def game(name, script, polls, keys=""):
    """One Diatom and one game, the pad by `script`, until the core has read
    it `polls` times, each PAUSED answered RESUME: the lines Diatom said, and
    what the core read"""
    sock, log = f"{TMP}/{name}.sock", f"{TMP}/{name}.input"
    p = subprocess.Popen([BIN, "--socket", sock, "--save", TMP, "--system", TMP],
                         env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software",
                                  SDL_AUDIODRIVER="dummy", DIATOM_INPUT_SCRIPT=script, STUBCORE_INPUT_LOG=log),
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    got, buf = [], b""
    try:
        end = time.time() + 30
        while not os.path.exists(sock) and time.time() < end: time.sleep(0.02)
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.connect(sock)
        s.settimeout(0.05)

        def pump(done):
            """Reads until done(), or for 60 s: reached only where it never comes"""
            nonlocal buf
            end = time.time() + 60
            while time.time() < end and not done():
                try:
                    d = s.recv(65536)
                    if not d: return
                    buf += d
                except socket.timeout: pass
                while b"\n" in buf:
                    l, buf = buf.split(b"\n", 1)
                    got.append(l.decode().strip())
                    if got[-1].split("\t")[0] == "PAUSED": s.sendall(b"RESUME\n")

        said = lambda word: lambda: any(l.split("\t")[0] == word for l in got)
        pump(said("READY"))
        s.sendall(f"RUN\tcore={STUB}\tmenukeys=shot:l1\tshots={TMP}/{name}/Game{keys}\n".encode())
        pump(lambda: len(pads(log)) >= polls)
        s.sendall(b"STOP\n")
        pump(said("EXIT"))
        s.sendall(b"QUIT\n")
        p.wait(30)
    except (OSError, subprocess.TimeoutExpired) as e:
        check(f"{name}: Diatom answered to the end", False, (e, got))
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
    return got, pads(log)

paused = lambda got: [l for l in got if l.split("\t")[0] == "PAUSED"]
ON = "\tmenuquick=1"

got, read = game("quick", "40:menu;43:menu+select;46:menu;49:", 100, ON)
check("SELECT under MENU pauses once, for Quick Settings, and MENU let go opens nothing",
      paused(got) == ["PAUSED\tfor=quick"], paused(got))
check("the game never reads that SELECT", read and not any(b & SELECT for b in read), len(read))
check("and goes on after RESUME", len(read) >= 100, len(read))

got, read = game("quick-menu-first", "40:menu;43:menu+select;46:select;49:", 100, ON)
check("the same with MENU let go first: once, and the SELECT still held is not the game's",
      paused(got) == ["PAUSED\tfor=quick"] and not any(b & SELECT for b in read), paused(got))

# Down in one turn with another button, SELECT is not the hotkeys' to wait on:
# the chord alone hides it, in the one turn the game has before the pause
got, read = game("quick-with", "40:menu;43:menu+right+select;46:menu;49:", 100, ON)
check("SELECT and a direction in one turn under MENU: once, and the game reads the direction alone",
      paused(got) == ["PAUSED\tfor=quick"] and any(b & RIGHT for b in read) and not any(b & SELECT for b in read),
      (paused(got), len(read)))

got, read = game("others", "20:select;26:;40:menu;44:;60:menu;63:menu+l1;66:menu;69:", 110, ON)
check("MENU alone opens its menu, and only it", paused(got) == ["PAUSED"], paused(got))
check("SELECT alone is the game's", any(b & SELECT for b in read), len(read))
check("MENU+L1 is the screenshot", [l for l in got if l.startswith("HOTKEY")] == ["HOTKEY\tkey=shot"], got)

got, read = game("not-said", "40:menu;43:menu+select;46:menu;49:", 100)
check("without menuquick=1 MENU opens its menu, as ever", paused(got) == ["PAUSED"], paused(got))

print(f"menuquick: {'all passed' if not fails else f'{len(fails)} failed'}")
sys.exit(1 if fails else 0)

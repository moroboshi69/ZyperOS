"""The state a game leaves as it ends (RUN exit_state=), on a card that takes
it and on one that does not, end to end against the stub core:

  - a card with room: the state written, its picture beside it, no ERROR;
  - a card that does not take it: the state from before stays whole with its
    own picture, nothing half written beside it, and ERROR code=state_failed
    before EXIT, for the launcher to say it on the shelf;
  - a core that keeps no state: nothing to say, its picture written as ever.

The card that does not take it is one whose name for the new file is taken by
a folder, which every system refuses, root too. With DIATOM_SMALL_CARD=<an
empty mount of a few MB> it is that one, filled to its last byte.

    python3 test/endstate.py [diatom stubcore.so]
"""
import os, shutil, socket, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, f"{ROOT}/../tools")
import scratch  # noqa: E402
BIN = sys.argv[1] if len(sys.argv) > 2 else f"{ROOT}/build/desktop/diatom"
STUB = sys.argv[2] if len(sys.argv) > 2 else f"{ROOT}/build/desktop/stubcore.so"
if not (os.path.exists(BIN) and os.path.exists(STUB)):
    print("skipped: no build/desktop/diatom and stubcore.so (make; make stub)")
    sys.exit(0)

TMP = scratch.folder("diatom-endstate-")
SMALL = os.environ.get("DIATOM_SMALL_CARD")
CARD = SMALL or f"{TMP}/card"
os.makedirs(CARD, exist_ok=True)
ROM, STATE, PIC = f"{TMP}/A Game.stub", f"{CARD}/A Game.auto.state", f"{CARD}/A Game.auto.bmp"
FILL = f"{CARD}/fill"
with open(ROM, "wb") as f:
    f.write(b"STUB" + bytes(range(60)))
fails = []

def check(name, ok, got=""):
    print(("  ok   " if ok else "  FAIL ") + name + ("" if ok else f"\n         got  {got}"))
    if not ok: fails.append(name)

def fill():
    """No room on the card for one more byte"""
    if not SMALL:
        os.mkdir(STATE + ".tmp")
        return
    with open(FILL, "wb", buffering=0) as f:
        for n in (65536, 512, 1):
            try:
                while f.write(b"\xff" * n): pass
            except OSError:
                pass

def room():
    if SMALL: os.unlink(FILL)
    else: os.rmdir(STATE + ".tmp")

def data(path):
    try:
        with open(path, "rb") as f: return f.read()
    except OSError:
        return None

def play(resume=False, **env):
    """One game in a Diatom of its own, ended by STOP: the lines it said from
    RUNNING on"""
    sock = f"{TMP}/d.sock"
    if os.path.exists(sock): os.unlink(sock)
    p = subprocess.Popen([BIN, "--socket", sock, "--save", TMP, "--system", TMP],
                         env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software",
                                  SDL_AUDIODRIVER="dummy", **env),
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    end = time.time() + 30
    while not os.path.exists(sock) and time.time() < end: time.sleep(0.02)
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(30)
    s.connect(sock)
    said, f = [], s.makefile("r", errors="replace")
    def until(kind):
        for l in f:
            said.append(l.rstrip("\n"))
            if l.startswith(kind): return
    try:
        until("READY")
        s.sendall((f"RUN\tcore={STUB}\trom={ROM}\texit_state={STATE}\tpreview={PIC}"
                   + (f"\tresume={STATE}" if resume else "") + "\n").encode())
        until("RUNNING")
        time.sleep(0.5)     # some frames, so one state is not the next
        said.clear()
        s.sendall(b"STOP\n")
        until("EXIT")
    finally:
        s.close()
        p.terminate()
        p.wait(30)
    return said

def errors(said):
    return [l for l in said if l.startswith("ERROR")]

print("the state a game leaves as it ends:")
try:
    said = play()
    old, pic = data(STATE), data(PIC)
    check("a card with room: the state written, and its picture", bool(old) and bool(pic), said)
    check("...and nothing to say", not errors(said), said)

    # A picture of its own, told from any the next game would write
    with open(PIC, "wb") as f: f.write(b"the old state's picture")
    pic = data(PIC)
    fill()
    said = play(resume=True)
    check("a card that does not take it: the state from before is whole", data(STATE) == old,
          len(data(STATE) or b""))
    check("...with its own picture, not the lost state's", data(PIC) == pic, len(data(PIC) or b""))
    check("...and the launcher hears of it, once, before EXIT",
          errors(said) == [f"ERROR\tcode=state_failed\tmsg={STATE}"] and said[-1].startswith("EXIT"), said)
    room()
    check("...nothing half written left beside it", not os.path.exists(STATE + ".tmp"))

    said = play(resume=True)
    check("room again: the state written, and nothing to say",
          data(STATE) not in (None, old) and data(PIC) != pic and not errors(said), said)

    os.unlink(STATE)
    fill()
    said = play()
    check("the first time a game is played: no state, no picture of one, and it is said",
          data(STATE) is None and len(errors(said)) == 1, said)
    room()

    os.unlink(PIC)
    said = play(STUBCORE_NO_STATE="1")
    check("a core that keeps no state: its picture written, and nothing to say",
          data(STATE) is None and bool(data(PIC)) and not errors(said), said)
finally:
    shutil.rmtree(TMP, ignore_errors=True)

print("endstate: " + (f"{len(fails)} FAILED" if fails else "all held"))
sys.exit(1 if fails else 0)

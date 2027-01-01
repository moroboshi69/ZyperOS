"""A core that crashes in code that is wrong in memory and right in its file
(STUBCORE_CRASH=code): Diatom keeps the page it stopped in for the launcher
(src/crashcode.h), after it has said the crash.

  - The game's end is said as ever (EXIT reason=crash), and Diatom dies of the
    crash's own signal.
  - The page kept is whole, says the core's file and the place in it, and is
    memory's: it differs from the file at the instruction that stopped, and
    in those bytes only.
  - A crash with nothing wrong in memory (segv): the page is the file's.
  - A page from before, which nobody asked about, is gone once a new Diatom
    listens: the next crash is not held beside it.

The comparison with the card is the launcher's (tools/crashcode-check.c).
Linux only, as /proc is; SKIPS without build/desktop (diatom, stubcore.so).

    python3 test/crashcode.py [diatom stubcore.so]
"""
import os, signal, socket, struct, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, f"{ROOT}/../tools")
import scratch  # noqa: E402
BIN = sys.argv[1] if len(sys.argv) > 2 else f"{ROOT}/build/desktop/diatom"
STUB = os.path.realpath(sys.argv[2] if len(sys.argv) > 2 else f"{ROOT}/build/desktop/stubcore.so")
if not sys.platform.startswith("linux"):
    print("skipped: a crash's code is kept on Linux only")
    sys.exit(0)
if not (os.path.exists(BIN) and os.path.exists(STUB)):
    print("skipped: no build/desktop/diatom and stubcore.so (make; make stub)")
    sys.exit(0)

TMP = scratch.folder("diatom-crashcode-")
PART, HEAD = struct.Struct("<QQQIIII232s4096s"), struct.Struct("<II")
MAGIC = 0x31306363
fails = []

def check(name, ok, got=""):
    print(("  ok   " if ok else "  FAIL ") + name + ("" if ok else f"\n         got  {got}"))
    if not ok: fails.append(name)

def crash(mode):
    """Diatom with a core that crashes so: (what it said, its end, the page's file)"""
    raw, sock = f"{TMP}/{mode}.code", f"{TMP}/{mode}.sock"
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software", SDL_AUDIODRIVER="dummy",
               STUBCORE_CRASH=f"{mode}@30", ZYPEROS_DIATOM_CRASHCODE=raw)
    p = subprocess.Popen([BIN, "--socket", sock, "--save", TMP, "--system", TMP], env=env,
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    said, end = b"", time.time() + 30
    try:
        while not os.path.exists(sock) and time.time() < end:
            time.sleep(0.02)
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.connect(sock)
        s.settimeout(30)
        s.sendall(f"RUN\tcore={STUB}\n".encode())
        try:
            while d := s.recv(65536): said += d
        except OSError:
            pass
        code = p.wait(30)
    finally:
        if p.poll() is None: p.kill()
    return said.decode(errors="replace"), code, open(raw, "rb").read() if os.path.exists(raw) else b""

def page(raw):
    """The first page kept, and the file's own at that place"""
    magic, parts = HEAD.unpack_from(raw)
    at, off, _, _, _, in_page, got, path, mem = PART.unpack_from(raw, HEAD.size)
    whole = magic == MAGIC and parts in (1, 2) and struct.unpack_from("<I", raw, HEAD.size + 2 * PART.size)[0] == MAGIC
    path = path.split(b"\0")[0].decode()
    with open(path, "rb") as f:
        f.seek(off)
        return whole, path, in_page, mem[:got], f.read(4096)

for mode, sig in (("code", signal.SIGILL), ("segv", signal.SIGSEGV)):
    said, code, raw = crash(mode)
    check(f"{mode}: the end is said, and Diatom dies of {sig.name}",
          "EXIT\treason=crash" in said and code == -sig, (said[-300:], code))
    check(f"{mode}: the page is kept", len(raw) >= HEAD.size + 2 * PART.size + 4, len(raw))
    if len(raw) < HEAD.size + 2 * PART.size + 4: continue
    whole, path, at, mem, file = page(raw)
    n = min(len(mem), len(file))
    bad = [i for i in range(n) if mem[i] != file[i]]
    check(f"{mode}: it is whole, and the core's", whole and path == STUB and n > 0, (whole, path, n))
    if mode == "code":
        check("code: memory and file differ where it stopped, and only there",
              bad and all(at <= i < at + 4 for i in bad), (at, bad[:20]))
    else:
        check("segv: memory is the file's", not bad, bad[:20])

old, sock = f"{TMP}/old.code", f"{TMP}/old.sock"
open(old, "wb").write(b"a crash before")
p = subprocess.Popen([BIN, "--socket", sock, "--save", TMP, "--system", TMP],
                     env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software", SDL_AUDIODRIVER="dummy",
                              ZYPEROS_DIATOM_CRASHCODE=old), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
end = time.time() + 30
while not os.path.exists(sock) and p.poll() is None and time.time() < end:
    time.sleep(0.02)
check("a new Diatom lets an old page go", os.path.exists(sock) and not os.path.exists(old), (os.path.exists(sock), p.poll()))
p.kill()
p.wait()

if fails:
    print(f"FAIL: {len(fails)} crash code check(s)")
    sys.exit(1)
print("ok: the code of a crash is kept, as it was in memory")

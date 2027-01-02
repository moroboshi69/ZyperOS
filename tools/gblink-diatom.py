#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The Link Cable on two Diatoms: Diatom's desktop build and Gambatte, with
mk/patches/gambatte-link.patch, built for this computer, each Diatom given
its end of one connection as the launcher gives it (SETLINK over the paused
game, with the connection on the line: src/resident.c's plat_resident_link),
and tools/gblink-rom.py's test ROM in both. What crossed is read off each
game's own screen (SAVE's preview=, the frame as Diatom has it).

    python3 tools/gblink-diatom.py check [--core C] [--diatom D]
        both on this computer, over 127.0.0.1 (the host's game is the one
        that clocks first); exit 0 when:
          A  START on the host's side: both screens say PASS (16 good
             bytes on each clock, none bad) within 30 s
          B  each side's count on one clock is the other's on the other
             (the same transfers), and what one sent last is what the
             other got last, give or take the transfer in flight
          C  the menu open on the joiner for 3 s (PAUSE, as the launcher's
             in-game menu): the host's game is held (PAUSED for=link)
             within a second and stays held, says LINKBACK within a second
             of the joiner's RESUME and goes on at its own RESUME (this
             script the launcher), no byte goes bad, and the counts go on
          D  the cable pulled (the connection runs through a stand-in
             cable that can be pulled): both games held for the link lost
             (PAUSED for=linklost) within a second; Link Again on both (a
             new connection, then RESUME): both go on where they were, no
             byte bad (none read as 0xFF, none made twice) and the counts
             go on
          E  the joiner's game ends (STOP): the host's held for the link
             lost within a second; Keep Playing (SETLINK on=0, as link_stop
             says it, then RESUME): it runs alone, a save works, and it is
             never held again
          F  a connection where there is no game is closed at once (LINK
             on=0), and the next game begins with no link
        skips (exit 0, "skipped") with no core built for this computer:
        tools/gblink-core.sh builds it

    python3 tools/gblink-diatom.py join HOST [--core C] [--diatom D]
        this computer as the joiner of a handheld that hosts (Link Cable,
        Host) on the USB-C cable or its own Wi-Fi: ZyperNet's program
        (build-native/zypernet) meets it as another handheld's would, and
        Diatom gets the connection; a menu on the handheld holds the game here
        until it goes on (PAUSED for=link, LINKBACK, RESUME); the handheld's
        game gone holds it too (PAUSED for=linklost), and it goes on alone
        (Keep Playing). In a window: Enter is START, arrows the d-pad, Z
        and X are B and A. Ctrl-C ends it.

The core is GBLINK_CORE, or build-native/gblink/gambatte_libretro.{dylib,so},
or the one tools/gblink-core.sh built into this user's cache. Diatom is diatom/build/gblink/diatom (make
check-gblink builds it there).
"""
import argparse, os, select, shutil, signal, socket, struct, subprocess, sys, threading, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import importlib.util
import scratch
_spec = importlib.util.spec_from_file_location("gblink_rom", os.path.join(ROOT, "tools", "gblink-rom.py"))
gbrom = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(gbrom)

def pair():
    """The two ends of one connection, as ZyperNet's program makes it between
    two handhelds (src/zypernet/cable.c)"""
    with socket.create_server(("127.0.0.1", 0)) as l:
        a = socket.create_connection(l.getsockname())
        b, _ = l.accept()
    for s in (a, b):
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    return a, b


class Meeting:
    """ZyperNet's program on the Link Cable, as the launcher starts it and
    reads it (src/zypernet/launcher/session.c, mp_begin_cable): the host at
    its own address, or the joiner for `host`'s"""
    def __init__(self, own, host=None, name="Mac 0001", game="", port=None,
                 program=os.path.join(ROOT, "build-native", "zypernet")):
        mine, its = socket.socketpair()
        args = [program, "--join" if host else "--host", "--cable", "1", "--bind", own,
                "--label", name, "--title", game]
        if host: args += ["--peer", host]
        if port: args += ["--port", str(port)]
        self.p = subprocess.Popen(args, stdin=its, stdout=its)
        its.close()
        self.s, self.said, self.fds = mine, b"", []

    def ready(self, timeout):
        """(the connection, the other one's name, its game), or the program's
        last words"""
        end = time.time() + timeout
        while time.time() < end:
            for l in self.said.split(b"\n")[:-1]:
                l = l.decode(errors="replace")
                if l.startswith("LINKED "):
                    name, game = l[7:].split("\t", 1)
                    self.s.close()      # it has it: the program ends
                    return socket.socket(fileno=self.fds.pop()), name, game
                if l.startswith("ERROR"): return l
            if not select.select([self.s], [], [], 0.1)[0]: continue
            b, fds, _, _ = socket.recv_fds(self.s, 512, 1)
            self.fds += fds
            if not b: return f"ended ({self.p.wait()})"
            self.said += b
        return None

    def end(self):
        self.s.close()                  # the launcher gone: it ends by itself
        try: self.p.wait(5)
        except subprocess.TimeoutExpired: self.p.kill(); self.p.wait()


def default_core():
    """GBLINK_CORE, or build-native/gblink's, or the one in this user's cache
    (tools/gblink-core.sh --path)"""
    if os.environ.get("GBLINK_CORE"): return os.environ["GBLINK_CORE"]
    r = subprocess.run(["sh", os.path.join(ROOT, "tools", "gblink-core.sh"), "--path"],
                       stdout=subprocess.PIPE, text=True)
    return r.stdout.strip() or None


def read_bmp(path):
    """A 24-bit BMP as Diatom writes it (bmp_encode): w, h, luminance(x, y)"""
    with open(path, "rb") as f: b = f.read()
    if b[:2] != b"BM": return None
    off = struct.unpack_from("<I", b, 10)[0]
    w, h = struct.unpack_from("<ii", b, 18)
    bpp = struct.unpack_from("<H", b, 28)[0]
    if bpp != 24: return None
    flip, h = h > 0, abs(h)
    row = (w * 3 + 3) & ~3

    def lum(x, y):
        yy = h - 1 - y if flip else y
        o = off + yy * row + x * 3
        return b[o] * 0.11 + b[o + 1] * 0.59 + b[o + 2] * 0.30
    return w, h, lum


def screen(path):
    """The test ROM's screen as {label: value}, and its rows"""
    got = read_bmp(path)
    if not got: return None, None
    rows = gbrom.screen_rows(got[2], got[0], got[1])
    if not rows: return None, None
    v = {}
    for r in (r.strip() for r in rows):
        for label in ("INT TX", "INT OK", "EXT TX", "EXT OK", "BAD", "LAST RX", "LAST TX"):
            if r.startswith(label):
                try: v[label] = int(r[len(label):].strip(), 16)
                except ValueError: v[label] = None
    v["ROLE"] = rows[3][7:].strip() if len(rows) > 3 else ""
    v["STATUS"] = rows[16].strip() if len(rows) > 16 else ""
    return v, rows


class Diatom:
    """One Diatom on its own socket, a game in it"""
    def __init__(self, name, binary, tmp, env_extra=None, visible=False):
        self.name, self.tmp = name, os.path.join(tmp, name)
        os.makedirs(self.tmp, exist_ok=True)
        # Short: a Unix socket's path is capped near 104 bytes
        self.sock_path = f"/tmp/gblink-{os.getpid()}-{name}.sock"
        if os.path.exists(self.sock_path): os.unlink(self.sock_path)
        env = dict(os.environ)
        if not visible:
            env.update(SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software", SDL_AUDIODRIVER="dummy")
        env.update(env_extra or {})
        self.log = open(os.path.join(self.tmp, "diatom.log"), "w")
        self.p = subprocess.Popen([binary, "--socket", self.sock_path, "--save", self.tmp,
                                   "--system", self.tmp], env=env,
                                  stdout=self.log, stderr=subprocess.STDOUT)
        for _ in range(200):
            if os.path.exists(self.sock_path): break
            time.sleep(0.05)
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.connect(self.sock_path)
        self.buf = b""
        self.shots = 0
        self.exited = False         # its game stopped already

    def send(self, line):
        self.s.sendall((line + "\n").encode())

    def wait(self, prefix, timeout):
        end = time.time() + timeout
        self.s.settimeout(0.1)
        while time.time() < end:
            while b"\n" in self.buf:
                l, self.buf = self.buf.split(b"\n", 1)
                l = l.decode(errors="replace")
                if l.startswith(prefix): return l
            try:
                d = self.s.recv(65536)
            except socket.timeout:
                continue
            if not d: return None
            self.buf += d
        return None

    def run(self, core, rom):
        self.send(f"RUN\tcore={core}\trom={rom}\tpreview={self.tmp}/pause.bmp")
        return self.wait("RUNNING", 10) is not None

    def lines(self):
        """The lines Diatom said so far, without waiting"""
        self.s.settimeout(0)
        try:
            while True:
                d = self.s.recv(65536)
                if not d: break
                self.buf += d
        except (BlockingIOError, socket.timeout):
            pass
        out = []
        while b"\n" in self.buf:
            l, self.buf = self.buf.split(b"\n", 1)
            out.append(l.decode(errors="replace"))
        return out

    def given(self, conn):
        """SETLINK with this end of a connection, or None for no link, as
        src/resident.c's plat_resident_link; the launcher's own copy stays
        `conn`"""
        on = int(conn is not None)
        socket.send_fds(self.s, [f"SETLINK\ton={on}\n".encode()], [conn.fileno()] if on else [])
        return self.wait("LINK\t", 3) == f"LINK\ton={on}"

    def link(self, conn):
        """As the launcher does it: over the paused game"""
        self.send("PAUSE")
        if not self.wait("PAUSED", 5): return False
        ok = self.given(conn)
        self.send("RESUME")
        return ok

    def look(self):
        """The game's screen now, read off a quick save's preview"""
        self.shots += 1
        st, pic = f"{self.tmp}/look{self.shots}.state", f"{self.tmp}/look{self.shots}.bmp"
        self.send(f"SAVE\tpath={st}\tpreview={pic}")
        if not self.wait("SAVED", 10) or not os.path.exists(pic): return None, None
        return screen(pic)

    def end(self):
        try:
            if not self.exited:
                self.send("STOP"); self.wait("EXIT", 5)
            self.send("QUIT")
            self.p.wait(5)
        except Exception:
            pass
        if self.p.poll() is None:
            self.p.kill(); self.p.wait()
        try: os.unlink(self.sock_path)
        except OSError: pass


class Cable:
    """A cable between the two games that can be pulled: a connection at each
    end (`host`, `joiner`) and the link's two-byte units passed both ways. A
    pull passes no new transfer (a unit whose second byte is not 128, the
    answer) and lets an answer still on its way through, then closes both
    ends: each core reads the end of its link, as it does once its launcher
    cuts it for the cable out. An answer lost on its way is
    tools/gblink-loopback.c's --reply-lost."""
    def __init__(self):
        self.host, a = pair()
        self.joiner, b = pair()
        self.other, self.bufs = {a: b, b: a}, {a: b"", b: b""}
        self.pull_at, self.done = None, False
        self.pulled = threading.Event()
        self.t = threading.Thread(target=self.loop, daemon=True)
        self.t.start()

    def loop(self):
        while not self.done and not (self.pull_at and time.time() >= self.pull_at):
            for x in select.select(list(self.other), [], [], 0.02)[0]:
                d = x.recv(4096)
                if not d: self.done = True
                self.bufs[x] += d
                while len(self.bufs[x]) >= 2:
                    u, self.bufs[x] = self.bufs[x][:2], self.bufs[x][2:]
                    if not self.pull_at or u[1] == 128: self.other[x].sendall(u)
        for x in self.other:
            try: x.shutdown(socket.SHUT_RDWR)
            except OSError: pass
            x.close()
        self.pulled.set()

    def pull(self):
        """The cable out: no new transfer, the answers on their way through
        in the next 100 ms, then both ends closed"""
        self.pull_at = time.time() + 0.1
        return self.pulled.wait(2)

    def end(self):
        self.done = True
        self.t.join(1)


fails = []
def ck(ok, what, got=None):
    print(("  ok    " if ok else "  FAIL  ") + what + ("" if ok or got is None else f"  ({got})"))
    if not ok: fails.append(what)


def passed(v): return v and v.get("STATUS") == "PASS"


def check(args):
    core = args.core or default_core()
    if not core or not os.path.exists(core):
        print("check-gblink: skipped, no Gambatte built for this computer (tools/gblink-core.sh)")
        return 0
    binary = args.diatom
    if not os.path.exists(binary):
        print(f"check-gblink: skipped, no {binary} (make -C diatom BUILD=build/gblink)")
        return 0
    tmp = scratch.folder("gblink-")
    rom = os.path.join(tmp, "linktest.gb")
    with open(rom, "wb") as f: f.write(gbrom.rom())
    print(f"gblink: two Diatoms, {os.path.basename(core)}, the test ROM, over 127.0.0.1")
    # START on the host's side once the link is surely up
    srv = Diatom("host", binary, tmp, {"DIATOM_INPUT_SCRIPT": "180:start;186:"})
    cli = Diatom("joiner", binary, tmp)
    sides = (srv, cli)
    cables = []
    try:
        for d in sides: d.wait("READY", 5)
        spare = Cable()
        cables.append(spare)
        taken = cli.given(spare.joiner)
        spare.joiner.close()            # the last copy but Diatom's, if it has one
        ck(not taken and spare.pulled.wait(1), "F  a connection given with no game is closed again (LINK on=0)")
        ck(all(d.run(core, rom) for d in sides), "both games run")
        # Through a cable that can be pulled (D)
        cables.append(Cable())
        ck(srv.link(cables[-1].host), "the host's game has its end of the connection (LINK on=1)")
        ck(cli.link(cables[-1].joiner), "the joiner's game has its end")

        # A
        end, vs, vc = time.time() + 30, None, None
        while time.time() < end:
            time.sleep(1)
            vs, rs = srv.look()
            vc, rc = cli.look()
            if passed(vs) and passed(vc): break
        for d, v, rows in ((srv, vs, rs), (cli, vc, rc)):
            print(f"  {d.name}'s screen:")
            for r in rows or []: print(f"      |{r}")
        ck(passed(vs) and passed(vc), "A  both screens say PASS: bytes cross both ways on both clocks",
           (vs, vc))

        # B: the joiner's counts, read between two of the host's, lie
        # between them. The games run on between the looks, and a look
        # waits for the last one's save: read one after the other and taken
        # for the same moment, the joiner had gone 4 transfers on by its
        # look on a loaded Mac (its INT TX 31, the host's EXT TX 27). A
        # game held for the link cannot be read (its frame is half run).
        vs2, _ = srv.look()
        if all(v and None not in v.values() for v in (vs, vc, vs2)):
            ck(vs["INT TX"] - 3 <= vc["EXT TX"] <= vs2["INT TX"] + 3
               and vs["EXT TX"] - 3 <= vc["INT TX"] <= vs2["EXT TX"] + 3,
               "B  the host's INT TX is the joiner's EXT TX and back (the same transfers)",
               ((vs["INT TX"], vc["EXT TX"], vs2["INT TX"]), (vs["EXT TX"], vc["INT TX"], vs2["EXT TX"])))
            ck(vs["BAD"] == 0 and vc["BAD"] == 0 and vs2["BAD"] == 0, "B  no byte out of sequence on either side")
        else:
            ck(False, "B  the screens read", (vs, vc, vs2))

        # C: the joiner's menu holds the host's game; this script is the
        # host's launcher (src/launch_screen.c's PAUSED for=link)
        before_s, _ = srv.look()
        cli.send("PAUSE"); cli.wait("PAUSED", 5)
        t = time.time()
        held = srv.wait("PAUSED\tfor=link", 3)
        ck(held is not None and time.time() - t <= 1.0,
           "C  the joiner's menu holds the host's game too (PAUSED for=link within a second)",
           round(time.time() - t, 2))
        early = srv.wait("LINKBACK", 3)
        ck(early is None, "C  and it stays held while the joiner's menu is open (no LINKBACK)")
        cli.send("RESUME")
        t = time.time()
        back = srv.wait("LINKBACK", 3)
        ck(back is not None and time.time() - t <= 1.0,
           "C  the host's game is let go as the joiner's goes on (LINKBACK within a second)",
           round(time.time() - t, 2))
        srv.send("RESUME")
        ck(srv.wait("RUNNING", 3) is not None, "C  and it runs again at its launcher's RESUME")
        time.sleep(3)
        after_s, rs = srv.look()
        after_c, rc = cli.look()
        ck(after_s and after_c and after_s["BAD"] == 0 and after_c["BAD"] == 0,
           "C  the joiner's menu open 3 s, both held: no byte went bad on either side",
           (after_s, after_c))
        ck(after_s and before_s and (after_s["INT TX"] + after_s["EXT TX"])
           > (before_s["INT TX"] + before_s["EXT TX"]) + 20,
           "C  and the transfers go on after RESUME", (before_s, after_s))

        # D: the cable pulled. Each game held for the link lost, never a
        # 0xFF from the other one gone; Link Again on both, as the link
        # screen does it (a new connection to the held game, then RESUME)
        before_s, _ = srv.look()
        before_c, _ = cli.look()
        ck(cables[-1].pull(), "D  the cable pulled")
        t = time.time()
        lost = [d.wait("PAUSED\tfor=linklost", 3) for d in sides]
        took = round(time.time() - t, 2)
        ck(all(lost) and took <= 1.0,
           "D  both games held for the link lost (PAUSED for=linklost within a second)", (lost, took))
        cables.append(Cable())
        for d, conn in ((cli, cables[-1].joiner), (srv, cables[-1].host)):
            ok = d.given(conn)
            d.send("RESUME")
            ck(ok and d.wait("RUNNING", 3) is not None,
               f"D  Link Again on the {d.name}: a new connection, and it goes on")
        time.sleep(3)
        again = [d.wait("PAUSED", 0.1) for d in sides]
        ck(not any(again), "D  neither is held again", again)
        after_s, rs = srv.look()
        after_c, rc = cli.look()
        ck(after_s and after_c and after_s["BAD"] == 0 and after_c["BAD"] == 0,
           "D  no byte bad on either side: none read as 0xFF, none made twice", (after_s, after_c))
        ck(after_s and before_s and after_c and before_c and
           (after_s["INT TX"] + after_s["EXT TX"]) > (before_s["INT TX"] + before_s["EXT TX"]) + 20 and
           (after_c["INT TX"] + after_c["EXT TX"]) > (before_c["INT TX"] + before_c["EXT TX"]) + 20,
           "D  and the transfers go on where they were", (before_s, after_s, before_c, after_c))

        # E: the joiner's game ends; the host's is held, and Keep
        # Playing lets it go on alone (SETLINK on=0, as link_stop says it)
        cli.send("STOP")
        t = time.time()
        lost = srv.wait("PAUSED\tfor=linklost", 3)
        took = round(time.time() - t, 2)
        ck(lost is not None and took <= 1.0,
           "E  the joiner's game ended: the host's held for the link lost within a second", took)
        cli.exited = cli.wait("EXIT", 3) is not None
        ok = srv.given(None)
        srv.send("RESUME")
        ck(ok and srv.wait("RUNNING", 3) is not None, "E  Keep Playing: the link off, and it goes on")
        time.sleep(3)
        alone, _ = srv.look()
        ck(alone is not None, "E  it runs alone: a save works")
        ck(srv.wait("PAUSED", 0.1) is None, "E  and it is never held again")
        if args.keep:
            os.makedirs(args.keep, exist_ok=True)
            for d in sides:
                shutil.copy(os.path.join(d.tmp, f"look{d.shots}.bmp"),
                            os.path.join(args.keep, f"{d.name}.bmp"))
                shutil.copy(os.path.join(d.tmp, "diatom.log"),
                            os.path.join(args.keep, f"{d.name}.log"))
    finally:
        for d in sides: d.end()
        for c in cables: c.end()
        shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f"gblink: {len(fails)} failed")
        return 1
    print("gblink: two Diatoms linked: bytes cross both ways on both clocks, a menu on one pauses both, "
          "a link lost holds both until Link Again or Keep Playing")
    return 0


def join(args):
    """This computer as a joiner, with ZyperNet's own program"""
    core = args.core or default_core()
    if not core or not os.path.exists(core):
        sys.exit("no Gambatte built for this computer: tools/gblink-core.sh")
    me = args.me
    if not me:
        # The address this computer has toward the host. No datagram goes.
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.connect((args.host, 9))
            me = probe.getsockname()[0]
    print(f"gblink: this computer is {me}, and joins {args.host} as {args.name}")
    rom = args.rom
    tmp = scratch.folder("gblink-join-")
    if not rom:
        rom = os.path.join(tmp, "linktest.gb")
        with open(rom, "wb") as f: f.write(gbrom.rom())
    d = Diatom("joiner", args.diatom, tmp, visible=not args.headless)
    meeting, conn, stop = None, None, []
    signal.signal(signal.SIGINT, lambda *_: stop.append(1))
    try:
        d.wait("READY", 5)
        if not d.run(core, rom): sys.exit("Diatom did not run the game")
        meeting = Meeting(me, args.host, args.name, os.path.basename(rom))
        met = meeting.ready(30)
        if not isinstance(met, tuple):
            print(f"gblink: not linked ({met or 'the host did not answer in 30 s'})")
            return 1
        conn, peer, game = met
        print(f"gblink: linked with {peer}, which plays {game}: "
              f"{'the game has the connection' if d.link(conn) else 'THE GAME TOOK NO CONNECTION'}")
        # The launcher's part: the game held while the other one's is paused,
        # and on again when Diatom says LINKBACK
        while not stop and d.p.poll() is None:
            for l in d.lines():
                if l.startswith("PAUSED\tfor=linklost"):
                    # The launcher's question; here always Keep Playing
                    d.given(None); d.send("RESUME")
                    print(f"gblink: {peer}'s game went: this one goes on alone (Keep Playing)")
                elif l.startswith("PAUSED\tfor=link"): print(f"gblink: {peer} paused its game: this one is held")
                elif l == "LINKBACK": d.send("RESUME"); print("gblink: it goes on")
            time.sleep(0.1)
    finally:
        if meeting: meeting.end()
        if conn:
            try: conn.shutdown(socket.SHUT_RDWR)
            except OSError: pass
        d.end()
        print(f"gblink: Diatom's log in {d.tmp}/diatom.log")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for n in ("check", "join"):
        p = sub.add_parser(n)
        p.add_argument("--core")
        p.add_argument("--diatom", default=os.path.join(ROOT, "diatom", "build", "gblink", "diatom"))
        if n == "check":
            p.add_argument("--keep", help="a folder for each side's last screen and log")
        else:
            p.add_argument("host", help="the handheld that hosts: its own address on the cable (its File Transfer "
                                        "page, tools/cable-host), 10.42.1.1 on its Wi-Fi")
            p.add_argument("--name", default="Mac 0001", help="how the handheld names this computer")
            p.add_argument("--rom", help="the game (default: tools/gblink-rom.py's test ROM)")
            p.add_argument("--me", help="this computer's address toward the host (default: the route's)")
            p.add_argument("--headless", action="store_true", help="no window, no sound")
    a = ap.parse_args()
    return check(a) if a.cmd == "check" else join(a)


if __name__ == "__main__":
    sys.exit(main())

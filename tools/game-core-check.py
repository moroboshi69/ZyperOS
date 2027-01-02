#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-game-core: a core of a game's own on a shelf that runs on another one
(DESIGN.md 11.28), in desk mode's launcher on a card of its own, driven as a
person would:

  - A game on the Game Boy shelf starts on mgba, the shelf's choice; the one
    that has gambatte for its own (core.GB.<file>) starts on gambatte.
  - Its details page (X) says gambatte on its Core row; Right steps it to
    the shelf's ("mgba (Shelf's)"), the key gone, and it starts on mgba.
  - After each quit px2-open's status goes from the game to the shelf with
    no screen between: the shelf's first frame after a game is not a screen
    over the shelf, so an open sent as a game ends is never refused as busy.

The cores here are Gambatte built for this computer (tools/gblink-core.sh)
under both names: the launcher's choice is what is checked (its "launch:"
line, and Diatom's dlopen), not mGBA itself. Skips without that core or
SDL2.
"""
import importlib.machinery, importlib.util, json, os, shutil, socket, sqlite3, subprocess, sys, tempfile, time
from contextlib import closing
from pathlib import Path

import scratch

scratch.programs()             # those it starts end with it

ROOT = Path(__file__).resolve().parent.parent
_ld = importlib.machinery.SourceFileLoader("desk", str(ROOT / "tools/desk"))
desk = importlib.util.module_from_spec(importlib.util.spec_from_loader("desk", _ld))
_ld.exec_module(desk)
_sp = importlib.util.spec_from_file_location("gblink_rom", ROOT / "tools/gblink-rom.py")
gbrom = importlib.util.module_from_spec(_sp)
_sp.loader.exec_module(gbrom)
# How long a wait for an event may take before it is called missing: far
# beyond the slowest runner's answer, reached only when it never comes
CEILING = 30

fails = []


def ck(ok, what, got=None):
    print(("  ok    " if ok else "  FAIL  ") + what + ("" if ok or got is None else f"  ({got})"))
    if not ok:
        fails.append(what)


def start_diatom(card, env, tmp):
    """The resident emulator as tools/desk's start_diatom starts it, from
    diatom/build/gamecore and with its files in `tmp`, so a desk window of
    mine and its card are never touched. ZyperNet's program goes on the card
    beside it"""
    binary = Path(os.environ.get("GBLINK_DIATOM") or ROOT / "diatom/build/gamecore/diatom")
    cores = tmp / "cores"
    for link, to in ((card / "ZyperOS/diatom", binary), (card / "ZyperOS/cores", cores),
                     (card / "ZyperOS/zypernet", ROOT / "build-native/zypernet")):
        if link.is_symlink() or link.exists(): link.unlink()
        link.symlink_to(to)
    for d in ("Saves", "Bios"): (card / d).mkdir(exist_ok=True)
    w, h = desk.PANEL["pixel2"]
    fb = tmp / "pixel2.fb"
    dsock = Path(tempfile.gettempdir()) / f"game-core-{os.getpid()}-diatom.sock"
    pidfile = tmp / "diatom.pid"
    env.update(ZYPEROS_DIATOM_SOCKET=str(dsock), ZYPEROS_DIATOM_PIDFILE=str(pidfile),
               ZYPEROS_DESK_FB=str(fb), DIATOM_DESKFB=str(fb), DIATOM_SURFACE=f"{w}x{h}")
    log = open(tmp / "diatom.log", "w")
    p = subprocess.Popen([str(binary), "--socket", str(dsock), "--cores", str(cores),
                          "--save", str(card / "Saves"), "--system", str(card / "Bios")],
                         env=env, stdout=log, stderr=subprocess.STDOUT)
    pidfile.write_text(f"{p.pid}\n")
    return p


def main():
    # GBLINK_CORE, or build-native/gblink's, or the one in this user's cache
    core = os.environ.get("GBLINK_CORE") or subprocess.run(
        ["sh", str(ROOT / "tools/gblink-core.sh"), "--path"], stdout=subprocess.PIPE, text=True).stdout.strip()
    core = Path(core) if core and Path(core).exists() else None
    if not core:
        print("check-game-core: skipped, no Gambatte built for this computer (tools/gblink-core.sh)")
        return 0
    diatom = Path(os.environ.get("GBLINK_DIATOM") or ROOT / "diatom/build/gamecore/diatom")
    if not (ROOT / "build-native/zyperos").exists() or not diatom.exists():
        print(f"check-game-core: skipped, no build-native/zyperos or {diatom} (make check-game-core builds it)")
        return 0
    os.environ["GBLINK_DIATOM"] = str(diatom)
    tmp = Path(tempfile.mkdtemp(prefix="game-core-"))
    (tmp / "cores").mkdir()
    for name in ("gambatte", "mgba"):
        shutil.copyfile(core, tmp / f"cores/{name}_libretro.so")
    card = tmp / "pixel2"
    desk.make_card(card, "pixel2", False)
    gb = card / "Roms/Game Boy"
    gb.mkdir(parents=True, exist_ok=True)
    for f in ("Link One.gb", "Link Two.gb"):
        (gb / f).write_bytes(gbrom.rom())
    env = desk.card_env(card, None)
    env.update(ZYPEROS_DESK_FORCE="1", SDL_VIDEODRIVER="dummy",
               SDL_AUDIODRIVER="dummy")
    # The launcher's first start makes the card's own list
    subprocess.run([str(ROOT / "build-native/zyperos"), "--set", "tour.done=1"], env=env, check=True,
                   stdout=subprocess.DEVNULL)
    with closing(sqlite3.connect(card / "userdata/zyperos.db")) as d, d:
        d.execute("INSERT OR REPLACE INTO settings(key,value) VALUES('core.GB.Link One.gb','gambatte')")
    dp = start_diatom(card, env, tmp)
    # It answers before the launcher looks for it: the first start of a program
    # that was just built takes this computer a moment, and the launcher then
    # starts one of its own, whose log this is not
    up = time.time() + CEILING
    while "listening on" not in (tmp / "diatom.log").read_text(errors="replace") and dp.poll() is None and time.time() < up:
        time.sleep(0.02)
    sock = Path(tempfile.gettempdir()) / f"game-core-{os.getpid()}.sock"
    ctl = Path(tempfile.gettempdir()) / f"game-core-{os.getpid()}-ctl"
    ctl.mkdir(mode=0o700)
    (tmp / "flags").mkdir()
    env.update(ZYPEROS_DESK_SOCK=str(sock), ZYPEROS_FLAG_DIR=str(tmp / "flags"), ZYPEROS_CTL_DIR=str(ctl))
    env.pop("ZYPEROS_HEADLESS", None)
    logp = tmp / "launcher.log"
    log = open(logp, "w")
    lp = subprocess.Popen([str(ROOT / "build-native/zyperos"), "--device", "pixel2"], env=env,
                          stdout=log, stderr=subprocess.STDOUT)
    mark = [0]

    def text():
        log.flush()
        return logp.read_text(errors="replace")

    def since():
        return text()[mark[0]:]

    def here():
        mark[0] = len(text())

    def ask(line):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(20)
        s.connect(str(sock))
        s.sendall((line + "\n").encode())
        out = b""
        while True:
            b = s.recv(4096)
            if not b:
                break
            out += b
        return out.decode()

    def ctlcmd(line):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(20)
        s.connect(str(ctl / "ctl.sock"))
        s.sendall((line + "\n").encode())
        return s.makefile().readline().strip()

    def tap(key):
        """A press and its let-go. What it does is waited for by `shows`:
        a next key sent by the clock went to the game when the launcher was
        late with the menu, and the check then pressed A one row up"""
        ask(f"tap {key} 100")
        end = time.time() + CEILING
        while time.time() < end and desk_state().get("held"):
            time.sleep(0.02)

    def wait_for(needle, secs):
        end = time.time() + secs
        while time.time() < end:
            if needle in since():
                return True
            time.sleep(0.1)
        return False

    def status():
        return ctlcmd("status")

    def desk_state():
        """desk's `state`: the screen last drawn ("screen", a page's
        heading) and whether the keys go to the game ("game")"""
        return json.loads(ask("state") or "{}")

    def shows(screen, row=None, secs=CEILING):
        """The panel shows `screen`, the cursor on `row`, and the keys are
        its own; False once `secs` are over"""
        end = time.time() + secs
        while time.time() < end:
            st = desk_state()
            if st.get("screen") == screen and row in (None, st.get("focus")) and not st.get("game"):
                return True
            time.sleep(0.02)
        return False

    def drawn():
        st = desk_state()
        return f"{st.get('screen')!r}, on {st.get('focus')!r}, the keys the game's: {st.get('game')}"

    def until_game(secs=CEILING):
        end = time.time() + secs
        while time.time() < end:
            if desk_state().get("game") is True:
                return True
            time.sleep(0.02)
        return False

    def ran():
        """How many games the resident Diatom has started: its first frames'
        line, from which on it reads the keys"""
        return (tmp / "diatom.log").read_text(errors="replace").count("diatom: warmup ")

    def plays(n, secs=CEILING):
        """A game after the first `n` runs and has the keys: a press that
        comes sooner is no one's"""
        end = time.time() + secs
        while time.time() < end:
            if ran() > n:
                return until_game(end - time.time())
            time.sleep(0.02)
        return False

    def until_shelf(secs=10):
        """The states px2-open's status says, one after another, until the
        shelf's. One status is always waiting, so the first moment the
        launcher asks for commands answers it, the game's end included"""
        seen = []
        end = time.time() + secs
        while time.time() < end:
            st = next((f[6:] for f in status().split("\t") if f.startswith("state=")), "?")
            if not seen or seen[-1] != st:
                seen.append(st)
            if st == "shelf":
                break
        return seen

    def quit_to_shelf(what):
        ctlcmd("quit")
        seen = until_shelf()
        ck(seen[-1:] == ["shelf"] and "screen" not in seen,
           f"{what} quit: back to the shelf, no screen on the way", " > ".join(seen))

    def db_core(key):
        with closing(sqlite3.connect(card / "userdata/zyperos.db")) as d, d:
            r = d.execute("SELECT value FROM settings WHERE key=?", (key,)).fetchone()
        return r[0] if r else None

    one, two = f"{gb}/Link One.gb", f"{gb}/Link Two.gb"
    try:
        for _ in range(200):
            if sock.exists() and (ctl / "ctl.sock").exists():
                break
            time.sleep(0.05)
        ck(until_shelf()[-1:] == ["shelf"], "the launcher is on its shelf")
        here()
        n = ran()
        ck(ctlcmd(f"open\tpath={two}").startswith("ok"), "Link Two opens")
        ck(wait_for("launch: Game Boy/Link Two.gb on mgba", 8), "a game of the shelf's starts on mgba, the shelf's choice",
           since()[-300:])
        ck(plays(n), "the game has the keys", drawn())
        quit_to_shelf("Link Two's")
        here()
        n = ran()
        ctlcmd(f"open\tpath={one}")
        ck(wait_for("launch: Game Boy/Link One.gb on gambatte", 8), "Link One starts on its own gambatte",
           since()[-300:])
        ck(plays(n), "the game has the keys", drawn())
        ck(db_core("core.GB") in (None, "mgba"), "the shelf's core untouched", db_core("core.GB"))
        quit_to_shelf("Link One's own gambatte")
        ck(shows("games", "Link One"), "the shelf has the keys, on Link One", drawn())
        here()
        # Its details page: X on it on the shelf, the Core row first (no scrape)
        tap("x")
        ck(shows("Link One", "Core"), "X: its details, on the Core row", drawn())
        ask(f"shot {tmp}/details-own.png")
        tap("right")
        ck(wait_for("core: Game Boy/Link One.gb goes by its shelf", 3), "Right on its Core row: the shelf's",
           since()[-300:])
        ask(f"shot {tmp}/details-shelf.png")
        ck(db_core("core.GB.Link One.gb") is None, "the key is gone")
        tap("x")
        ck(shows("games", "Link One"), "X again: back on the shelf", drawn())
        here()
        n = ran()
        ctlcmd(f"open\tpath={one}")
        ck(wait_for("launch: Game Boy/Link One.gb on mgba", 8), "and it starts on the shelf's mgba again",
           since()[-300:])
        ck(plays(n), "the game has the keys", drawn())
        ctlcmd("quit")
        keep = os.environ.get("GAME_CORE_KEEP")
        if keep:
            os.makedirs(keep, exist_ok=True)
            for f in ("details-own.png", "details-shelf.png", "launcher.log"):
                if (tmp / f).exists():
                    shutil.copy(tmp / f, keep)
    finally:
        for p in (lp, dp):
            if p.poll() is None:
                p.terminate()
                try:
                    p.wait(5)
                except subprocess.TimeoutExpired:
                    p.kill()
        shutil.rmtree(ctl, ignore_errors=True)
        if fails:
            print(f"check-game-core: the launcher's log in {logp}")
        else:
            shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f"check-game-core: {len(fails)} failed")
        return 1
    print("check-game-core: a game's own core is its alone, and its Core row takes it back to the shelf's")
    return 0


if __name__ == "__main__":
    sys.exit(main())

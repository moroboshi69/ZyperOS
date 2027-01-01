#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-cablessh: a page that needs the cable to another handheld asks to turn
SSH over USB off, and goes on (DESIGN.md 11.36, 11.43, 11.72, 11.101). On a
handheld whose USB port is a host by default (the R36S's), Developer Mode's
SSH over USB keeps the port for a computer, with no 5 V out, so the other
handheld never gets its power: Receive, Send To, Multiplayer's USB Cable and
the Link Cable waited for a cable that could not come up, and said nothing.

The real launcher (build-native/zyperos, make native) in desk mode's dummy
window as the R36S, with desk mode's stand-in cable and the stand-in usbrole
beside it (tools/usbmode-check.py's), whose state line the launcher reads as
on the handheld:

  - Receive with no Wi-Fi and the switch on: the question Turn SSH Off, the
    cursor on Turn Off; B goes back to the Share Games page with the port
    still kept; A turns the switch off and the page is up, and the cable's own
    log says that this port gives the power once usbrole made it a host; Receive
    opened again asks nothing, and Quick Settings' SSH tile is off too;
  - Send To with no Wi-Fi: the same question, B back on the game's details,
    A the page that looks;
  - Multiplayer, USB Cable: the same question, B back on the ways, A the
    wait for the cable;
  - on a network, where Wi-Fi is the way: Receive and Send To ask nothing,
    leave the port kept, and say that a cable works once the switch is off;
  - the switch off from the start: no question, and no such line;
  - a port that is no host by default (the Pixel 2's) with the switch on: no
    question, as usbrole makes that port a host for the plug;
  - over a Game Boy game (with Diatom's desktop build and its stub core):
    Multiplayer's Link Cable asks over the paused game, B leaves the menu as
    it was, A opens the page, whose cursor goes to Join once the port gives
    the power.

Every wait is for an event (tools/deskwalk.py).

    python3 tools/cablessh-check.py          (make check-cablessh, after make native)
    python3 tools/cablessh-check.py --binary PATH    another launcher's walk
    python3 tools/cablessh-check.py --only receive   one of its walks
"""
import argparse
import importlib.machinery
import importlib.util
import os
import shutil
import socket
import sqlite3
import subprocess
import sys
import tempfile
from contextlib import closing
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GBA = 'Game Boy Advance'
GAME = 'Cable Test'
ASKS = 'Turn SSH Off'                                            # devmode.drive_heading
WHY = 'SSH uses the USB port. Turn it off to continue?'          # devmode.cable_ask
LATER = 'Or on a USB-C cable, once SSH over USB is off.'         # share.cable_ssh
CABLE = 'Or on a USB-C cable: Share Games, then Receive.'        # share.looking_cable
GIVES = 'share: the cable: this port gives the power'


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


um = module('usbmode_check', ROOT / 'tools/usbmode-check.py')
lc = module('linkcode_check', ROOT / 'tools/link-code-check.py')
dw, check = um.dw, um.check


def free_port():
    with closing(socket.socket(socket.AF_INET, socket.SOCK_DGRAM)) as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def check_ok(ok, what):
    check(ok, what)
    return ok


def card(tmp, name, device, usb, lang=None):
    """The sample card with Developer Mode on, SSH over USB as `usb` and a
    Game Boy Advance game to send"""
    base = tmp / f'base-{name}'
    um.desk.make_card(base, device, False)
    rows = [('devmode', '1'), ('devmode.usb', str(usb)), ('devmode.nocable', '0' if usb else '1')]
    with closing(sqlite3.connect(base / 'userdata/zyperos.db')) as db, db:
        db.executemany('INSERT OR REPLACE INTO settings(key, value) VALUES(?, ?)', rows)
        if lang:
            db.execute('INSERT OR REPLACE INTO settings(key, value) VALUES(?, ?)', ('language', lang))
    shutil.rmtree(base / 'Roms' / GBA, ignore_errors=True)
    (base / 'Roms' / GBA).mkdir(parents=True)
    (base / 'Roms' / GBA / f'{GAME}.gba').write_bytes(bytes(4096))
    return base


class Hand:
    """One launcher, no Wi-Fi seen; `net`: an address it is on a network with
    (ZYPEROS_DESK_SHARE)"""

    def __init__(self, binary, tmp, name, usb, device='r36s', net=None, lang=None, env=None):
        def prep(root):
            um.r36s_cable(root)
            um.put(root / 'radio', 'none\n')

        # A port of its own for Share Games: no other launcher on this
        # computer's network answers Send To
        more = dict(env or {}, ZYPEROS_SHARE_PORT=str(free_port()))
        if net:
            more['ZYPEROS_DESK_SHARE'] = net
        was = {k: os.environ.get(k) for k in more}
        os.environ.update(more)
        try:
            self.s = um.Start(binary, tmp, card(tmp, name, device, usb, lang), name, 'none',
                              'usbdrive usbdrive-hold', device=device, prep=prep)
        finally:
            for k, v in was.items():
                os.environ.pop(k) if v is None else os.environ.__setitem__(k, v)
        self.by = um.Beside(self.s.root)
        self.by.start()
        self.w = self.s.walk

    def kept(self):
        return (self.s.root / 'usbrole/device').exists()

    def host(self):
        return (self.s.root / 'usb_role/sw/role').read_text().strip() == 'host'

    def said(self, words, after=0):
        return words in self.w.text()[after:]

    def share_page(self):
        """MENU > Connections > Share Games, the cursor on Receive"""
        w = self.w
        return w.up() and dw.until(lambda: um.shelf(w)) and um.to_row(w, 'Share Games') and \
            w.step('a', 'Share Games', 'Send') and w.step('right', 'Share Games', 'Receive')

    def details(self):
        """The game's details, on Send to a Handheld"""
        w = self.w
        return w.up() and dw.until(lambda: um.shelf(w)) and w.to('right', 'GBA', 'systems', most=24) and \
            w.step('a', 'games', GAME) and w.step('x', GAME) and \
            w.to('down', 'Send to a Handheld', GAME, most=16)

    def settle(self):
        """The launcher's loop round twice: what a press did is done"""
        self.w.state()
        self.w.state()

    def tile(self):
        """Quick Settings' SSH tile reads as off, which A on it says: it
        turns SSH on (the tile of a switch that is on says Not connected)"""
        w = self.w
        w.step('select', None, then=lambda: not um.shelf(w))
        if 'SSH' not in dw.sheet_tiles(w, 'SSH') or 'Not connected' in w.drawn():
            return False
        at = len(w.text())
        w.press('a')
        return dw.until(lambda: self.said('devmode: SSH over USB on', at)) and dw.until(self.kept)

    def setting(self):
        with closing(sqlite3.connect(self.s.root.parent / f'card-{self.s.name}/userdata/zyperos.db')) as db:
            row = db.execute("SELECT value FROM settings WHERE key = 'devmode.usb'").fetchone()
        return row and row[0]

    def stop(self):
        self.by.done = True
        self.by.join()
        self.s.stop()


def asks(h, name, over):
    """The question up over `over`, the port still kept, no cable begun"""
    w = h.w
    up = dw.until(lambda: w.at(ASKS) or w.at(over) or w.proc.poll() is not None) and w.at(ASKS, 'Turn Off')
    check(up, f'{name}: asks {ASKS}, the cursor on Turn Off ({w.state().get("screen")!r}, {w.state().get("focus")!r})')
    if up:
        check(dw.until(lambda: WHY in w.drawn()), f'{name}: "{WHY}"')
        check(h.kept() and not h.said('share: the cable: '), f'{name}: nothing waits for the cable before the answer')
    return up


def goes_on(h, name, page, focus=None):
    """A on Turn Off: the page, and the cable's way on once the port is a host"""
    w = h.w
    check(w.step('a', page, focus), f'{name}: A: the page is up ({w.state().get("screen")!r}, {w.state().get("focus")!r})')
    check(dw.until(lambda: not h.kept() and h.host()), f'{name}: SSH over USB is off, the port a host again')
    check(dw.until(lambda: h.said(GIVES)), f'{name}: and the page goes on by itself: this port gives the power')


def receive(binary, tmp):
    name = 'Receive, no Wi-Fi'
    print(f'{name}:')
    h = Hand(binary, tmp, 'receive', 1)
    w = h.w
    try:
        if not check_ok(h.share_page() and h.kept(), f'{name}: the Share Games page, the port kept for a computer'):
            return
        w.press('a')
        if not asks(h, name, 'Receive'):
            return
        check(w.step('b', 'Share Games', 'Receive') and h.kept() and h.setting() == '1',
              f'{name}: B: back on the page, the switch still on')
        w.press('a')
        if not asks(h, name, 'Receive'):
            return
        goes_on(h, name, 'Receive', 'waiting')
        check(w.step('b', 'Share Games', 'Receive') and w.step('a', 'Receive', 'waiting'),
              f'{name}: opened again it asks nothing')
        check(h.setting() == '0', f'{name}: the switch stays off after')
        w.step('b', 'Share Games')
        w.step('menu', None, then=lambda: um.shelf(w))
        check(h.tile(), f"{name}: Quick Settings' SSH tile is off too, and A on it turns it on again")
    finally:
        h.stop()


def send(binary, tmp):
    name = 'Send To, no Wi-Fi'
    print(f'{name}:')
    h = Hand(binary, tmp, 'send', 1)
    w = h.w
    try:
        if not check_ok(h.details(), f"{name}: the game's details, on Send to a Handheld"):
            return
        w.press('a')
        if not asks(h, name, 'Send To'):
            return
        check(w.step('b', GAME, 'Send to a Handheld') and h.kept(), f"{name}: B: back on the game's details, still on")
        w.press('a')
        if asks(h, name, 'Send To'):
            goes_on(h, name, 'Send To')
    finally:
        h.stop()


def multiplayer(binary, tmp):
    name = 'Multiplayer, USB Cable'
    print(f'{name}:')
    h = Hand(binary, tmp, 'multiplayer', 1)
    w = h.w
    try:
        if not check_ok(multiplayer_page(w), f'{name}: Connections, Multiplayer: the ways'):
            return
        w.press('a')
        if not asks(h, name, 'Multiplayer'):
            return
        check(w.step('b', 'Multiplayer', 'USB Cable') and h.kept(), f'{name}: B: back on the ways, still on')
        w.press('a')
        if asks(h, name, 'Multiplayer'):
            w.press('a')
            check(dw.until(lambda: 'Connect the handhelds with a USB cable.' in w.drawn()),
                  f'{name}: A: the page waits for the cable')
            check(dw.until(lambda: not h.kept() and h.host()), f'{name}: SSH over USB is off, the port a host again')
            check(dw.until(lambda: h.said(GIVES)), f'{name}: and the page goes on by itself: this port gives the power')
    finally:
        h.stop()


def multiplayer_page(w):
    """MENU > Connections > Multiplayer, the cursor on USB Cable"""
    return w.up() and dw.until(lambda: um.shelf(w)) and um.to_row(w, 'Multiplayer') and \
        w.step('a', 'Multiplayer') and w.to('down', 'USB Cable', 'Multiplayer')


def wifi(binary, tmp, usb):
    name = f'on a network, SSH over USB {"on" if usb else "off"}'
    print(f'{name}:')
    h = Hand(binary, tmp, f'wifi-{usb}', usb, net='127.0.0.1')
    w = h.w
    try:
        if check_ok(h.share_page() and h.kept() == bool(usb), f'{name}: the Share Games page'):
            check(w.step('a', 'Receive', 'waiting'), f'{name}: Receive asks nothing ({w.state().get("screen")!r})')
            said = dw.until(lambda: LATER in w.drawn(), None if usb else 1)
            check(bool(said) == bool(usb), f'{name}: it says {"" if usb else "nothing of "}"{LATER}"')
            check(h.kept() == bool(usb), f'{name}: and leaves the port as it was')
            w.step('b', 'Share Games')
            w.step('menu', None, then=lambda: um.shelf(w))
        if check_ok(h.details(), f"{name}: a game's details"):
            w.afresh()
            check(w.step('a', 'Send To'), f'{name}: Send To asks nothing ({w.state().get("screen")!r})')
            want, other = (LATER, CABLE) if usb else (CABLE, LATER)
            check(dw.until(lambda: want in w.drawn_afresh()) and other not in w.drawn_afresh(),
                  f'{name}: it says "{want}"')
            check(h.kept() == bool(usb), f'{name}: and leaves the port as it was')
    finally:
        h.stop()


def no_question(binary, tmp, name, key, device, usb):
    """The switch off, or a port that is no host by default: as before"""
    print(f'{name}:')
    h = Hand(binary, tmp, key, usb, device=device)
    w = h.w
    try:
        check(h.share_page() and w.step('a', 'Receive', 'waiting'),
              f'{name}: Receive asks nothing ({w.state().get("screen")!r})')
        h.settle()
        check(ASKS not in w.drawn(), f'{name}: no question anywhere')
    finally:
        h.stop()


def link(binary, tmp):
    """The Link Cable over a Game Boy game, as tools/link-code-check.py runs it"""
    name = 'the Link Cable, no Wi-Fi'
    print(f'{name}:')
    if not lc.DIATOM.is_file() or not lc.STUB.is_file():
        print('  skipped, no desktop build of Diatom and its stub')
        return
    device = 'r36s'
    work = tmp / 'link'
    cores = work / 'cores'
    cores.mkdir(parents=True)
    shutil.copy(lc.STUB, cores / 'gambatte_libretro.so')
    w, hh = um.desk.PANEL[device]
    dsock = Path(tempfile.gettempdir()) / f'zcs-{os.getpid()}.sock'
    pidfile, dlog = work / 'diatom.pid', work / 'diatom.log'
    env = dict(ZYPEROS_DIATOM_SOCKET=str(dsock), ZYPEROS_DIATOM_PIDFILE=str(pidfile),
               ZYPEROS_DESK_FB=str(work / 'fb'), DIATOM_DESKFB=str(work / 'fb'),
               DIATOM_SURFACE=f'{w}x{hh}', SDL_AUDIODRIVER='dummy')
    for d in ('Saves', 'Bios'):
        (work / d).mkdir()
    dp = subprocess.Popen([str(lc.DIATOM), '--socket', str(dsock), '--cores', str(cores),
                           '--save', str(work / 'Saves'), '--system', str(work / 'Bios')],
                          env=dict(os.environ, **env, SDL_VIDEODRIVER='dummy'), stdout=open(dlog, 'w'),
                          stderr=subprocess.STDOUT)
    pidfile.write_text(f'{dp.pid}\n')
    made = um.desk.make_card

    def with_core(base, dev, old):
        made(base, dev, old)
        gb = base / 'Roms/Game Boy/ZyperOS Link Test.gb'
        gb.parent.mkdir(parents=True, exist_ok=True)
        gb.write_bytes(lc.gb_rom())
        for p, to in ((base / 'ZyperOS/diatom', lc.DIATOM), (base / 'ZyperOS/cores', cores)):
            if p.is_symlink() or p.is_file():
                p.unlink()
            elif p.is_dir():
                shutil.rmtree(p)
            p.symlink_to(to)

    um.desk.make_card = with_core
    h = None
    try:
        h = Hand(binary, tmp, 'link-hand', 1, device=device, env=env)
        wk = h.w
        if not check_ok(wk.up() and h.kept(), f'{name}: the launcher up, the port kept'):
            return
        real = tmp / 'ctl-link-hand'
        game = tmp / 'card-link-hand/Roms/Game Boy/ZyperOS Link Test.gb'
        dw.until(lambda: (real / 'ctl.sock').exists())
        lc.open_game(real, game, 'gambatte')
        if not check_ok(dw.until(lambda: 'diatom: warmup ' in dlog.read_text(errors='replace') and
                                 wk.state().get('game') is True), f'{name}: a Game Boy game runs on the stub core'):
            return
        wk.press('menu')
        ok = dw.until(lambda: wk.state().get('focus') == 'Continue') and wk.to('down', lc.HUB, most=16) and \
            wk.step('a', lc.HUB, 'Two Handhelds') and wk.to('down', lc.ROW, lc.HUB)
        if not check_ok(ok, f"{name}: the in-game menu's Multiplayer, on {lc.ROW} ({wk.state().get('focus')!r})"):
            return
        wk.press('a')
        if not asks(h, name, lc.ROW):
            return
        check(wk.step('b', None, then=lambda: wk.state().get('focus') == lc.HUB) and h.kept(),
              f'{name}: B: back on the in-game menu, still on ({wk.state().get("focus")!r})')
        ok = wk.step('a', lc.HUB, 'Two Handhelds') and wk.to('down', lc.ROW, lc.HUB)
        wk.press('a')
        if not (ok and asks(h, name, lc.ROW)):
            return
        check(wk.step('a', lc.ROW), f'{name}: A: the page is up ({wk.state().get("screen")!r})')
        check(dw.until(lambda: not h.kept() and h.host()), f'{name}: SSH over USB is off, the port a host again')
        check(dw.until(lambda: wk.state().get('cursor') == 1),
              f'{name}: and the cursor goes to Join, the choice of the end that gives the power')
    finally:
        um.desk.make_card = made
        if h:
            h.stop()
        if dp.poll() is None:
            dp.terminate()
            try:
                dp.wait(timeout=10)
            except subprocess.TimeoutExpired:
                dp.kill()
                dp.wait()
        if dsock.exists():
            dsock.unlink()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--binary', default=str(ROOT / 'build-native/zyperos'))
    ap.add_argument('--only', help='one of: ' + ', '.join(sorted(WALKS)))
    a = ap.parse_args()
    binary = Path(a.binary).resolve()
    if not binary.is_file():
        print('check-cablessh: no build-native/zyperos (make native)')
        return 1
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-cablessh-'))
    try:
        for key, walk in WALKS.items():
            if a.only in (None, key):
                walk(binary, tmp)
    finally:
        if not um.fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if um.fails:
        print(f'check-cablessh: {len(um.fails)} FAILED (the cards and logs kept in {tmp})')
        return 1
    print('check-cablessh: ok')
    return 0


WALKS = {
    'receive': receive,
    'send': send,
    'multiplayer': multiplayer,
    'wifi': lambda b, t: wifi(b, t, 1),
    'wifi-off': lambda b, t: wifi(b, t, 0),
    'off': lambda b, t: no_question(b, t, 'SSH over USB off from the start', 'off', 'r36s', 0),
    'pixel2': lambda b, t: no_question(b, t, 'a port that is no host by default', 'pixel2', 'pixel2', 1),
    'link': link,
}

if __name__ == '__main__':
    sys.exit(main())

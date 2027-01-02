#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The Link Cable between two launchers in desk mode, each with its own card,
resident Diatom, Gambatte and game, over loopback. No display, no LAN.

Two games with two own saves of two sizes (tools/gblink-rom.py), linked from
MENU, Multiplayer, Link Cable, Host and Join, by ZyperNet's program. Each game
writes each byte that the link gives it to its cartridge, so its save says what
crossed, and tools/gblink-save.c, in front of the core, tells what the game has
on the cartridge after each frame. The joiner comes through a wire of this test,
which can be cut in any of the connection's bytes: in the meeting, as the
connection goes to the games, and in a transfer whose answer is lost.

After each end (Quit in the menu, X while the other one's menu is open, POWER,
Diatom gone, the whole handheld gone, Keep Playing, Link Again) each save on the
card is the game's own to the last byte: no shorter, no older, and what the
other game sent, each byte once. MENU opens over a linked game and holds the
other one, which says so, and the level keys work on each of those pages.

Run after make native, make build-native/zypernet and make -C diatom.
GBLINK_CORE is Gambatte for this computer (tools/gblink-core.sh --path).
Usage: link-desk.py [PICTURES-FOLDER]"""
from concurrent.futures import ThreadPoolExecutor
import importlib.util
import os
from pathlib import Path
import random
import runpy
import select
import signal
import socket
import struct
import sys
import tempfile
import threading
import time

match = runpy.run_path(str(Path(__file__).with_name('match-desk.py')))
root, Handheld, port, request = match['root'], match['Handheld'], match['port'], match['request']
spec = importlib.util.spec_from_file_location('gblink_rom', root / 'tools/gblink-rom.py')
rom = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rom)

ASKED = 'Link Lost'
AHEAD, ROUND = 0x100, 4096      # the save: the count and the sum, then the bytes


class Wire:
    """The way from the joiner to the host. `cuts` are for its first
    connections, each after so many of the joiner's bytes went through: in its
    hello (128), before the host's hello comes back, or behind the last byte of
    the meeting (129). The connections after those go through until cut()."""
    def __init__(self, to, cuts=()):
        self.to, self.cuts = to, list(cuts)
        self.door = socket.create_server(('127.0.0.1', 0))
        self.port = self.door.getsockname()[1]
        self.lose = self.over = False
        self.lost = threading.Event()
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while not self.over:
            joiner, _ = self.door.accept()
            try:
                host = socket.create_connection(('127.0.0.1', self.to))
            except OSError:
                joiner.close()
                continue
            for s in (joiner, host):
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            self.carry(joiner, host, self.cuts.pop(0) if self.cuts else None)
            for s in (joiner, host):
                try:
                    s.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass
                s.close()

    def carry(self, joiner, host, cut):
        """Until one end goes, or the cut"""
        said, met = 0, 0
        while cut is None or said < cut:
            for s in select.select([joiner, host], [], [], .02)[0]:
                try:
                    b = s.recv(4096 if cut is None else 1)
                except ConnectionError:
                    return
                if not b:
                    return
                if s is joiner:
                    said += len(b)
                elif cut is not None and said == cut - 1 == 128:
                    met += len(b)
                # An answer is {value, 128}. The cable comes out as it goes:
                # its game took the transfer, and the other one never knows
                if self.lose and len(b) == 2 and b[1] == 128:
                    self.lose = False
                    self.lost.set()
                    return
                (host if s is joiner else joiner).sendall(b)

    def cut(self):
        """The cable out in the next transfer, its answer on its way"""
        self.lost.clear()
        self.lose = True
        assert self.lost.wait(20), 'no transfer to cut'


class End(Handheld):
    """One of the two handhelds"""
    def __init__(self, tmp, device, name, number, size):
        self.size, self.host = size, name == 'Host'
        random.seed(name)
        self.before = bytearray(random.randbytes(size))     # a save from an earlier day
        self.before[:3] = bytes(3)
        super().__init__(tmp, device, name, number)

    def games(self, cores):
        (cores / 'gambatte_libretro.so').write_bytes((root / 'build-native/gblink-save.so').read_bytes())
        self.told = self.home / 'told'
        self.rom = self.card / f'Roms/GB/{self.name}.gb'
        self.rom.parent.mkdir(exist_ok=True)
        self.rom.write_bytes(rom.rom(self.name.upper().encode(), self.size))
        self.save = self.card / f'Saves/GB/{self.name}.srm'
        self.save.parent.mkdir(parents=True)
        self.save.write_bytes(self.before)
        return dict(GBLINK_TOLD=str(self.told), ZYPEROS_DESK_LINK_HOST='127.0.0.1', DIATOM_CORE_LOG='1',
                    ZYPEROS_DESK_LINK_CABLE='host' if self.host else '1')

    def play(self):
        said = request(self.ctl / 'ctl.sock', f'open\tpath={self.rom}\tcore=gambatte\tfresh=1')
        assert said.startswith('ok'), said
        self.wait(lambda: self.state()['game'], 'the game')
        self.runs()

    def frames(self):
        return struct.unpack_from('<I', self.told.read_bytes(), 4)[0] if self.told.exists() else 0

    def took(self):
        """The bytes that the link gave its game, so far"""
        return struct.unpack_from('<H', self.told.read_bytes(), 8)[0]

    def links(self, n=40):
        """Transfers go on, and not one of them is bad"""
        at = self.took()
        self.wait(lambda: self.took() > at + n, 'transfers')

    def emulator(self):
        """What Diatom and its core said"""
        return next(self.home.glob('*-diatom.log')).read_text(errors='replace')

    def says(self, line, times=1):
        self.wait(lambda: self.log.read_text(errors='replace').count(line) >= times, line)

    def link(self):
        """From the page, as it opens: this end of the cable decides which"""
        self.at('Link Cable', 'Host' if self.host else 'Join')
        self.tap('a')
        self.says('link: hosting on the cable' if self.host else 'link: joining on the cable')

    def open_page(self):
        self.tap('menu', 'Game')
        self.seek('Multiplayer')
        self.tap('a', 'Multiplayer', 'Two Handhelds')
        self.seek('Link Cable')
        self.tap('a')

    def asked(self):
        """The other one's game went: this one is held, and the answer is the
        player's. It came by itself, so a button counts half a second later
        (USBPOWER_TAKES_MS)"""
        self.at(ASKED, 'Link Again')
        time.sleep(.6)

    def answer(self, row):
        self.asked()
        self.seek(row)
        self.tap('a')

    def menu(self):
        """MENU, on Continue: it opens on the row it was left at"""
        self.tap('menu', 'Game')
        self.seek('Continue', 'up')

    def quit(self):
        """MENU, and X, its Quit"""
        self.menu()
        self.tap('x')

    def shelf(self):
        self.wait(lambda: not self.state()['game'] and self.state()['screen'] == 'games', 'the shelf')

    def level(self):
        """A level key on a page over the game moves the level. The bar says it"""
        was = self.state()['osd']
        self.tap('voldown')
        self.wait(lambda: self.state()['osd'][0] and self.state()['osd'] != was, 'the level bar')
        return self.state()['osd'][1]

    def crossed(self, save, alone=False):
        """What the save says: how many bytes came, and that each is the one
        after the last, so none was lost, made up or taken twice. A game that
        went on with no cable reads 0xFF for each after those."""
        n, total = struct.unpack_from('<HB', save)
        came = save[AHEAD:AHEAD + n]
        assert n < ROUND, 'a run too long for the save to have all of it'
        good = next((i for i, b in enumerate(came) if b != i & 255), n)
        assert all(b == 255 for b in came[good:]) and (alone or good == n), (self.name, n, good, came[good - 4:good + 8])
        want = bytearray(self.before)
        want[:3] = struct.pack('<HB', n, sum(came) & 255)
        want[AHEAD:AHEAD + n] = came
        assert save == want, (self.name, 'bytes that its game never wrote')
        return good

    def kept(self, alone=False):
        """The save on the card once the game ended: the game's own, whole"""
        told = self.told.read_bytes()
        size, save = struct.unpack_from('<I', told)[0], self.save.read_bytes()
        assert size == self.size == len(save), (self.name, size, len(save))
        assert save == told[8:8 + size], (self.name, 'not what its game has on the cartridge')
        return self.crossed(save, alone)

    def crash(self):
        """The handheld is gone: nothing of it says goodbye or writes any more"""
        for p in (self.launcher, self.diatom):
            p.send_signal(signal.SIGSTOP)
        for p in (self.launcher, self.diatom):
            p.kill()
            p.wait()


def linked(hs, times=1):
    for h in hs:
        h.says('link: linked with', times)
        h.wait(lambda: h.state()['game'], 'the game again')


def same(hs, good):
    """Each game had what the other one sent: as many bytes, but for the last
    transfer, which one of them may not have had yet"""
    assert abs(good[0] - good[1]) <= 1 and min(good) > 60, good


def quit_menu(host, joiner, wire):
    """MENU on each: the other one is held and says why; levels; Quit in the menu"""
    for a, b in ((host, joiner), (joiner, host)):
        b.links()
        a.menu()
        b.at('Link Cable', HELD)
        at = [h.frames() for h in (a, b)]
        a.shot('link-menu')
        b.shot('link-held')
        assert a.level() == b.level() == 7 - (a is joiner), 'a level key that was not heard'
        assert [h.frames() for h in (a, b)] == at, 'a game ran under a menu'
        a.tap('a')
        for h in (a, b):
            h.runs()
            h.links()
    host.quit()
    host.shelf()
    joiner.asked()
    joiner.shot('link-asked')
    joiner.level()
    good = [host.kept(), None]
    joiner.answer('Keep Playing')
    joiner.runs(200)
    joiner.quit()
    joiner.shelf()
    good[1] = joiner.kept(alone=True)
    same((host, joiner), good)


def cable_out(host, joiner, wire):
    """The cable out in a transfer, its answer lost: each game is held where it
    was, and Link Again goes on from there. Then X on the held one."""
    for times in (2, 3):
        wire.cut()
        for h in (host, joiner):
            h.asked()
        for h in (host, joiner):
            h.answer('Link Again')
            h.link()
        linked((host, joiner), times)
        for h in (host, joiner):
            h.links()
        again = sum(h.emulator().count('a transfer made again, its reply sent again') for h in (host, joiner))
        assert again == times - 1, (again, 'the answer was not lost')
    joiner.menu()
    host.at('Link Cable', HELD)
    host.tap('x')
    host.shelf()
    good = [host.kept(), None]
    joiner.tap('a')
    joiner.answer('Quit')
    joiner.shelf()
    good[1] = joiner.kept()
    same((host, joiner), good)


def crash(host, joiner, wire):
    """The other handheld is gone in the middle of it. The save that is on its
    card is one that its game had, and it starts from there."""
    host.links(200)
    joiner.crash()
    at = joiner.took()
    host.asked()
    host.answer('Keep Playing')
    host.runs(200)
    host.quit()
    host.shelf()
    host.kept(alone=True)
    was = joiner.save.read_bytes()
    print(f'    the crashed one: its card has {joiner.crossed(was)} of the {at} bytes its game had')


def emulator_gone(host, joiner, wire):
    """Diatom ends by itself on one: its launcher ends the link, and the other game is held"""
    host.diatom.kill()
    joiner.answer('Quit')
    joiner.shelf()
    joiner.kept()
    host.shelf()
    host.crossed(host.save.read_bytes())
    host.wait(lambda: host.state()['message'], 'word of it')
    host.tap('a')
    host.wait(lambda: not host.state()['message'], 'the shelf')
    host.play()
    host.runs()


def power(host, joiner, wire):
    """POWER in a linked game: off, as from any game"""
    host.tap('power')
    assert host.launcher.wait(timeout=host.seconds) is not None
    host.diatom.terminate()
    host.diatom.wait()
    joiner.answer('Quit')
    joiner.shelf()
    same((host, joiner), [host.kept(), joiner.kept()])


# Each connection of the meeting cut once, on its way in, and the two after it:
# as it goes to the games, with the host's last byte of it there and not
MEETING = (0, 1, 64, 127, 128)
CASES = [(('pixel2', 'r36s'), (), quit_menu), (('r36s', 'pixel2'), (), cable_out), (('pixel2', 'brick'), (), crash),
         (('r36s', 'r36s'), MEETING, power), (('brick', 'pixel2'), (), emulator_gone)]
HELD = None


def one_link(tmp, devices, cuts, end):
    number = port()
    wire = Wire(number, cuts)
    hs = []
    try:
        for name, device, size, at in zip(('Host', 'Joiner'), devices, (0x2000, 0x8000), (number, wire.port)):
            hs.append(End(tmp, device, name, at, size))
        for h in hs:
            h.play()
            h.open_page()
            h.link()
        linked(hs)
        for h in hs:
            assert h.took() == 0 and h.save.read_bytes() == h.before, 'the meeting changed a save'
        hs[0].tap('start')
        for h in hs:
            h.links()
        end(*hs, wire)
    except BaseException:
        for h in hs:
            lines = [l for l in h.log.read_text(errors='replace').splitlines() if l.startswith(('link', 'zypernet'))]
            print(f'--- {h.name} ({h.device}), shown {h.shown.read_text().splitlines()[-12:] if h.shown.exists() else []}',
                  *lines[-25:], *[l for l in h.emulator().splitlines()
                                  if 'Link' in l or 'save' in l][-25:], sep='\n', file=sys.stderr)
        raise
    finally:
        for h in hs:
            h.close()


def main():
    global HELD
    strings = (root / 'res/strings/link.txt').read_text()
    HELD = strings.split('[link.held_line]')[1].split('\nen = ')[1].split('\n')[0]
    failed = 0
    with ThreadPoolExecutor(2) as pool, tempfile.TemporaryDirectory(prefix='zl-') as scratch:
        jobs = []
        for i, case in enumerate(CASES):
            tmp = Path(scratch) / str(i)
            tmp.mkdir()
            jobs.append((case, pool.submit(one_link, tmp, *case)))
        for (devices, cuts, end), job in jobs:
            error = job.exception()
            print(f'link desk: {" and ".join(devices)}, {end.__doc__.replace(":", ".").split(".")[0]}: '
                  f'{"FAILED, " + repr(error) if error else "passed"}', flush=True)
            failed += bool(error)
    sys.exit(failed > 0)


if __name__ == '__main__':
    assert os.environ.get('GBLINK_CORE'), __doc__
    main()

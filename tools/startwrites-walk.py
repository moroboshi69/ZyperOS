#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-startwrites' walk: a card that answers a removal late does not hold the
home (src/startwrites.h), on the real launcher (build-native/zyperos, make
native) in desk mode's dummy window as the Pixel 2.

A start takes three files off the card: the note of the accessory powered at the
last power-off (usb-kept), the record of a game it cannot go back into (.playing),
and, once the home is up, the start's own marker (.plastron/starting.txt). On a
slow card one such removal took seconds, and the home waited with it. Here they
do not end at all until the check says so (tools/slowcard.c, SLOWCARD_HOLD):

1. a start to the home, the three removals held: the home comes up, and a press
   moves its cursor, with all three files still on the card; let go, all three
   go, the launcher still up;
2. a start straight back into a game: the note goes while the game runs, and does
   not wait for its end. The start's marker stays: no home was drawn.

Every wait is for an event (tools/deskwalk.py), with a ceiling reached only when
it never comes. --binary runs another launcher, to show this check fails there."""
import argparse
import importlib.machinery
import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
fails = []


def check(ok, what):
    print(f'  {"ok  " if ok else "FAIL"} {what}')
    if not ok:
        fails.append(what)
    return ok


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


dw = module('deskwalk', ROOT / 'tools/deskwalk.py')
desk = module('desk', ROOT / 'tools/desk')
mp4 = module('mp4start', ROOT / 'tools/mp4resume-start.py')     # its Diatom, and the game a power-off left


def shim(tmp):
    """tools/slowcard.c, built for this machine"""
    out = tmp / 'slowcard.so'
    subprocess.run([os.environ.get('CC', 'cc'), '-std=gnu11', '-O1', '-shared', '-fPIC', '-o', str(out),
                    str(ROOT / 'tools/slowcard.c'), '-ldl'], check=True)
    return out


class Start:
    def __init__(self, binary, card, tmp, name, extra):
        self.sock = Path(tempfile.gettempdir()) / f'zysw-{os.getpid()}-{name}.sock'
        env = desk.card_env(card, None)
        flags = tmp / f'{name}-flags'
        flags.mkdir()
        env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
                   ZYPEROS_DESK_SOCK=str(self.sock), ZYPEROS_FLAG_DIR=str(flags),
                   ZYPEROS_CTL_DIR=str(tmp / f'{name}-ctl'),
                   **extra)
        env.pop('ZYPEROS_HEADLESS', None)
        self.logp = tmp / f'{name}.log'
        self.out = open(self.logp, 'w')
        self.proc = subprocess.Popen([str(binary), '--device', 'pixel2'], env=env, cwd=ROOT,
                                     stdout=self.out, stderr=subprocess.STDOUT)
        self.w = dw.Walk(self.sock, self.proc, self.logp)

    def runs(self):
        return self.proc.poll() is None

    def end(self):
        try:
            dw.ask(self.sock, 'quit')
            self.proc.wait(timeout=dw.CEILING)
        except (OSError, subprocess.TimeoutExpired, ValueError):
            pass
        if self.runs():
            self.proc.kill()
            self.proc.wait()
        self.out.close()
        self.sock.unlink(missing_ok=True)


def files(card):
    """The accessory's note and the start's marker, as the last power-off and this start's boot leave them"""
    note, marker = card / 'userdata/usb-kept', card / '.plastron/starting.txt'
    note.write_text('accessory plug 1\n')
    marker.parent.mkdir(exist_ok=True)
    marker.write_text('start\n')
    return note, marker


def home(binary, card, tmp, slow):
    print('a start to the home, the card answering no removal')
    note, marker = files(card)
    record = card / 'ZyperOS/.playing'
    record.write_text('GBC\nNot There.gbc\noff\n')
    three = (note, record, marker)
    hold = tmp / 'hold'
    hold.write_text('')
    s = Start(binary, card, tmp, 'home',
              {'SLOWCARD_HOLD': str(hold), 'SLOWCARD_HELD': ':'.join(p.name for p in three),
               'ZYPEROS_DIATOM_SOCKET': str(tmp / 'no-diatom.sock'), 'ZYPEROS_DIATOM_PIDFILE': str(tmp / 'home-diatom.pid'),
               'DYLD_INSERT_LIBRARIES' if sys.platform == 'darwin' else 'LD_PRELOAD': str(slow)})
    try:
        if not check(s.w.up('systems'), 'the home is up'):
            return
        was = s.w.state().get('cursor')
        s.w.press('right')
        check(dw.until(lambda: s.w.state().get('cursor') not in (None, was)), 'a press moves its cursor')
        there = [p.name for p in three if p.exists()]
        check(len(there) == 3, f'meanwhile none of the three was off the card ({", ".join(there)} there)')
        hold.unlink()
        check(dw.until(lambda: not any(p.exists() for p in three)) and s.runs(),
              'the card answers: all three go, the launcher still up')
    finally:
        hold.unlink(missing_ok=True)
        s.end()


def game(binary, card, tmp):
    print('a start straight back into a game')
    note, marker = files(card)
    mp4.game_left_running(card)
    dsock = Path(tempfile.gettempdir()) / f'zysw-{os.getpid()}-d.sock'
    dsock.unlink(missing_ok=True)
    diatom = mp4.Diatom(dsock)
    s = Start(binary, card, tmp, 'game', {'ZYPEROS_DIATOM_SOCKET': str(dsock), 'ZYPEROS_DIATOM_PIDFILE': str(tmp / 'game-diatom.pid')})
    try:
        if not check(dw.until(lambda: any(line.startswith('RUN') for line in diatom.lines) or not s.runs()) and s.runs(),
                     'the game runs'):
            return
        check(dw.until(lambda: not note.exists()), "the accessory's note goes while it runs")
        check(s.runs() and not any(line.startswith('STOP') for line in diatom.lines), 'the game still runs')
        check(marker.exists(), "the start's marker stays: no home was drawn")
    finally:
        s.end()
        diatom.close()
        dsock.unlink(missing_ok=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--binary', default=str(ROOT / 'build-native/zyperos'))
    args = ap.parse_args()
    if subprocess.run(['pkg-config', '--exists', 'sdl2', 'SDL2_image', 'SDL2_ttf']).returncode != 0:
        print('skipped: no SDL2 here to build the launcher with')
        return 0
    binary = Path(args.binary).resolve()
    if not binary.is_file():
        print(f'FAIL no {binary}: make native first')
        return 1
    tmp = Path(tempfile.mkdtemp(prefix='startwrites-'))
    card = tmp / 'card'
    for d in ('ZyperOS', 'userdata', 'shared', 'web', 'Roms/NES', 'Roms/Game Boy'):
        (card / d).mkdir(parents=True)
    shutil.copy(ROOT / 'config/systems.cfg', card / 'ZyperOS/systems.cfg')
    (card / 'Roms/NES/One.nes').write_bytes(b'')
    (card / 'Roms/Game Boy/Two.gb').write_bytes(b'')
    mp4.game_on(card)       # from the first start on: the next one reads the saved library
    subprocess.run([str(binary), '--set', 'tour.done=1'], env=desk.card_env(card, None), check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        home(binary, card, tmp, shim(tmp))
        game(binary, card, tmp)
    finally:
        if not fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f"\n{len(fails)} FAILED (the launcher's logs: {tmp})")
        return 1
    print("ok: the home does not wait for the card's removals, and a game does not hold them")
    return 0


if __name__ == '__main__':
    sys.exit(main())

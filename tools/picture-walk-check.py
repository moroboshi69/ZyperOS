#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A game played from a screenshot, end to end (`make check-picture-walk`,
DESIGN.md 11.68, src/clip_screen.h, diatom/src/clipfile.h).

The real launcher in desk mode's dummy window, with Diatom's desktop build and
its stub core as the NES's. MENU+L1 in a game saves a picture with the game's
state in it. In Album its Details have Play Game, which asks from where: Play
from This Picture is a practice run that starts at that very frame, MENU there
has Save, which writes the slot that is chosen on the game's own Save screen,
and Back to Picture; and nothing else of the game's is changed by it. Play from
Where You Left Off is the game as it was left. A picture that another version of
the emulator made, and one whose data is damaged, say so.

    tools/picture-walk-check.py [--keep DIR]
"""
import hashlib
import importlib.machinery
import importlib.util
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import scratch  # noqa: E402

scratch.programs()
loader = importlib.machinery.SourceFileLoader('clip_walk', str(ROOT / 'tools/clip-walk-check.py'))
cw = importlib.util.module_from_spec(importlib.util.spec_from_loader('clip_walk', loader))
loader.exec_module(cw)
check, chunks, meta, resaid = cw.check, cw.chunks, cw.meta, cw.resaid


def main():
    if not all(p.exists() for p in (cw.BINARY, cw.DIATOM, cw.STUB)):
        print('check-picture-walk: skipped, not built')
        return 0
    desk, dw = cw.module('desk', ROOT / 'tools/desk'), cw.module('deskwalk', ROOT / 'tools/deskwalk.py')
    dw.CEILING = 15
    until = dw.until
    tmp = Path(scratch.folder('picture-walk-'))
    place = Path(tempfile.mkdtemp(prefix='zyp-', dir='/tmp'))
    card, cores = tmp / 'card', tmp / 'cores'
    desk.make_card(card, 'pixel2', False)
    for f in (card / 'Roms/NES').glob('*.nes'):
        if f.stat().st_size == 0:
            f.write_bytes(b'NES\x1a' + bytes(range(256)) * 64)
    cores.mkdir()
    shutil.copy(cw.STUB, cores / 'fceumm_libretro.so')
    for d in ('Saves', 'Bios'):
        (card / d).mkdir(exist_ok=True)
    (card / 'ZyperOS/diatom').symlink_to(cw.DIATOM)
    (card / 'ZyperOS/cores').symlink_to(cores)
    w, h = desk.PANEL['pixel2']
    env = desk.card_env(card, None)
    ran, dlog = tmp / 'ran', tmp / 'diatom.log'
    env.update(ZYPEROS_DIATOM_SOCKET=str(place / 'diatom'), ZYPEROS_DIATOM_PIDFILE=str(tmp / 'diatom.pid'),
               ZYPEROS_DESK_FB=str(tmp / 'fb'), DIATOM_DESKFB=str(tmp / 'fb'), DIATOM_SURFACE=f'{w}x{h}',
               SDL_AUDIODRIVER='dummy', SDL_VIDEODRIVER='dummy', STUBCORE_SAVE='64', STUBCORE_SAVE_WRITE='400:77',
               STUBCORE_INPUT_LOG=str(ran), ZYPEROS_DESK_FORCE='1', ZYPEROS_DESK_SOCK=str(place / 'desk'),
               ZYPEROS_FLAG_DIR=str(tmp / 'flags'), ZYPEROS_CTL_DIR=str(tmp / 'ctl'))
    env.pop('ZYPEROS_HEADLESS', None)
    (tmp / 'flags').mkdir()
    diatom = subprocess.Popen([str(cw.DIATOM), '--socket', str(place / 'diatom'), '--cores', str(cores), '--save',
                               str(card / 'Saves'), '--system', str(card / 'Bios')],
                              env=env, stdout=open(dlog, 'w'), stderr=subprocess.STDOUT)
    (tmp / 'diatom.pid').write_text(f'{diatom.pid}\n')
    subprocess.run([str(cw.BINARY), '--set', 'tour.done=1'], env=env, check=True, stdout=subprocess.DEVNULL)
    log = tmp / 'launcher.log'
    proc = subprocess.Popen([str(cw.BINARY), '--device', 'pixel2'], env=env, stdout=open(log, 'w'), stderr=subprocess.STDOUT)
    v = dw.Walk(place / 'desk', proc, log)
    had = set((card / 'Screenshots').rglob('*.png')) if (card / 'Screenshots').exists() else set()
    found = lambda: sorted(p for p in (card / 'Screenshots').rglob('*.png') if p not in had)
    numbers = lambda: [int(l.split()[0]) for l in ran.read_text().splitlines() if l] if ran.exists() else []
    frames = lambda: ran.read_text().count('\n') if ran.exists() else 0
    runs = lambda n=60: (lambda at: until(lambda: frames() > at + n))(frames())

    def saves():
        """The game's own saves and states"""
        out = {}
        for p in sorted(card.rglob('*')):
            if p.is_file() and not p.is_symlink() and (p.suffix in ('.srm', '.state', '.rew') or p.name.endswith('.auto.png')):
                out[p.name] = hashlib.md5(p.read_bytes()).hexdigest()
        return out

    def changed():
        now = saves()
        return sorted(k for k in now.keys() | was.keys() if now.get(k) != was.get(k))

    def which(row):
        """Details of the picture, Play Game, and the row of its two"""
        return (v.step('x', 'Album Sheet', 'Play Game') and v.step('a', 'Play Game', 'Play from This Picture') and
                (row == 'Play from This Picture' or v.step('down', 'Play Game', row)))

    try:
        check(v.up('systems'), 'the home is up')
        v.press('a')
        check(until(lambda: v.state().get('screen') == 'games' and v.state().get('focus')), 'A opens the shelf')
        v.press('a')
        check(until(lambda: frames() > 200), 'A starts a game')
        dw.ask(v.sock, 'press menu')
        time.sleep(0.15)
        v.press('l1')
        time.sleep(0.15)
        dw.ask(v.sock, 'release menu')
        if not check(until(lambda: len(found()) == 1), 'MENU and L1 save a picture'):
            return 1
        pic = found()[0]
        taken = max(numbers())
        said = meta(pic)
        check(dict(chunks(pic.read_bytes())).get(b'zySt') and said.get('file') == 'fceumm' and said.get('rom', '').startswith('NES/'),
              f'with the game\'s state, its emulator and its game ({said.get("file")}, {said.get("rom")})')
        check(until(lambda: frames() > 520), 'the game is played on, and saves')
        v.press('menu')
        check(until(lambda: v.state().get('focus') == 'Continue'), 'MENU')
        v.press('x')
        check(until(lambda: v.state().get('screen') == 'games'), 'X quits it')
        left = numbers()[-1]
        was = saves()
        check(any(k.endswith('.srm') for k in was) and any(k.endswith('.auto.state') for k in was), f'it left a save and a place ({sorted(was)})')

        v.press('b')
        v.up('systems')
        for _ in range(30):
            name = v.state().get('focus')
            if name == 'SHOT':
                break
            v.press('right')
            until(lambda: v.state().get('focus') != name)
        rel = str(pic.relative_to(card))
        if not check(v.step('a', 'Album Library', then=lambda: v.state().get('focus')) and v.to('right', rel, 'Album Library') and
                     v.step('a', 'Album Viewer', rel), 'Album has it, and A opens it'):
            return 1
        check(which('Play from This Picture'), 'X, Play Game: from where')
        dw.ask(v.sock, f'shot {tmp / "which.png"}')
        n = frames()
        v.press('a')
        check(until(lambda: frames() > n + 40), 'Play from This Picture starts the game')
        first = next((b for a, b in zip(numbers()[n:], numbers()[n + 1:]) if b > a + 20), 0)
        check(0 < first <= taken + 2 and first < 400, f'at the picture\'s moment ({first}, taken by {taken}, left at {left})')
        v.press('menu')
        check(until(lambda: v.state().get('screen') == 'Played' and v.state().get('focus') == 'Continue'), 'MENU is the practice run\'s')
        check(v.step('down', 'Played', 'Save') and v.step('down', 'Played', 'Back to Picture') and v.step('down', 'Played', 'Continue'),
              'with Save and Back to Picture')
        v.press('a')
        check(runs() and not changed(), f'Continue goes on, and nothing of the game\'s is changed ({changed()})')
        v.press('menu')
        check(until(lambda: v.state().get('screen') == 'Played') and v.step('down', 'Played', 'Save'), 'MENU, Save')
        v.press('a')
        time.sleep(0.5)
        dw.ask(v.sock, f'shot {tmp / "slots.png"}')
        v.press('a')
        check(until(lambda: [k for k in changed() if k.endswith('.state')]) and runs(30), 'A on a slot saves there, and the game goes on')
        check(all('.1.' in k for k in changed()), f'and that slot is all that is new ({changed()})')
        was = saves()
        v.press('menu')
        check(until(lambda: v.state().get('screen') == 'Played') and v.to('down', 'Back to Picture', 'Played'), 'MENU, Back to Picture')
        v.press('a')
        check(until(lambda: v.state().get('screen') == 'Album Viewer' and v.state().get('focus') == rel), 'is the picture')
        check(not changed(), f'with the game\'s save and place as they were ({changed()})')

        good = pic.read_bytes()

        def refused(name, what):
            check(which('Play from This Picture'), f'{name}: Play from This Picture')
            v.press('a')
            check(until(lambda: what in ' '.join(v.drawn())), f'{name}: Album says why')
            v.press('b')
            check(until(lambda: v.state().get('screen') == 'Album Viewer' and v.state().get('focus') == rel), f'{name}: and the picture is there')
        pic.write_bytes(resaid(pic, version='0'))
        refused('another version', 'needs a different version of the emulator')
        at = good.index(b'zySt') + 40
        pic.write_bytes(good[:at] + bytes([good[at] ^ 255]) + good[at + 1:])
        refused('damaged', 'is damaged, so the game cannot start')
        pic.write_bytes(good)
        check(not changed(), f'nothing of the game\'s is changed by either ({changed()})')

        check(which('Play from Where You Left Off'), 'Play Game, Play from Where You Left Off')
        n = frames()
        v.press('a')
        check(until(lambda: frames() > n + 40) and numbers()[n + 10] >= left, f'is the game as it was left ({numbers()[n:n + 3]}, {left})')
        check(diatom.poll() is None and proc.poll() is None, 'and both programs are the ones there were')
        dw.ask(v.sock, 'quit')
        proc.wait(30)
    finally:
        if '--keep' in sys.argv:
            shutil.copytree(tmp, sys.argv[sys.argv.index('--keep') + 1], dirs_exist_ok=True, symlinks=True,
                            ignore=shutil.ignore_patterns('*.sock'))
        for p in (diatom, proc):
            if p.poll() is None:
                p.kill()
            p.wait()
        shutil.rmtree(place, ignore_errors=True)
    print(f'check-picture-walk: {"ok" if not cw.fails else f"{len(cw.fails)} failed"}')
    return 1 if cw.fails else 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Clips after an update that brought another emulator (`make check-clipkeep`,
DESIGN.md 11.68, src/clipkeep.h, diatom/src/keepcores.h).

The real launcher in desk mode's dummy window, with Diatom's desktop build. Two
builds of its stub core, that say different versions of themselves, are the
NES's before and after. A clip is saved on the first; the card is then laid out
as System Update leaves it; and Album says once that the clip still plays, makes
a video of it at Save Videos, plays it on the emulator that was kept, and lets
that go after Delete Forever.

    tools/clipkeep-check.py [--keep DIR]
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
check, meta = cw.check, cw.meta
OLD, NEW = (ROOT / f'diatom/build/desktop/stub-{k}.so' for k in ('old', 'new'))
ENC = ROOT / 'diatom/build/desktop/fakerec'


def zyperos(root, core):
    """Its one core and the index that names it, as an update writes them"""
    (root / 'cores').mkdir(parents=True, exist_ok=True)
    so = root / 'cores/fceumm_libretro.so'
    shutil.copy(core, so)
    b = so.read_bytes()
    total = hashlib.sha256(b).hexdigest()
    (root / '.files').write_text(f'{total} {len(b)} cores/fceumm_libretro.so\n')
    return total[:16]


def main():
    if not all(p.exists() for p in (cw.BINARY, cw.DIATOM, OLD, NEW, ENC)):
        print('check-clipkeep: skipped, not built')
        return 0
    desk, dw = cw.module('desk', ROOT / 'tools/desk'), cw.module('deskwalk', ROOT / 'tools/deskwalk.py')
    dw.CEILING = 15
    until = dw.until
    tmp = Path(scratch.folder('clipkeep-'))
    place = Path(tempfile.mkdtemp(prefix='zyq-', dir='/tmp'))
    card = tmp / 'card'
    desk.make_card(card, 'pixel2', False)
    for f in (card / 'Roms/NES').glob('*.nes'):
        if f.stat().st_size == 0:
            f.write_bytes(b'NES\x1a' + bytes(range(256)) * 64)
    for d in ('Saves', 'Bios'):
        (card / d).mkdir(exist_ok=True)
    (card / 'ZyperOS/diatom').symlink_to(cw.DIATOM)
    shutil.copy(ENC, card / 'ZyperOS/zyrec')
    old = zyperos(card / 'ZyperOS', OLD)
    # The sum that a clip is made with has to be a measured core's
    # (diatom/src/clipcores.h): with no index, as a computer's, each one is
    (card / 'ZyperOS/.files').rename(tmp / 'old.files')
    w, h = desk.PANEL['pixel2']
    env = desk.card_env(card, None)
    ran, dlog = tmp / 'ran', tmp / 'diatom.log'
    env.update(ZYPEROS_DIATOM_SOCKET=str(place / 'diatom'), ZYPEROS_DIATOM_PIDFILE=str(tmp / 'diatom.pid'),
               ZYPEROS_DESK_FB=str(tmp / 'fb'), DIATOM_DESKFB=str(tmp / 'fb'), DIATOM_SURFACE=f'{w}x{h}',
               SDL_AUDIODRIVER='dummy', SDL_VIDEODRIVER='dummy', STUBCORE_SAVE='64', STUBCORE_INPUT_LOG=str(ran),
               ZYPEROS_DESK_FORCE='1', ZYPEROS_DESK_SOCK=str(place / 'desk'),
               ZYPEROS_FLAG_DIR=str(tmp / 'flags'), ZYPEROS_CTL_DIR=str(tmp / 'ctl'))
    env.pop('ZYPEROS_HEADLESS', None)
    (tmp / 'flags').mkdir()
    procs = []

    def start(name):
        """Diatom and the launcher, as at a start of the handheld"""
        d = subprocess.Popen([str(cw.DIATOM), '--socket', str(place / 'diatom'), '--cores', str(card / 'ZyperOS/cores'), '--save',
                              str(card / 'Saves'), '--system', str(card / 'Bios')],
                             env=env, stdout=open(dlog, 'a'), stderr=subprocess.STDOUT)
        (tmp / 'diatom.pid').write_text(f'{d.pid}\n')
        log = tmp / f'{name}.log'
        p = subprocess.Popen([str(cw.BINARY), '--device', 'pixel2'], env=env, stdout=open(log, 'w'), stderr=subprocess.STDOUT)
        procs.extend((d, p))
        return dw.Walk(place / 'desk', p, log), d

    def stop(v, d):
        dw.ask(v.sock, 'quit')
        v.proc.wait(30)
        d.terminate()
        d.wait(30)

    subprocess.run([str(cw.BINARY), '--set', 'tour.done=1'], env=env, check=True, stdout=subprocess.DEVNULL)
    text = lambda: dlog.read_text(errors='replace')
    frames = lambda: ran.read_text().count('\n') if ran.exists() else 0
    found = lambda kind: sorted((card / 'Screenshots').rglob(f'*.{kind}')) if (card / 'Screenshots').exists() else []
    had = {k: set(found(k)) for k in ('clip', 'mp4')}
    fresh = lambda kind: [p for p in found(kind) if p not in had[kind]]
    kept = card / 'userdata/clipcores'
    here = lambda: (v.state().get('screen'), v.state().get('focus'))

    def to_album(rel):
        on = v.up('systems')
        for _ in range(30):
            name = v.state().get('focus')
            if not on or name == 'SHOT':
                break
            v.press('right')
            on = until(lambda: v.state().get('focus') != name)
        v.press('a')
        return on

    try:
        v, d = start('before')
        check(v.up('systems'), 'the home is up')
        v.press('a')
        until(lambda: v.state().get('screen') == 'games' and v.state().get('focus'))
        v.press('a')
        check(until(lambda: frames() > 200), 'a game, on the emulator of before')
        dw.ask(v.sock, 'press select')
        dw.ask(v.sock, 'press l2')
        time.sleep(0.6)
        v.press('x')
        dw.ask(v.sock, 'release l2')
        dw.ask(v.sock, 'release select')
        if not check(until(lambda: fresh('clip')), 'X as it is rewound saves a clip'):
            return 1
        clip = fresh('clip')[0]
        check(meta(clip).get('version') == 'old', f'which says its version ({meta(clip).get("version")})')
        v.press('menu')
        until(lambda: v.state().get('focus') == 'Continue')
        v.press('x')
        check(until(lambda: v.state().get('screen') == 'games'), 'X quits the game')
        stop(v, d)

        # System Update: the version before beside the new one
        prev = card / 'ZyperOS.prev'
        (prev / 'cores').mkdir(parents=True)
        (card / 'ZyperOS/cores/fceumm_libretro.so').rename(prev / 'cores/fceumm_libretro.so')
        (tmp / 'old.files').rename(prev / '.files')
        zyperos(card / 'ZyperOS', NEW)

        v, d = start('after')
        rel = str(clip.relative_to(card))
        check(to_album(rel) and until(lambda: 'Your Clips Still Play' in v.drawn()), 'after an update, Album says that the clip still plays')
        check('Save Videos' in v.drawn() and 'Not Now' in v.drawn(), 'with Save Videos and Not Now')
        check([p.name for p in kept.iterdir() if p.is_dir()] == [old] and (kept / 'index').exists(), 'as its emulator is kept')
        dw.ask(v.sock, f'shot {tmp / "said.png"}')
        v.press('right')
        v.press('a')
        check(until(lambda: len(fresh('mp4')) == 1), 'Save Videos makes a video of it')
        check(until(lambda: v.state().get('screen') == 'Album Library'), 'and Album is there again')
        check('1 video saved' in ' '.join(v.drawn()), 'and says how many')
        check(v.to('right', rel, 'Album Library') and v.step('a', 'Album Viewer', rel), 'the clip is in the list, and A opens it')
        at, n = frames(), text().count('diatom: clip: shown')
        v.press('a')
        check(until(lambda: frames() > at + 40) and text().count('diatom: clip: shown') > n, 'A plays it, which the new emulator could not')
        v.press('x')
        check(until(lambda: here() == ('Clip', 'Play from Here')), 'X, Play from Here')
        v.press('a')
        at = frames()
        until(lambda: frames() > at + 40)
        v.press('menu')
        check(until(lambda: here() == ('Played', 'Continue')) and v.step('down', 'Played', 'Save'), 'MENU, Save')
        v.press('a')
        check(until(lambda: 'different emulator' in ' '.join(v.drawn())), 'says that the game here could not open such a save')
        v.press('b')
        check(v.to('down', 'Back to Clip', 'Played'), 'Back to Clip')
        v.press('a')
        time.sleep(0.5)
        v.press('b')
        check(until(lambda: here() == ('Album Viewer', rel)), 'B is Album')
        v.press('b')
        until(lambda: v.state().get('screen') == 'Album Library')
        v.press('b')
        until(lambda: v.state().get('screen') == 'systems')
        stop(v, d)

        v, d = start('again')
        to_album(rel)
        check(until(lambda: v.at('Album Library')) and v.to('right', rel, 'Album Library'), 'the next time, nothing is asked')
        clip.unlink()
        stop(v, d)
        v, d = start('gone')
        to_album(rel)
        check(until(lambda: not kept.exists()), 'and with the clip gone, its emulator is let go')
        check('clipkeep: ended' not in v.text(), 'with nothing that went wrong')
        stop(v, d)
    finally:
        if '--keep' in sys.argv:
            shutil.copytree(tmp, sys.argv[sys.argv.index('--keep') + 1], dirs_exist_ok=True, symlinks=True,
                            ignore=shutil.ignore_patterns('*.sock'))
        for p in procs:
            if p.poll() is None:
                p.kill()
            p.wait()
        shutil.rmtree(place, ignore_errors=True)
    print(f'check-clipkeep: {"ok" if not cw.fails else f"{len(cw.fails)} failed"}')
    return 1 if cw.fails else 0


if __name__ == '__main__':
    sys.exit(main())

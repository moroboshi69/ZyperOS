#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Walk MP4's Music tabs on each handheld in the headless launcher.
The browser remembers each tab's selection. Opening an Albums or Artists
shortcut changes tabs in place. START and both lock chords must leave the
browser, its selection and the stored game shelf view intact."""
import importlib.machinery
import importlib.util
import os
import shutil
import sqlite3
from contextlib import closing
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from handhelds import ids  # noqa: E402
import deskwalk as dw  # noqa: E402
BINARY = ROOT / 'build-native/zyperos'
fails = []


def check(ok, what):
    print(f'  {"ok  " if ok else "FAIL"} {what}')
    if not ok:
        fails.append(what)


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def view(card):
    """MP4's shelf's View as the handheld's database keeps it"""
    with closing(sqlite3.connect(card / 'userdata/zyperos.db')) as db, db:
        row = db.execute("SELECT value FROM settings WHERE key='view.MP4'").fetchone()
    return row[0] if row else 'covers'


def run(desk, rs, tmp, device):
    card = tmp / device
    rs.media_card(card)
    desk.card_sounds(card)
    env = desk.card_env(card, None)
    subprocess.run([str(BINARY), '--set', 'tour.done=1'], env=env, check=True, stdout=subprocess.DEVNULL)
    sock = Path(tempfile.gettempdir()) / f'zyperos-mp4views-{os.getpid()}-{device}.sock'
    flags = tmp / f'{device}-flags'
    flags.mkdir()
    env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
               ZYPEROS_DESK_SOCK=str(sock), ZYPEROS_FLAG_DIR=str(flags), ZYPEROS_CTL_DIR=str(tmp / f'{device}-ctl'))
    env.pop('ZYPEROS_HEADLESS', None)
    log = open(tmp / f'{device}.log', 'w')
    p = subprocess.Popen([str(BINARY), '--device', device], env=env, stdout=log, stderr=subprocess.STDOUT)
    try:
        w = dw.Walk(sock, p, tmp / f'{device}.log')
        albums, artists, library = 'MP4 / Music / Albums', 'MP4 / Music / Artists', 'MP4 / Music'
        ok = (w.up('systems') and dw.to_mp4_category(sock, 'Music') and w.at(library, 'Playlists') and
              w.to('down', 'Albums', library) and w.step('a', albums, 'First Light'))
        check(ok, f'{device}: Music opens the album browser with First Light selected ({w.state()})')
        if not ok:
            return
        original = view(card)
        check(original == 'covers', f'{device}: the default shelf view is Covers')
        ok = (w.step('right', albums, 'Night Drive') and w.step('r1', artists, 'Demo Library') and
              w.step('l1', albums, 'Night Drive') and w.step('right', albums, 'Quiet Hours') and
              w.step('right', albums, 'First Light') and w.step('left', albums, 'Quiet Hours'))
        check(ok, f'{device}: the album row wraps both ways and keeps its cursor across tabs ({w.state()})')
        ok = (ok and w.step('up', library, 'Playlists') and w.step('down', library, 'Artists') and
              w.step('a', artists, 'Demo Library') and w.step('down', library, 'Playlists') and
              w.to('down', 'Albums', library) and w.step('a', albums, 'Quiet Hours'))
        check(ok, f'{device}: library shortcuts switch tabs and keep the album selection ({w.state()})')
        if not ok:
            return

        def unchanged():
            return w.at(albums, 'Quiet Hours') and view(card) == original

        check(w.press('start') and unchanged(), f'{device}: START leaves the album and shelf view unchanged')
        check(w.press('select+start') and unchanged(), f'{device}: SELECT with START changes nothing')
        dw.ask(sock, 'press start')
        held = dw.until(lambda: 'start' in w.state().get('held', []))
        dw.ask(sock, 'press select')
        joined = dw.until(lambda: {'start', 'select'} <= set(w.state().get('held', [])))
        dw.ask(sock, 'release select')
        dw.ask(sock, 'release start')
        released = dw.until(lambda: not {'start', 'select'} & set(w.state().get('held', [])))
        check(held and joined and released and unchanged(), f'{device}: START then SELECT changes nothing')
        check(w.step('left', albums, 'Night Drive') and view(card) == original,
              f'{device}: MP4 stays open and responds to the next press after the chord')
        shot = tmp / f'{device}-albums.png'
        check(dw.ask(sock, f'shot {shot}').get('ok') and shot.is_file(), f'{device}: the album browser draws')
        check(w.step('b', 'MP4 / Library', 'Music') and w.step('b', 'systems') and p.poll() is None,
              f'{device}: one Back reaches MP4 Home and the next closes it')
        dw.ask(sock, 'quit')
        try:
            p.wait(timeout=10)
        except subprocess.TimeoutExpired:
            pass
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        log.close()
        if sock.exists():
            sock.unlink()


def main():
    if not BINARY.is_file():
        print('check-mp4views: build-native/zyperos missing (make native)')
        return 1
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-mp4views-'))
    try:
        for device in ids():   # every handheld in config/handhelds
            print(f'{device}:')
            run(desk, rs, tmp, device)
    finally:
        if not fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f'check-mp4views: {len(fails)} failed (logs in {tmp})')
        return 1
    print('ok: Music tabs keep their selection and lock chords leave the album browser open')
    return 0


if __name__ == '__main__':
    sys.exit(main())

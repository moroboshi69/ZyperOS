#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-files-moves: an album moved in Files, and its playlist follows.

Files itself, driven by its buttons on a launcher's scratch card
(apps/files/check/app-check.c, "album"), moves Music/Low Tide/First Light to
Music/High Tide and renames it to Second Light. What it said to the system
(zy_moved) becomes the list its keeper would have written, and the launcher
starts. The keeper itself, from the app's pipe to that list, is
check-movedkeep's and check-zyapp's.

Twice, on two cards: with what Files said, and with nothing said, where the
playlist must still name the old place. So a green here is Files' own word."""
import importlib.machinery
import importlib.util
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / 'build-native/files-moves-app'


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(mod)
    return mod


start = module('appmoves_start_check', ROOT / 'tools/appmoves-start-check.py')
OLD = ['Music/Low Tide/First Light/01 One.mp3', 'Music/Low Tide/First Light/02 Two.mp3']
NEW = ['Music/High Tide/Second Light/01 One.mp3', 'Music/High Tide/Second Light/02 Two.mp3']


def album(c, say):
    print(f'an album moved in Files, {"which says so" if say else "and nothing said"}:')
    for rel in OLD + ['Music/High Tide/Other/01 First.mp3']:
        c.song(rel)
    c.playlist(OLD)
    r = subprocess.run([str(APP), 'album', str(c.dir)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode:
        print(r.stdout)
    start.check(r.returncode == 0 and all((c.top / n).exists() for n in NEW) and not (c.top / OLD[0]).exists(),
                'Files moved the album and renamed it')
    told = [ln.split('\t') for ln in (c.dir / 'moves.txt').read_text().splitlines()] if r.returncode == 0 else []
    start.check([t[0] for t in told] == ['d', 'd'], f'and said two moves, a folder each ({len(told)})')
    if say:
        (c.top / start.LIST).write_text(start.moves_list(told))
    w = c.home()
    want = NEW if say else OLD
    start.check(c.songs() == want, f'the playlist names {"the new place" if say else "the old place still"} ({c.songs()})')
    start.quit_(w)


def main():
    for binary in (start.BINARY, APP):
        if not binary.is_file():
            print(f'check-files-moves: {binary.name} missing (make check-files-moves)')
            return 1
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-filesmoves-')).resolve()
    try:
        for name, say in (('said', True), ('unsaid', False)):
            album(start.Card(tmp, desk, rs, name), say)
    finally:
        if not start.fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if start.fails:
        print(f'check-files-moves: {len(start.fails)} failed (the cards and logs in {tmp})')
        return 1
    print('check-files-moves: an album moved in Files keeps its place in a playlist')
    return 0


if __name__ == '__main__':
    sys.exit(main())

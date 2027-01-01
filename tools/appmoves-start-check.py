#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-appmoves-start: what an app said it moved (zy_moved) is followed by
the launcher's next start (src/shelfbuild.c's moves_ready, src/appmoves.h).
check-appmoves holds the reading, the proof and the going on; this one holds
that the launcher calls it, and when. The real launcher in desk mode's dummy
window, on a scratch card, with the list an app's keeper would have written
(src/movedlist.h) and the files at their new places:

  - one folder renamed: the playlist's lines name the new place before the
    home is drawn, and neither the list nor a note is left;
  - 150 songs renamed one by one, more than one part of a go: the home is up,
    the parts are said behind it, all 150 lines follow, and a song loose at
    the top of Music, which waits for that, is then in Singles;
  - 4096 moves, the most a list may have: the home is drawn first, and the
    launcher counts its parts, one a pass of the home, so no pass has more;
  - a list with no end (the power went while the app ran): no line changes,
    and the list is taken away;
  - a pair on the second card: followed with that card mounted, and with none
    in, nothing of the list is said;
  - the folder picker and the in-game menu, which are the launcher started
    over a running app, leave the list as it is, byte for byte.

Every wait is for an event (tools/deskwalk.py). build-native/zyperos must be
built (make native)."""
import importlib.machinery
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / 'build-native/zyperos'
sys.path.insert(0, str(ROOT / 'tools'))
import deskwalk as dw  # noqa: E402

fails = []
LIST = '.userdata/shared/.zyperos/moved-by-apps'
NOTE = '.userdata/shared/.zyperos/paths-moved'


def check(ok, what):
    print(f'  {"ok  " if ok else "FAIL"} {what}')
    if not ok:
        fails.append(what)


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(mod)
    return mod


def line(text):
    """A line of the list as the keeper writes it: the sum (FNV-1a, 32 bits)
    of the rest, a space, the rest"""
    h = 2166136261
    for b in text.encode():
        h = (h ^ b) * 16777619 & 0xffffffff
    return f'{h:08x} {text}\n'


def moves_list(pairs, run='1766700000-00112233445566aa', end=True):
    """One run of an app: its head, a line a pair (kind, from, to), its end"""
    out = line(f'i\t{run}') + ''.join(line(f'{k}\t{a}\t{b}') for k, a, b in pairs)
    return out + (line(f'e\t{run}\t{len(pairs)}') if end else '')


class Card:
    def __init__(self, tmp, desk, rs, name):
        self.top = tmp / name / 'card'
        self.top.parent.mkdir()
        rs.media_card(self.top)
        shutil.rmtree(self.top / 'Music', ignore_errors=True)
        desk.card_sounds(self.top)
        (self.top / LIST).parent.mkdir(parents=True, exist_ok=True)
        self.env = desk.card_env(self.top, None)
        self.env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
                        ZYPEROS_SHARED=str(self.top / '.userdata/shared'),
                        ZYPEROS_CARDSLOT_STATE=str(tmp / name / 'slot'), ZYPEROS_CARD2=str(tmp / name / 'card2'),
                        ZYPEROS_FLAG_DIR=str(tmp / name))
        self.env.pop('ZYPEROS_HEADLESS', None)
        self.dir = tmp / name
        self.runs = 0
        subprocess.run([str(BINARY), '--set', 'tour.done=1'], env=self.env, check=True, stdout=subprocess.DEVNULL)

    def song(self, rel):
        (self.top / rel).parent.mkdir(parents=True, exist_ok=True)
        (self.top / rel).write_bytes(b'\x00' * 64)

    def playlist(self, songs):
        p = self.top / 'Music/Playlists/Walk.m3u8'
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(''.join(f'../{s[len("Music/"):]}\n' for s in songs))

    def songs(self):
        text = (self.top / 'Music/Playlists/Walk.m3u8').read_text()
        return ['Music/' + s[3:] for s in text.splitlines() if s.startswith('../')]

    def said(self, pairs, end=True):
        (self.top / LIST).write_text(moves_list([(k, self.top / a if isinstance(a, str) else a, self.top / b)
                                                 for k, a, b in pairs], end=end))

    def start(self, *args):
        self.runs += 1
        sock = Path(tempfile.gettempdir()) / f'zymoves-{os.getpid()}.sock'
        if sock.exists():
            sock.unlink()
        log = self.dir / f'run{self.runs}.log'
        with open(log, 'w') as out:
            p = subprocess.Popen([str(BINARY), *args], env=dict(self.env, ZYPEROS_DESK_SOCK=str(sock)), stdout=out,
                                 stderr=subprocess.STDOUT)
        return dw.Walk(sock, p, log)

    def home(self):
        w = self.start('--device', 'pixel2')
        up = dw.until(lambda: 'Open games' in w.drawn() or w.proc.poll() is not None) and 'Open games' in w.drawn()
        check(up, 'the launcher is on its home')
        return w

    def gone(self):
        return not (self.top / LIST).exists() and not (self.top / NOTE).exists()


def quit_(w):
    try:
        dw.ask(w.sock, 'quit')
    except (OSError, ValueError):
        pass
    try:
        w.proc.wait(timeout=dw.CEILING)
    except subprocess.TimeoutExpired:
        w.proc.kill()
        w.proc.wait()
        check(False, 'the launcher ends when it is asked to')


def one_folder(c):
    print('a folder an app renamed:')
    c.song('Music/Low Tide/Second Light/01 One.mp3')
    c.song('Music/Low Tide/Second Light/02 Two.mp3')
    c.playlist(['Music/Low Tide/First Light/01 One.mp3', 'Music/Low Tide/First Light/02 Two.mp3'])
    c.said([('d', 'Music/Low Tide/First Light', 'Music/Low Tide/Second Light')])
    w = c.home()
    now = c.songs()
    check(now == ['Music/Low Tide/Second Light/01 One.mp3', 'Music/Low Tide/Second Light/02 Two.mp3'],
          f'its playlist names the new place by the time the home is drawn ({now})')
    check(c.gone(), 'the list is taken away, and no note is left')
    quit_(w)


def long_go(c):
    print('150 songs an app renamed one by one, and a loose song:')
    names = [(f'Music/Low Tide/Old/{i:03}.mp3', f'Music/Low Tide/New/{i:03} b.mp3') for i in range(150)]
    for _, new in names:
        c.song(new)
    c.song('Music/Loose Song.mp3')
    c.playlist([old for old, _ in names])
    c.said([('f', old, new) for old, new in names])
    w = c.home()
    want = [new for _, new in names]
    check(dw.until(lambda: c.songs() == want), f'every line follows ({sum(s in want for s in c.songs())} of 150)')
    check(dw.until(c.gone), 'the list is taken away, and the note once the last part is said')
    check(dw.until(lambda: (c.top / 'Music/Singles/Loose Song.mp3').exists()),
          'the loose song, which waited for that, is in Singles')
    quit_(w)


def the_most(c):
    print('4096 songs an app renamed one by one, the most of a list:')
    names = [(f'Music/Low Tide/Old/{i:04}.mp3', f'Music/Low Tide/New/{i:04} b.mp3') for i in range(4096)]
    for _, new in names:
        c.song(new)
    some = names[:50] + names[-50:]
    c.playlist([old for old, _ in some])
    c.said([('f', old, new) for old, new in names])
    w = c.home()
    said = re.compile(r"the app's moves are said behind the home in (\d+) parts, the longest (\d+) ms")
    check(dw.until(lambda: said.search(w.text())), 'the home is up, and every part is said behind it')
    read = re.search(r"an app's 4096 moves read in (\d+) ms.*, (\d+) goes still to say", w.text())
    parts = said.search(w.text())
    if read and parts:
        print(f'       read in {read[1]} ms before the home, the longest of {parts[1]} parts {parts[2]} ms')
    check(bool(read and parts) and int(read[2]) == int(parts[1]) == 64, 'none of them before it: 64 parts, one a pass of the home')
    check(c.songs() == [new for _, new in some], 'the first songs and the last ones follow')
    check(c.gone(), 'the list is taken away, and no note is left')
    quit_(w)


def no_end(c):
    print('a list with no end:')
    c.song('Music/Low Tide/Second Light/01 One.mp3')
    was = ['Music/Low Tide/First Light/01 One.mp3']
    c.playlist(was)
    c.said([('d', 'Music/Low Tide/First Light', 'Music/Low Tide/Second Light')], end=False)
    w = c.home()
    check(c.songs() == was and c.gone(), 'no line is changed, and the list is taken away')
    quit_(w)


def second_card(c):
    two = Path(c.env['ZYPEROS_CARD2'])
    for state, says, what in (('mounted', True, 'followed with that card in'),
                              ('absent', False, 'with no second card in, nothing of the list is said')):
        print(f'a song an app took from the second card ({state}):')
        two.mkdir(exist_ok=True)
        c.song('Music/Low Tide/Brought/01 One.mp3')
        Path(c.env['ZYPEROS_CARDSLOT_STATE']).write_text(
            f'state {state}\nseq 1\nslot TF2\n' + (f'fs exfat\nkind exFAT\nserial 1A2B-3C4D\nmount {two}\n' if says else ''))
        c.said([('f', two / 'Music/01 One.mp3', 'Music/Low Tide/Brought/01 One.mp3')])
        w = c.home()
        check(("moves: an app's 1 moves read" in w.text()) == says and c.gone(), what)
        quit_(w)


def over_an_app(c):
    print('the launcher over a running app:')
    c.song('Music/Low Tide/Second Light/01 One.mp3')
    c.playlist(['Music/Low Tide/First Light/01 One.mp3'])
    c.said([('d', 'Music/Low Tide/First Light', 'Music/Low Tide/Second Light')])
    (c.top / 'Apps/walk').mkdir(parents=True, exist_ok=True)
    (c.top / 'Comics').mkdir(exist_ok=True)
    was = (c.top / LIST).read_bytes()

    def untouched():
        return (c.top / LIST).exists() and (c.top / LIST).read_bytes() == was and not (c.top / NOTE).exists() and \
            not (c.top / (LIST + '.tries')).exists() and c.songs() == ['Music/Low Tide/First Light/01 One.mp3']

    w = c.start('--pick-folder', str(c.top), str(c.top / 'Apps/walk'))
    check(w.up('Choose a Folder'), 'the folder picker is up')
    w.ends('b')
    check(untouched(), 'the folder picker leaves the list and the playlist as they are')
    w = c.start('--port-menu', 'APPS', str(c.top / 'Apps/walk'))
    check(w.up(focus='Continue'), 'the in-game menu is up')
    w.ends('b')
    check(untouched(), 'and so does the in-game menu')


def main():
    if not BINARY.is_file():
        print('check-appmoves-start: build-native/zyperos missing (make native)')
        return 1
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-appmoves-')).resolve()
    try:
        for walk in (one_folder, long_go, the_most, no_end, second_card, over_an_app):
            walk(Card(tmp, desk, rs, walk.__name__))
    finally:
        if not fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f'check-appmoves-start: {len(fails)} failed (the cards and logs in {tmp})')
        return 1
    print('check-appmoves-start: what an app moved is followed at the next start, and never by a launcher over the app')
    return 0


if __name__ == '__main__':
    sys.exit(main())

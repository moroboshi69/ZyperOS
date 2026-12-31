#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-vidplace's walk: a video's place (src/vidplace.h, DESIGN.md 11.14) as
the queue moves, on the real launcher in desk mode's dummy window against a
stand-in MP4 daemon on its own socket (ZYPEROS_MP4_SOCKET), so no window opens
and no sound plays. A series of three files on the README's media card, the
second and third with a place kept, the first back on its player after a
power-off (mp4.resume):
  - R1 in its middle keeps the first's place, and the second plays from its
    own, even with a second of the first's still on its way from the daemon;
  - L1 there is its start, and its place stays for its first minute; L1 again
    is the first, from its place;
  - a file played past its first minute takes a new place;
  - a file that plays out to its end has none, and the one the queue goes on
    to by itself plays from its own;
  - a file that plays on, no key pressed and no pause, is written every half
    minute, as a book is: what a battery that dies leaves;
  - a file the card stops giving, as one pulled out does, keeps its place.
Every wait is for an event, never a time: the daemon sent what a key asks, the
row saying what it should, or the launcher answering its socket.
build-native/zyperos must be built (make native)."""
from contextlib import closing
import importlib.machinery
import importlib.util
import os
import shutil
import sqlite3
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / 'build-native/zyperos'
SHOW = 'Videos/Planet/'
ONE, TWO, THREE = (SHOW + n for n in ('01 Poles.mp4', '02 Caves.mp4', '03 Deserts.mp4'))
LEN = 2700.0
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


walk = module('deskwalk', ROOT / 'tools/deskwalk.py')
p8 = module('pico8_mp4_check', ROOT / 'tools/pico8-mp4-check.py')


class Daemon(p8.Daemon):
    """check-pico8-mp4's stand-in mp4d, with a film's length, PLAY paused=1,
    and, with `late` set, a next file that opens only when answer() says so:
    as the real daemon may, it first reports the old file's second once more"""

    def __init__(self, path, playing):
        self.late, self.waiting = False, None
        super().__init__(path, playing)
        self.len = LEN

    def command(self, line):
        if line.split('\t')[0] != 'PLAY':
            super().command(line)
            return
        with self.lock:
            self.waiting = dict(kv.split('=', 1) for kv in line.split('\t')[1:] if '=' in kv)
            if self.late:
                self.send(f'POS\tat={self.at:.1f}\tlen={self.len:.1f}')
                self.state = 'stopped'      # no more of them from the tick
            else:
                self.open()
            self.got.append(line)           # once what it says of it is sent

    def answer(self):
        """the file the last PLAY named, open at last"""
        with self.lock:
            self.late = False
            self.open()

    def open(self):
        f = self.waiting
        self.file, self.at = f['path'], float(f.get('at', 0))
        self.state = 'paused' if f.get('paused') == '1' else 'playing'
        self.send(f'META\ttitle={Path(self.file).stem[3:]}\tartist=\talbum=\tlen={self.len:.1f}'
                  '\tchapters=0\tvideo=0x0')
        self.send(f'STATE\tstate={self.state}\tpath={self.file}')
        self.send(f'POS\tat={self.at:.1f}\tlen={self.len:.1f}')


def rows(card):
    """The videos' places, read only, so nothing takes the database's write
    lock from under the launcher"""
    try:
        with closing(sqlite3.connect(f'file:{card / "userdata/zyperos.db"}?mode=ro', uri=True, timeout=5)) as db, db:
            return dict(db.execute("SELECT key, value FROM settings WHERE key LIKE 'video.Videos/%'"))
    except sqlite3.Error:
        return {}


def main():
    if not BINARY.is_file():
        print('check-vidplace: build-native/zyperos missing (make native)')
        return 1
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-vidplace-'))
    short = Path(tempfile.gettempdir())
    msock, dsock = short / f'zyv-m-{os.getpid()}.sock', short / f'zyv-d-{os.getpid()}.sock'
    cdir = short / f'zyv-c-{os.getpid()}'
    daemon = p = None
    try:
        card = tmp / 'card'
        rs.media_card(card)
        (card / SHOW).mkdir(parents=True)
        for name in (ONE, TWO, THREE):
            (card / name).touch()
        desk.card_sounds(card)
        subprocess.run([str(BINARY), '--set', 'tour.done=1'], env=desk.card_env(card, None), check=True,
                       stdout=subprocess.DEVNULL)
        with closing(sqlite3.connect(card / 'userdata/zyperos.db')) as db, db:
            for key, value in ((f'video.{TWO}', '900.0'), (f'video.{THREE}', '700.0'),
                               ('mp4.resume', f'playing\talbum\t83.4\t{ONE}')):
                db.execute('INSERT OR REPLACE INTO settings(key,value) VALUES(?,?)', (key, value))

        cdir.mkdir(mode=0o700, exist_ok=True)
        (tmp / 'flags').mkdir()
        daemon = Daemon(str(msock), str(card / 'Music/none.mp3'))
        daemon.state = 'stopped'
        env = desk.card_env(card, None)
        env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
                   ZYPEROS_DESK_SOCK=str(dsock), ZYPEROS_FLAG_DIR=str(tmp / 'flags'), ZYPEROS_CTL_DIR=str(cdir),
                   ZYPEROS_MP4_SOCKET=str(msock), ZYPEROS_EQ_FILE=str(tmp / 'eq'),
                   ZYPEROS_DIATOM_SOCKET=str(tmp / 'no-diatom'), ZYPEROS_DIATOM_PIDFILE=str(tmp / 'diatom.pid'))
        env.pop('ZYPEROS_HEADLESS', None)
        logp = tmp / 'log'
        with open(logp, 'w') as out:
            p = subprocess.Popen([str(BINARY), '--device', 'pixel2'], env=env, stdout=out,
                                 stderr=subprocess.STDOUT)
        steps(card, daemon, p, dsock)
        if fails:
            keep = [l for l in logp.read_text(errors='replace').splitlines() if l.startswith('mp4')]
            print('    ' + '\n    '.join(keep[-30:] + [l for l in daemon.got if l.startswith('PLAY')]))
    except TimeoutError as e:
        check(False, f'{e}, within {walk.CEILING} s')
    finally:
        if p and p.poll() is None:
            try:
                walk.ask(dsock, 'quit')
                p.wait(timeout=walk.CEILING)
            except (OSError, subprocess.TimeoutExpired):
                p.kill()
                p.wait()
        if daemon:
            daemon.close()
        for sock in (msock, dsock):
            if sock.exists():
                sock.unlink()
        shutil.rmtree(cdir, ignore_errors=True)
        shutil.rmtree(tmp, ignore_errors=True)
    print(f'check-vidplace walk: {"OK" if not fails else f"{len(fails)} failed"}')
    return 1 if fails else 0


def steps(card, daemon, p, dsock):
    def waited(ok, what):
        if not walk.until(ok):
            raise TimeoutError(what)

    def taken():
        """what the daemon has said so far is read and acted on: the launcher
        answers its socket once a pass of its loop, which polls MP4"""
        for _ in range(3):
            walk.ask(dsock, 'state')

    def place(name):
        return rows(card).get(f'video.{name}', '')

    def move(key, name):
        before = len(daemon.plays())
        walk.ask(dsock, f'press {key}')
        walk.ask(dsock, f'release {key}')
        waited(lambda: len(daemon.plays()) > before, f'{key}: the next PLAY sent')
        check(daemon.plays()[-1].endswith(name), f'{key} goes to {Path(name).name}')
        taken()

    def begins():
        """the second the last PLAY was to begin at"""
        line = next(x for x in reversed(list(daemon.got)) if x.startswith('PLAY'))
        return next((x[3:] for x in line.split('\t') if x.startswith('at=')), '')

    def at(second, name):
        """the file on the player reaches `second`, and its row says so"""
        daemon.at = second
        daemon.say('playing')
        walk.until(lambda: place(name) == f'{second:.1f}')
        taken()

    def says(one, two, three, what):
        got = (place(ONE), place(TWO), place(THREE))
        check(got == (one, two, three), f'{what}: places {got}, want {(one, two, three)}')

    waited(lambda: dsock.exists() or p.poll() is not None, 'the launcher up')
    waited(lambda: daemon.plays() and daemon.plays()[-1].endswith(ONE), 'the first file back after a power-off')
    at(1200.0, ONE)
    says('1200.0', '900.0', '700.0', 'the first at 20:00')

    daemon.late = True
    move('r1', TWO)
    says('1200.0', '900.0', '700.0', "R1, the old file's second still on its way")
    daemon.answer()
    taken()
    says('1200.0', '900.0', '700.0', 'R1: the place left is kept, the place arrived at too')

    check(begins() == '900.0', f'and it plays from its place ({begins()})')

    # L1 is Start Over in a file's middle, and then the file before
    walk.ask(dsock, 'press l1')
    walk.ask(dsock, 'release l1')
    waited(lambda: 'SEEK\tat=0.0' in list(daemon.got), 'L1: to its start')
    taken()
    says('1200.0', '900.0', '700.0', 'taken back to its start: its place stays for its first minute')
    move('l1', ONE)
    check(begins() == '1200.0', f'L1 again: the file before, from its place ({begins()})')
    says('1200.0', '900.0', '700.0', 'which stays, as the second\'s does')

    move('r1', TWO)
    check(begins() == '900.0', f'the second from its place again ({begins()})')
    at(1500.0, TWO)
    says('1200.0', '1500.0', '700.0', 'the second past its first minute takes a new place')
    # Short of the length said, as a file whose length is a guess ends
    at(LEN - 200, TWO)
    before = len(daemon.plays())
    daemon.end()
    waited(lambda: len(daemon.plays()) > before, 'the end: the next PLAY sent')
    taken()
    says('1200.0', '', '700.0', 'played out: none, and the next keeps its own')
    check(begins() == '700.0', f'the next one goes on from its place by itself ({begins()})')

    def plays_to(second):
        """the daemon's next report, read by the launcher"""
        with daemon.lock:
            daemon.at = second
            daemon.send(f'POS\tat={second:.1f}\tlen={LEN:.1f}')
        taken()

    plays_to(720.0)
    says('1200.0', '', '700.0', 'not again within half a minute')
    plays_to(735.0)
    says('1200.0', '', '735.0', 'written as it plays')
    plays_to(750.0)
    says('1200.0', '', '735.0', 'not again within half a minute of that')
    plays_to(770.0)
    says('1200.0', '', '770.0', 'and again after it')

    with daemon.lock:
        daemon.state = 'stopped'
        daemon.send('ERROR\twhy=Input/output error')
        daemon.send(f'STATE\tstate=stopped\tpath={daemon.file}')
    taken()
    says('1200.0', '', '770.0', 'a file that cannot be read on is not one played out')


if __name__ == '__main__':
    sys.exit(main())

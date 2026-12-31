#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-lockground: what the one lock is over (src/menukeys_screen.h,
DESIGN.md 11.61), on the real launcher in desk mode's dummy window on the
README's media card, as the Pixel 2, against a stand-in MP4 daemon on its own
socket (ZYPEROS_MP4_SOCKET, check-pico8-mp4's, which can say the file playing
has a picture). Hold to Unlock at 0.5 s, so each unlock is short.

- On the home, the clock landscape replaces the previous screen.
- The title below the clock updates when the track changes.
- A video stays dim and playing after the reminder clears. A press brings
  the reminder back. The picture stops when paused and the lock goes dark.

Every wait is for an event (the log's
line, a string drawn, the daemon sent a line, the desk's state, a shot that
changed), never a time; each has a ceiling (CEILING) reached only when it
never comes. --binary runs another launcher, such as one built from an older
tree, to show this check fails there.
build-native/zyperos must be built (make native)."""
import argparse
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


walk = module('deskwalk', ROOT / 'tools/deskwalk.py')
p8 = module('pico8_mp4_check', ROOT / 'tools/pico8-mp4-check.py')
ls = module('loadstate_check', ROOT / 'tools/loadstate-check.py')
CEILING = walk.CEILING


class Daemon(p8.Daemon):
    """check-pico8-mp4's stand-in mp4d, which also answers STOP, and says the
    file playing has a picture while `video` is set (META's video=)"""
    video = None

    def send(self, line):
        if line.startswith('META\t') and self.video:
            line = line.replace('\tvideo=0x0', f'\tvideo={self.video}')
        super().send(line)

    def command(self, line):
        if line.split('\t')[0] == 'STOP':
            with self.lock:
                self.got.append(line)
                self.state = 'stopped'
                self.send(f'STATE\tstate=stopped\tpath={self.file}')
            return
        super().command(line)

    def retitle(self, title, at, artist=''):
        """the song moved on by itself, as playing does, and its tags read
        another title, one no screen has drawn yet"""
        with self.lock:
            self.at = at
            self.send(f'META\ttitle={title}\tartist={artist}\talbum=\tlen={self.len:.1f}\tchapters=0\tvideo=0x0')
            self.send(f'POS\tat={self.at:.1f}\tlen={self.len:.1f}')


def apart(a, b, box):
    """The share of a box of two shots (fractions of the width and height)
    whose pixels differ"""
    w, h, pa = ls.png_pixels(a)
    _, _, pb = ls.png_pixels(b)
    x0, y0, x1, y1 = int(box[0] * w), int(box[1] * h), int(box[2] * w), int(box[3] * h)
    seen = [(pa[y][x], pb[y][x]) for y in range(y0, y1, 3) for x in range(x0, x1, 3)]
    return sum(1 for p, q in seen if max(abs(i - j) for i, j in zip(p, q)) > 24) / max(len(seen), 1)


class Launcher:
    """One launcher on the media card, as the Pixel 2, with its own daemon"""

    def __init__(self, binary, desk, tmp, name):
        short = Path(tempfile.gettempdir())
        self.name, self.tmp = name, tmp
        self.msock = short / f'zylg-m-{os.getpid()}-{name}.sock'
        self.sock = short / f'zylg-d-{os.getpid()}-{name}.sock'
        self.cdir = short / f'zylg-c-{os.getpid()}-{name}'
        self.cdir.mkdir(mode=0o700, exist_ok=True)
        card = tmp / f'{name}-card'
        rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
        rs.media_card(card)
        desk.card_sounds(card)
        env = desk.card_env(card, None)
        subprocess.run([str(binary), '--set', 'tour.done=1'], env=env, check=True, stdout=subprocess.DEVNULL)
        with closing(sqlite3.connect(card / 'userdata/zyperos.db')) as db, db:
            db.execute('INSERT OR REPLACE INTO settings(key, value) VALUES(?, ?)',
                       ('menukeys', '1;shot:l1,lock:l2,hold:500'))
        flags = tmp / f'{name}-flags'
        flags.mkdir(exist_ok=True)
        self.daemon = Daemon(str(self.msock), str(card / 'Music/none.mp3'))
        self.daemon.state = 'stopped'
        env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
                   ZYPEROS_DESK_SOCK=str(self.sock), ZYPEROS_FLAG_DIR=str(flags), ZYPEROS_CTL_DIR=str(self.cdir),
                   ZYPEROS_MP4_SOCKET=str(self.msock), ZYPEROS_EQ_FILE=str(tmp / f'{name}-eq'))
        env.pop('ZYPEROS_HEADLESS', None)
        self.logp = tmp / f'{name}.log'
        self.out = open(self.logp, 'w')
        self.proc = subprocess.Popen([str(binary), '--device', 'pixel2'], env=env, stdout=self.out,
                                     stderr=subprocess.STDOUT)
        self.n = 0

    def log(self):
        return self.logp.read_text(errors='replace')

    def drawn(self, text):
        return text in walk.drawn_lines(self.log())

    def ask(self, line):
        return walk.ask(self.sock, line)

    def state(self):
        return self.ask('state')

    def shot(self, tag):
        self.n += 1
        path = self.tmp / f'{self.name}-{self.n:02d}-{tag}.png'
        self.ask(f'shot {path}')
        return path

    def waited(self, ok, what):
        if walk.until(ok):
            return True
        check(False, f'{self.name}: {what}, within {CEILING} s')
        keep = [l for l in self.log().splitlines() if l.startswith(('lock:', 'mp4', 'menukeys'))]
        print('    ' + '\n    '.join(keep[-30:]))
        return False

    def key(self, k):
        walk.tap(self.sock, k)

    def held(self, k):
        return k in self.state().get('held', [])

    def count(self, line):
        return self.log().count(line)

    def chord(self):
        """MENU held, L2 pressed and let go, MENU let go: the lock's chord;
        true once the lock says it locked"""
        n = self.count('lock: locked')
        self.ask('press menu')
        ok = self.waited(lambda: self.held('menu'), 'MENU held')
        self.ask('press l2')
        ok = ok and self.waited(lambda: self.held('l2'), 'L2 held with it')
        self.ask('release l2')
        self.ask('release menu')
        return ok and self.waited(lambda: self.count('lock: locked') > n, 'MENU+L2: locked')

    def locks(self):
        """Locked, so far: the one lock's line, or MP4's own lock's from
        before it was the one lock (a launcher from an older tree)"""
        return self.count('lock: locked') + self.count('mp4: locked')

    def unlocks(self):
        """...and opened again, the same way"""
        return self.count('lock: unlocked') + self.count('mp4: unlocked')

    def unlock(self):
        """SELECT+START held until the lock opens (Hold to Unlock 0.5 s)"""
        n = self.unlocks()
        self.ask('press select+start')
        ok = self.waited(lambda: self.unlocks() > n, 'SELECT+START held: unlocked')
        self.ask('release select+start')
        return ok

    def sent(self, line, after=0):
        return lambda: any(l == line for l in self.daemon.got[after:])

    def end(self):
        try:
            self.ask('quit')
            self.proc.wait(timeout=CEILING)
        except (OSError, subprocess.TimeoutExpired, ValueError):
            pass
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait()
        self.out.close()
        self.daemon.close()
        if self.sock.exists():
            self.sock.unlink()
        shutil.rmtree(self.cdir, ignore_errors=True)


def to_albums(L):
    """Open Albums from Music's Library on the demo card: B is the covers it is under."""
    w = walk.Walk(L.sock, L.proc, L.logp)
    opened = walk.to_mp4_category(L.sock, 'Music')
    if not L.waited(lambda: opened and w.at('MP4 / Music / Library', 'Playlists'), 'Music: its Library'):
        return False
    L.key('b')
    return L.waited(lambda: w.at('MP4 / Music / Albums', 'First Light'), 'B: Albums, First Light selected')


def to_now_playing(L):
    """SELECT, A on the first album, A on its first song: Now Playing,
    playing"""
    ok = to_albums(L)
    if ok:
        L.key('a')
        ok = L.waited(lambda: L.drawn('Open Road'), 'A: the album\'s tracks drawn')
    if ok:
        L.key('a')
        ok = (L.waited(lambda: any(l.startswith('PLAY\t') for l in L.daemon.got), 'A on a song: PLAY sent') and
              L.waited(lambda: L.drawn('Pause'), 'Now Playing drawn, playing'))
    return ok


def home(binary, desk, tmp):
    print('MENU+L2 on the home:')
    L = Launcher(binary, desk, tmp, 'home')
    try:
        if not (L.waited(L.sock.exists, 'the launcher up') and L.waited(lambda: L.drawn('Open games'), 'the home drawn')):
            return
        before = L.shot('home')
        if not L.chord():
            return
        L.waited(lambda: L.drawn('0.5 s to unlock') and L.state().get('lit') is True, 'lock drawn and lit')
        locked = L.shot('locked')
        check(apart(before, locked, (0, 0, 1, 0.75)) > 0.5 and L.drawn('0.5 s to unlock'),
              'a separate clock landscape and the configured hold replace the home')
        check(not L.drawn('to turn off'), 'no POWER hint on the home')
        check(L.unlock(), 'SELECT+START held for Hold to Unlock opens it')
    finally:
        L.end()


def now_playing(binary, desk, tmp):
    print('MENU+L2 on Now Playing, a song playing:')
    L = Launcher(binary, desk, tmp, 'song')
    try:
        if not (L.waited(L.sock.exists, 'the launcher up') and L.waited(lambda: L.drawn('Open games'), 'the home drawn')
                and to_now_playing(L)):
            return
        if not L.chord():
            return
        L.waited(lambda: L.drawn('0.5 s to unlock'), 'the lock\'s panel drawn')
        check(not L.drawn('to turn off'), 'music alone does not ask the player to turn off')
        L.daemon.retitle('Night Drive', 42.0, 'Skyline Trio')
        check(L.waited(lambda: L.drawn('Night Drive') and L.drawn('Skyline Trio'), 'the new title and artist under the lock') and
              L.count('lock: unlocked') == 0,
              'the song moved on, now Night Drive by Skyline Trio, '
              'and the lock drew the new title')
        check(L.unlock(), 'SELECT+START held for Hold to Unlock opens it')
        # MP4's own keys: over the same live picture. On a song they are
        # SELECT+START (X is the song's details; it locks on a book or a video)
        n, k = L.unlocks(), L.locks()
        L.ask('press select+start')
        L.ask('release select+start')
        L.waited(lambda: L.locks() > k, 'SELECT+START: locked')
        L.daemon.retitle('Open Water', 84.0)
        check(L.waited(lambda: L.drawn('Open Water'), 'the next title drawn under the lock') and L.unlocks() == n,
              'SELECT+START on Now Playing locks over the same live picture: Open Water drawn under it, still locked')
        check(L.unlock(), 'and SELECT+START opens it')
    finally:
        L.end()


def album_lock(binary, desk, tmp):
    """X opens the selected record's Details. Lock Screen stays on MP4's menu."""
    print('Albums, a song playing:')
    L = Launcher(binary, desk, tmp, 'album-lock')
    try:
        if not (L.waited(L.sock.exists, 'the launcher up') and L.waited(lambda: L.drawn('Open games'), 'the home drawn')
                and to_now_playing(L)):
            return
        w = walk.Walk(L.sock, L.proc, L.logp)
        albums = 'MP4 / Music / Albums'
        k = L.locks()
        ok = (w.step('b', 'Demo Library / First Light', 'First Light') and w.step('b', albums, 'First Light') and
              w.step('x', 'First Light') and w.step('b', albums, 'First Light'))
        check(ok and L.locks() == k, 'X on the album opens its Details and never locks by itself')
        if not ok:
            return
        L.key('menu')
        ok = (L.waited(lambda: L.state().get('screen') == 'MP4', 'MENU on Albums: MP4 menu') and
              w.to('down', 'Lock Screen', 'MP4') and L.drawn('Lock Screen'))
        check(ok and L.locks() == k, 'Selecting the Lock Screen row does not lock until A')
        if not ok:
            return
        L.key('a')
        check(L.waited(lambda: L.locks() > k, 'A on Lock Screen: locked'), 'Lock Screen in the menu locks')
        check(L.unlock(), 'and SELECT+START opens it')
        check(L.waited(lambda: w.at(albums, 'First Light'), 'Albums after unlock'), 'unlock returns to the same record')
    finally:
        L.end()


def video(binary, desk, tmp):
    print('MENU+L2 on a video playing, then paused:')
    L = Launcher(binary, desk, tmp, 'video')
    L.daemon.video = '640x360'
    try:
        if not (L.waited(L.sock.exists, 'the launcher up') and L.waited(lambda: L.drawn('Open games'), 'the home drawn')):
            return
        if not to_albums(L):
            return
        L.key('a')
        if not L.waited(lambda: L.drawn('Open Road'), 'A: the album\'s tracks drawn'):
            return
        L.key('a')
        if not L.waited(lambda: L.sent('VIDEO\tshow=1')(), 'A on it: the video player up (VIDEO show=1)'):
            return
        if not L.chord():
            return
        L.waited(lambda: L.drawn('Locked') and L.state().get('lit') is True, 'the lock\'s panel drawn, lit')
        p0 = L.shot('locked')
        got = len(L.daemon.got)
        check(L.drawn('for 0.5 s to unlock') and not L.drawn('to turn off'),
              'video shows the configured hold, without an unsolicited POWER hint')
        # Check the top strip, clear of the level bar and the subtitles.
        L.waited(lambda: L.state().get('lit') is False or apart(p0, L.shot('later'), (0.2, 0.14, 0.8, 0.25)) > 0.5,
                 'the panel gone or the screen dark')
        check(L.state().get('lit') is True and L.count('lock: unlocked') == 0,
              'over the video playing the screen stays lit after the panel goes, still locked')
        quiet = L.shot('quiet')
        L.key('volup')
        check(L.waited(lambda: apart(quiet, L.shot('volume'), (0.2, 0.14, 0.8, 0.25)) > 0.5,
                       'volume shows the reminder too'), 'the volume bar leaves the reminder visible')
        for key in ('a', 'b', 'left', 'right', 'x', 'y', 'l1', 'r1', 'menu'):
            L.key(key)
        check(L.daemon.state == 'playing' and not any(cmd.split('\t')[0] in ('STOP', 'PAUSE', 'PLAY', 'SEEK')
              for cmd in L.daemon.got[got:]) and L.unlocks() == 0, 'no transport or navigation through the lock')
        check(not L.sent('VIDEO\tshow=0', got)(), 'and the daemon still shows its picture (no VIDEO show=0)')
        check(L.unlock(), 'SELECT+START held for Hold to Unlock opens it')
        L.key('a')
        if not L.waited(lambda: L.sent('PAUSE')(), 'A: PAUSE sent'):
            return
        if not L.chord():
            return
        got = len(L.daemon.got)
        check(L.waited(lambda: L.state().get('lit') is False, 'paused: the screen dark after the panel'),
              'over the video paused the screen goes dark after the panel, as over music')
        check(L.waited(L.sent('VIDEO\tshow=0', got), 'VIDEO show=0 while dark'),
              'and the daemon is told nobody sees its picture (VIDEO show=0)')
        check(L.unlock(), 'SELECT+START held for Hold to Unlock opens it')
        k = L.locks()
        L.key('x')
        ok = L.waited(lambda: L.drawn('Lock Screen'), 'X on the video: Details, with Lock Screen')
        check(ok and L.locks() == k, 'X on a video opens Details, with Lock Screen as its row, and locks nothing by itself')
        if not ok:
            return
        # Up goes round to the last rows, Help and Lock Screen over it
        w = walk.Walk(L.sock, L.proc, L.logp)
        ok = w.to('up', 'Lock Screen')
        check(ok, 'Up to Lock Screen')
        if not ok:
            return
        L.key('a')
        check(L.waited(lambda: L.locks() > k, 'A on Lock Screen: locked'), 'Lock Screen in a video\'s Details locks')
        check(L.unlock(), 'and SELECT+START opens it')
    finally:
        L.end()


def pictures(binary, desk, tmp):
    """Compare the same video frame unlocked, dimmed, and with instructions."""
    card = tmp / 'shots-card'
    module('readme_shots', ROOT / 'tools/readme-shots.py').media_card(card)
    env = desk.card_env(card, None)
    env.update(ZYPEROS_HEADLESS='1', SDL_VIDEODRIVER='dummy', SDL_RENDER_DRIVER='software')
    (card / 'ZyperOS/.last').write_text('MP4\\n\\n')
    def snap(name, *args):
        path = tmp / (name + '.png')
        subprocess.run([str(binary), '--shot', str(path), '--device', 'pixel2', '--theme', 'dark',
                        '--screen', 'systems', '--phase', '3200', '--nowplaying', '0', '0', '83',
                        *args], env=env, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return path
    # Both clocks use exactly the same date, glyphs and moving landscape.
    # A change to a song or a gesture must not move any of those regions.
    stamp = ['--status', '21:40 24h wifi=off batt=82 date=2026-12-29',
             '--saver-south', '--saver-day', '2026-12-29', '--saver-at', '3200']
    def clock(device, name, *args):
        path = tmp / (device + '-' + name + '.png')
        subprocess.run([str(binary), '--shot', str(path), '--device', device, '--theme', 'dark',
                        '--screen', 'systems', '--phase', '3200', *stamp, *args], env=env, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return path
    for device in ('pixel2', 'brick'):
        saver = clock(device, 'saver', '--saver', 'clock', '21:40')
        silent = clock(device, 'silent', '--menu-lock', '0')
        music = clock(device, 'music', '--nowplaying', '0', '0', '83', '--locked-press')
        held = clock(device, 'held', '--nowplaying', '0', '0', '83', '--locked-music')
        for path in (silent, music, held):
            check(apart(saver, path, (0, 0, 1, .41)) == 0, path.stem + ': same date and native clock as the saver')
            check(apart(saver, path, (0, .72, 1, 1)) == 0, path.stem + ': no footer over the landscape')
        check(apart(saver, music, (.15, .42, .85, .49)) > .02, 'music line below the clock')
        check(apart(music, held, (.2, .5, .8, .65)) > .01, 'ring and key faces respond to the hold')
        check(apart(music, held, (0, 0, 1, .49)) == 0, 'the hold leaves the date, clock and title in place')
    plain = snap('playing', '--video', 'hidden')
    dim = snap('dim', '--video', 'hidden', '--locked-idle')
    hint = snap('reminder', '--video', 'hidden', '--locked-press')
    w, h, base = ls.png_pixels(plain)
    _, _, under = ls.png_pixels(dim)
    _, _, overlay = ls.png_pixels(hint)
    # Sample the white and black bars, clear of both the letterbox and the hint.
    y = h // 2
    white, black = w // 16, w * 15 // 16
    check(0 < under[y][white][0] < base[y][white][0] and under[y][white][0] > under[y][black][0],
          'the lock dims the video without hiding it')
    check(under[y] == overlay[y] and apart(dim, hint, (0.1, 0, 0.9, 0.4)) > 0.05,
          'the reminder is above the video centre and leaves its picture visible')
    check(apart(dim, hint, (0, 0.6, 1, 1)) == 0, 'the reminder leaves room for subtitles')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--binary', default=str(BINARY), help='the launcher to walk (build-native/zyperos)')
    args = ap.parse_args()
    binary = Path(args.binary)
    if not binary.is_file():
        print(f'check-lockground: {binary} missing (make native)')
        return 1
    desk = module('desk', ROOT / 'tools/desk')
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-lockground-'))
    try:
        pictures(binary, desk, tmp)
        home(binary, desk, tmp)
        now_playing(binary, desk, tmp)
        album_lock(binary, desk, tmp)
        video(binary, desk, tmp)
    finally:
        if not fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f'check-lockground: {len(fails)} failed (logs and shots in {tmp})')
        return 1
    print('ok: lock landscape, song changes, video dimming, reminders and blocked controls')
    return 0


if __name__ == '__main__':
    sys.exit(main())

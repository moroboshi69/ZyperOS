#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-mp4file: the albums straight in Music/ filed under their artists
(src/shelfbuild.c, file_album) with one of them in MP4's queue, on the real
launcher in desk mode's dummy window against check-mp4quit's stand-in daemon.

The card has three albums and no artist folder. A song of the first plays, is
paused, and MP4 is left by Quit: the queue still has its songs, whose paths a
move would break. Only then does the daemon say who each album is by:
  - the other two are filed;
  - the shelf is read again with them where they are now (the albums still
    straight in Music/ are asked about afresh after a scan, so the first one
    is asked about again);
  - and it is asked about no more than that. Asked again at each answer, the
    daemon read its songs' headers without a pause for as long as the queue
    had it, and no album after it was filed.
Then a song of another album plays, so the queue is another: the first album
is filed too, by the answer it had, the daemon not asked again, and the song
plays on.

Every wait is for an event, with a ceiling (deskwalk.py's): a screen by the
desk's `state`, a file on the card, a line the daemon was sent.
build-native/zyperos must be built (make native)."""
import importlib.machinery
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / 'build-native/zyperos'
ARTIST = 'The Stand-ins'
ALBUMS = ('First Light', 'Night Drive', 'Quiet Hours')
# The asks one album may take: the first, one lost to the wait for a song (the
# launcher asks again after five seconds), and one after each scan
ASKS = 3
fails = []


def check(ok, what):
    print(f'  {"ok  " if ok else "FAIL"} {what}')
    if not ok:
        fails.append(what)
    return ok


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(mod)
    return mod


walk = module('deskwalk', ROOT / 'tools/deskwalk.py')
mq = module('mp4quit_check', ROOT / 'tools/mp4quit-check.py')


class Daemon(mq.Daemon):
    """...which says who a folder is by, once `tells`"""

    def __init__(self, *a):
        self.tells, self.asked, self.all_filed = False, [], lambda: False
        super().__init__(*a)

    def answer(self, d):
        self.send(f'ARTIST\tdir={d}\tname={ARTIST}')

    def command(self, line):
        if line.split('\t')[0] != 'ARTIST':
            super().command(line)
            return
        with self.lock:
            d = line.split('dir=', 1)[1]
            self.asked.append((d, self.all_filed()))
            if self.tells:
                self.answer(d)

    def tell(self):
        with self.lock:
            last, self.asked, self.tells = self.asked[-1:], [], True
            for d, _ in last:
                self.answer(d)


def main():
    if not BINARY.is_file():
        print('check-mp4file: build-native/zyperos missing (make native)')
        return 1
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-mp4file-'))
    short = Path(tempfile.gettempdir())
    card, flags, logp = tmp / 'card', tmp / 'flags', tmp / 'log'
    msock, dsock = (short / f'zyf-{k}-{os.getpid()}.sock' for k in 'md')
    cdir = short / f'zyf-c-{os.getpid()}'
    cdir.mkdir(mode=0o700, exist_ok=True)
    flags.mkdir()
    rs.media_card(card)
    desk.card_sounds(card)
    music = card / 'Music'
    shutil.rmtree(music)
    for al in ALBUMS:
        (music / al).mkdir(parents=True)
        for t in ('01 First Light.mp3', '02 Open Road.mp3', '03 Home Again.mp3'):
            (music / al / t).touch()
    mq.no_song_popup(card)
    subprocess.run([str(BINARY), '--set', 'tour.done=1'], env=desk.card_env(card, None), check=True,
                   stdout=subprocess.DEVNULL)
    daemon = Daemon(str(msock), str(music / 'none.mp3'))
    daemon.state = 'stopped'
    env = desk.card_env(card, None)
    env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
               ZYPEROS_DESK_SOCK=str(dsock), ZYPEROS_FLAG_DIR=str(flags), ZYPEROS_CTL_DIR=str(cdir),
               ZYPEROS_MP4_SOCKET=str(msock), ZYPEROS_EQ_FILE=str(tmp / 'eq'))
    env.pop('ZYPEROS_HEADLESS', None)

    def drawn(text):
        return text in walk.drawn_lines(logp.read_text(errors='replace'))

    def at():
        st = walk.ask(dsock, 'state')
        return st.get('screen') or '', st.get('cursor'), st.get('focus') or ''

    def to(k, there, what):
        """`k`, and the screen or the row it goes to"""
        walk.tap(dsock, k)
        return check(walk.until(there), f'{k.upper()}: {what} ({at()})')

    def play(album):
        """From the home: MP4's Library, Albums (its third row), `album`
        (the card in front with None), its first song. The album played, or
        None"""
        n = len(daemon.plays())
        ok = to('select', lambda: at()[0] == 'MP4 / Library', 'the Library')
        for row in (1, 2):
            ok = ok and to('down', lambda: at()[1] == row, 'the next row')
        ok = ok and to('a', lambda: at()[0] == 'mp4', "Albums, MP4's shelf")
        for _ in range(8):
            if not ok or album is None or at()[2] == album:
                break
            was = at()[1]
            ok = to('right', lambda: at()[1] != was, 'the next card')
        name = at()[2] if ok else None
        ok = ok and check(album in (None, name), f'{name} in front')
        ok = ok and to('a', lambda: at()[0].endswith(f'/ {name}'), "the album's page")
        return name if ok and to('a', lambda: len(daemon.plays()) > n, 'a song plays') else None

    def home():
        """MENU and X, Quit's key: the home again"""
        return (to('menu', lambda: at()[0] == 'MP4', "MP4's menu") and
                to('x', lambda: at()[0] == 'systems', 'the home'))

    def filed(al):
        return (music / ARTIST / al).is_dir() and not (music / al).exists()

    p = None
    try:
        with open(logp, 'w') as out:
            p = subprocess.Popen([str(BINARY), '--device', 'pixel2'], env=env, stdout=out, stderr=subprocess.STDOUT)
        ok = check(walk.until(lambda: dsock.exists() and at()[0] == 'systems'), 'the home drawn')
        first = play(None) if ok else None
        # The first the launcher asks about, so the others wait behind it
        ok = first is not None and check(first == ALBUMS[0], f'{first}: the first album straight in Music/')
        ok = ok and check(walk.until(lambda: drawn('Pause')), 'Now Playing drawn')
        if ok:
            others = ALBUMS[1:]
            here = str(music / first)
            daemon.all_filed = lambda: all(filed(al) for al in others)
            ok = to('a', lambda: any(g.startswith('PAUSE') for g in daemon.got), 'it is paused') and home()
        if ok:
            daemon.tell()
            ok = check(walk.until(daemon.all_filed), f'{" and ".join(others)} filed, {first} in the queue')
            ok &= check(walk.until(lambda: (here, True) in daemon.asked), 'the shelf read again with them moved')
            n = sum(d == here for d, _ in daemon.asked)
            ok &= check(n <= ASKS, f'{first} asked about {n} times, {ASKS} at the most')
            ok &= check((music / first).is_dir(), f'{first} where the queue has it')
        if ok:
            # Its last answer in: what files it now is the queue
            n = len(daemon.asked)
            ok = play(others[0]) is not None
            song = daemon.plays()[-1] if ok else ''
            ok = ok and check(f'/{ARTIST}/{others[0]}/' in song, f'...from where it is now ({song})')
            ok = ok and check((music / first).is_dir(), f'{first} not moved under MP4') and home()
        if ok:
            check(walk.until(lambda: filed(first)), f'the queue another: {first} filed too')
            check(not any(d == here for d, _ in daemon.asked[n:]), '...by the answer it had')
            check(daemon.state == 'playing' and Path(song).exists(), f'{others[0]} plays on')
    except (OSError, ValueError) as e:
        check(False, f'the launcher answered its socket ({e})')
    finally:
        if p and p.poll() is None:
            p.kill()
            p.wait()
        daemon.close()
        if dsock.exists():
            dsock.unlink()
        shutil.rmtree(cdir, ignore_errors=True)
        if not fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f'check-mp4file: {len(fails)} failed (log and card in {tmp})')
        return 1
    print('ok: an album in the queue holds up no other, and is filed once the queue is another')
    return 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A new card's home starts on Add your games after the tutorial.

    make check-starter-home

DESIGN.md 11.97. The real host launcher in desk mode's dummy window, on a
card of three consoles, played with keys; where the home's cursor is comes
from desk's `state`:

- free games alone, the tutorial not seen: START skips it, and the home is on
  Add your games, its last card; Right goes round to the first console;
- on its page, MENU and SELECT open the home's menu and MP4, and B on them
  comes back to the page: MP4's shelf, drawn over the page, on a card with a
  film alone, and MP4's Library on one with a song;
- the next start is on a console, as the tutorial is done;
- with a game of the player's own there is no such card, and the home starts
  on the first console.
"""
import importlib.util
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BIN = Path(os.environ.get('ZYPEROS_BIN', ROOT / 'build-native/zyperos'))
_spec = importlib.util.spec_from_file_location('homekeys', ROOT / 'tools/homekeys-check.py')
H = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(H)
ask, tap, until, settle = H.ask, H.tap, H.until, H.settle
fails = []


def check(ok, what):
    print(('  ok   ' if ok else '  FAIL ') + what)
    if not ok:
        fails.append(what)


def card(base, own):
    env = H.card(base, 3)
    for f in (base / 'Roms').rglob('Example.*'):
        f.unlink()
    rows = [line.split('|') for line in (base / 'ZyperOS/systems.cfg').read_text().splitlines()]
    lines = []
    for f in rows:
        name = 'Free.' + f[7].split(',')[0]
        (base / 'Roms' / f[2] / name).write_bytes(b'\0' * 4096)
        lines.append(f'game|{f[2]}|{name}|4096|{"0" * 64}|Somebody|MIT|https://example.com\n')
    (base / 'shared/starter.txt').write_text(''.join(lines))
    if own:
        f = rows[1]
        (base / 'Roms' / f[2] / ('Mine.' + f[7].split(',')[0])).write_bytes(b'\0' * 8192)
    subprocess.run([str(BIN), '--set', 'tour.done=0'], env=env, check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    (base / 'flags').mkdir()
    env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
               ZYPEROS_FLAG_DIR=str(base / 'flags'), ZYPEROS_CTL_DIR=str(base / 'ctl'),
               ZYPEROS_MP4_SOCKET=str(base / 'mp4.sock'))
    env.pop('ZYPEROS_HEADLESS', None)
    return env, rows


def media(base, name):
    (base / name).parent.mkdir(parents=True, exist_ok=True)
    (base / name).write_bytes(b'\0' * 32)


def page(sock, key, what, shown):
    """Add your games' page is up: `key` opens `what`, drawn in front (desk's
    `state` has what the last frame drew), and B comes back to the page, where
    Right moves nothing"""
    def screen():
        return ask(sock, 'state').get('screen')

    at = until(screen, lambda s: s == 'add')
    tap(sock, key)
    settle(sock)
    seen = until(screen, shown)
    check(at == 'add' and shown(seen), f'{key.upper()} opens {what} over the page ({at}, then {seen!r})')
    settle(sock)
    for k in ('b', 'right'):
        tap(sock, k)
        settle(sock)
    st = ask(sock, 'state')
    check((st.get('screen'), st.get('focus')) == ('add', 'ADD'),
          f'B comes back to the page ({st.get("screen")}, {st.get("focus")})')


def start(base, env, tour, song=False):
    """The home's focus as the launcher comes to it, and after Right"""
    sock = Path(tempfile.gettempdir()) / f'zyperos-sthome-{os.getpid()}.sock'
    log = base / 'log'
    with open(log, 'w') as f:
        p = subprocess.Popen([str(BIN), '--device', 'pixel2'], env=env | {'ZYPEROS_DESK_SOCK': str(sock)},
                             stdout=f, stderr=subprocess.STDOUT)
    try:
        until(lambda: sock.exists() or p.poll() is not None, bool, 20)
        until(lambda: 'tour: the ' in log.read_text() or not tour, bool, 20)
        check(('tour: the ' in log.read_text()) == tour, 'the tutorial comes first' if tour else 'no tutorial')
        if tour:
            settle(sock)
            tap(sock, 'start')
        state = until(lambda: ask(sock, 'state'), lambda s: s.get('screen') == 'systems', 20)
        settle(sock)
        first = state.get('focus')
        if first == 'ADD':
            tap(sock, 'a')
            settle(sock)
            page(sock, 'menu', 'the menu', lambda s: s not in ('add', 'mp4', 'systems'))
            page(sock, 'select', "MP4's shelf", lambda s: s == 'mp4')
            tap(sock, 'b')
            settle(sock)
        tap(sock, 'right')
        settle(sock)
        right = ask(sock, 'state').get('focus')
        if song:
            for k in ('left', 'left', 'a'):   # back over the first console, round to the last card
                tap(sock, k)
                settle(sock)
            page(sock, 'select', "MP4's Library", lambda s: s not in ('add', 'mp4', 'systems'))
        return first, right
    finally:
        try:
            ask(sock, 'quit')
            p.wait(timeout=10)
        except Exception:
            p.kill()
            p.wait()
        sock.unlink(missing_ok=True)


def main():
    if not BIN.exists():
        print(f'check-starter-home: no {BIN} (make native)')
        return 1
    with tempfile.TemporaryDirectory(prefix='zyperos-sthome-') as d:
        print('free games alone, after the tutorial:')
        env, rows = card(Path(d) / 'new', False)
        media(Path(d) / 'new', 'Videos/A Film.mp4')
        first, right = start(Path(d) / 'new', env, True)
        check(first == 'ADD', f'the home is on Add your games ({first})')
        check(right == rows[0][4], f'Right goes round to the first console ({right})')
        print('the next start:')
        media(Path(d) / 'new', 'Music/Somebody/An Album/01 A Song.mp3')
        first, _ = start(Path(d) / 'new', env, False, song=True)
        check(first == rows[0][4], f'on the first console ({first})')
        print('with a game of the player\'s own, after the tutorial:')
        env, rows = card(Path(d) / 'own', True)
        first, _ = start(Path(d) / 'own', env, True)
        check(first == rows[0][4], f'on the first console ({first})')
    print(f'check-starter-home: {len(fails)} FAILED' if fails else 'check-starter-home: ok')
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())

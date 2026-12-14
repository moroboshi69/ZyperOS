#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-dcm3u: a multi-disc Dreamcast game on the standalone Flycast.

The Dreamcast shelf takes .m3u (config/systems.cfg): flycast2021 opens one
and changes discs from the in-game menu, and Flycast 2.7, a program run
through a script, opens none, so the launcher hands it the .m3u's first disc
(src/launch_screen.c, m3u_first_disc). On the real host launcher
(build-native/zyperos) with the shelf's Core on Flycast's script, a game laid
out as Beehive and ZyperOS Installer lay one out (the .m3u on the shelf, its
discs in a hidden folder beside it):

- A on the .m3u writes the request with its first disc as the game, the
  "#" lines and a "|label" left out;
- an .m3u that names no disc, or another .m3u, writes no request."""
import os
import sqlite3
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BIN = Path(os.environ.get('ZYPEROS_BIN', ROOT / 'build-native/zyperos'))
FLYCAST = 'Emulators/Flycast/Flycast.sh'
fails = []


def check(ok, what):
    print(f'  {"ok  " if ok else "FAIL"} {what}')
    if not ok:
        fails.append(what)


def put(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    if isinstance(data, bytes):
        path.write_bytes(data)
    else:
        path.write_text(data)


def make_card(base):
    root = base / 'ZyperOS'
    for d in (root, base / 'Roms/Dreamcast', base / 'userdata', base / 'shared'):
        d.mkdir(parents=True)
    rows = [l for l in (ROOT / 'config/systems.cfg').read_text().splitlines()
            if l.startswith('sys|Dreamcast|') or l.startswith('firmware|') or l.startswith('brings|')]
    (root / 'systems.cfg').write_text('\n'.join(rows) + '\n')
    (root / 'system-icons').symlink_to(ROOT / 'res/system-icons', target_is_directory=True)
    script = base / FLYCAST
    put(script, '#!/bin/sh\n')
    script.chmod(0o755)
    put(base / 'Bios/dc/dc_boot.bin', bytes(2097152))
    flags = base / 'flags'
    flags.mkdir()
    env = os.environ | {'ZYPEROS_HEADLESS': '1', 'SDL_VIDEODRIVER': 'dummy', 'SDL_AUDIODRIVER': 'dummy',
                        'SDL_RENDER_DRIVER': 'software', 'ZYPEROS_ROOT': str(root),
                        'ZYPEROS_CARD': str(base), 'ZYPEROS_ROMS': str(base / 'Roms'),
                        'ZYPEROS_USERDATA': str(base / 'userdata'), 'ZYPEROS_SHARED': str(base / 'shared'),
                        'ZYPEROS_WEB': str(base), 'ZYPEROS_FONT': str(ROOT / 'res/fonts/menu.ttf'),
                        'ZYPEROS_FLAG_DIR': str(flags), 'ZYPEROS_CTL_DIR': str(base / 'ctl')}
    for k in ('ZYPEROS_AUTOLAUNCH', 'ZYPEROS_DESK_SOCK', 'ZYPEROS_DESK_FORCE'):
        env.pop(k, None)
    run(env, '--set', 'tour.done=1')
    # The shelf's Core row on Flycast's script, as the row keeps it in the
    # device database (src/main.c, core_step); --set takes no per-shelf key
    db = sqlite3.connect(base / 'userdata/zyperos.db')
    try:
        with db:
            db.execute('INSERT OR REPLACE INTO settings(key, value) VALUES (?, ?)', ('core.DC', f'run:{FLYCAST}'))
    finally:
        db.close()
    return env, flags


def run(env, *args, extra=None):
    r = subprocess.run([str(BIN), *args], env=env | (extra or {}), cwd=ROOT, capture_output=True, text=True,
                       timeout=90)
    assert r.returncode == 0, (args, r.stderr[-1500:])
    return r.stderr


def request(env, flags, game):
    req = flags / 'zyperos_port'
    req.unlink(missing_ok=True)
    log = run(env, extra={'ZYPEROS_AUTOLAUNCH': f'DC\t{game}'})
    return (req.read_text().rstrip('\n').split('\t') if req.exists() else None), log


def main():
    if not BIN.exists():
        print(f'check-dcm3u: no {BIN}: make native first')
        return 1
    with tempfile.TemporaryDirectory(prefix='dcm3u-check.') as t:
        base = Path(t) / 'card'
        env, flags = make_card(base)
        dc = base / 'Roms/Dreamcast'
        for n in (1, 2):
            put(dc / '.Shenmue' / f'Shenmue (Disc {n}).chd', b'disc')
        put(dc / 'Shenmue.m3u', '#EXTM3U\n\n.Shenmue/Shenmue (Disc 1).chd|Disc 1\r\n'
                                '.Shenmue/Shenmue (Disc 2).chd|Disc 2\r\n')
        put(dc / 'Empty.m3u', '# nothing but a comment\n')
        put(dc / 'Loop.m3u', 'Shenmue.m3u\n')

        print('the standalone Flycast and an .m3u:')
        got, log = request(env, flags, 'Shenmue.m3u')
        check(got is not None and got[0] == str(base / FLYCAST),
              f'the request names Flycast\'s script ({got})')
        check(got is not None and len(got) > 1 and got[1] == str(dc / '.Shenmue/Shenmue (Disc 1).chd'),
              f'with the first disc as the game, its label and comment left out ({got})')
        for name in ('Empty.m3u', 'Loop.m3u'):
            got, log = request(env, flags, name)
            check(got is None and 'names no disc' in log, f'{name}: no request, and why')
    if fails:
        print(f'check-dcm3u: {len(fails)} failed')
        return 1
    print('check-dcm3u: all passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())

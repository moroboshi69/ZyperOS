#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A game starts on a core that opens it.

    make check-core-takes

A shelf with more than one core can have a core that opens fewer kinds of
file than the shelf lists: the standalone Flycast, the Dreamcast's second
core, opens no .m3u, which flycast2021 does, and Beetle PCE Fast, the PC
Engine's first, has no SuperGrafx, which Beetle SuperGrafx has, and
neither opens a Beehive pack (.hive), which Beetle SuperGrafx Beehive, the
third, does; the stock cores of the SNES, the Genesis and the Sega CD open no
pack either; and the Saturn's YabaSanshiro opens no .m3u, which YabaSanshiro
Beehive does (their takes lines in config/systems.cfg). A game whose kind the
core chosen for it does not take, the shelf's choice or its own, starts on the
first of the shelf's cores that takes it (src/main.c, core_game_get); a zipped game's kind is its game's, the
zip's largest file, as Diatom stages it, and a kind the shelf does not list
leaves it on the core chosen.

First the rows themselves, for every shelf: one that lists .hive has a Beehive
fork that opens it, and each of its other cores a takes line without it. A
core with no line opens everything as far as the launcher knows, so a core
added to the shelf without one would be given the packs, by itself when it
stands before the fork, and refuse them. And no shelf has more takes lines
than src/config.h's CFG_TAKES: the launcher drops the ones after.

The real host launcher, a card with the Dreamcast's, the PC Engine's, the
Saturn's, the SNES's, the Genesis's and the Sega CD's rows from config/systems.cfg and one test shelf of two stand-in cores,
and a stand-in Diatom that writes what it was given (it answers nothing): each
game started by ZYPEROS_AUTOLAUNCH, and the core read from the launcher's own
"launch: <folder>/<file> on <core>" line.

- Dreamcast, the shelf on flycast2021: the .cdi and the .m3u on flycast2021.
- The shelf on the standalone Flycast: the .cdi on it, the .m3u on
  flycast2021, whose discs the .m3u names stay off the shelf.
- The .m3u set to the standalone Flycast for itself: still flycast2021; the
  .cdi set so for itself, with the shelf on flycast2021: the standalone.
- PC Engine, the shelf on Beetle PCE Fast: a .pce and a zip of one on it,
  a SuperGrafx .sgx and a zip of one on Beetle SuperGrafx; the shelf on
  Beetle SuperGrafx: the .pce on it too. A .hive on Beetle SuperGrafx
  Beehive with the shelf on either.
- Saturn, the shelf on YabaSanshiro: a .chd on it, the .m3u on YabaSanshiro
  Beehive.
- The SNES, the Genesis and the Sega CD, the shelf on each of its stock cores:
  a .hive on the shelf's Beehive core, the shelf's own games on the core it is
  set to, and a zip whose game has a kind the shelf does not list (.swc, .rom)
  on that core too.
- The test shelf: a .one on the core that takes it, a zip of a .two on the
  other, as the plain .two, and a zip of a .one on the shelf's.
"""
import os
import re
import shutil
import sqlite3
import subprocess
import zipfile
from contextlib import closing
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build-native/core-takes'
BIN = Path(os.environ.get('ZYPEROS_BIN', ROOT / 'build-native/zyperos'))
FLYCAST = 'run:Emulators/Flycast/Flycast.sh'
DIATOM = '#!/bin/sh\nprintf "%s\\n" "$@" -- >> "$(dirname "$0")/diatom-args.txt"\nexit 0\n'
# A shelf of the check's own: two cores, the first opening .one alone
TEST = ['sys|Takes Test|Takes Test|takes_one,takes_two|TKS|TKS.png|808080|one,two,zip',
        'takes|TKS|takes_one|one']
# The rows of config/systems.cfg the card has
SHELVES = ('DC', 'PCE', 'SATURN', 'SFC', 'MD', 'SEGACD')
fails = []


def check(name, ok, got=None):
    print(('  ok   ' if ok else '  FAIL ') + name + ('' if ok else f'\n         got  {got}'))
    if not ok:
        fails.append(name)


def row_faults(text, most):
    """What is wrong with the takes lines of a systems.cfg, in words"""
    rows = [[f.strip() for f in ln.split('|')] for ln in text.splitlines() if ln[:1] not in ('', '#')]
    names = lambda s: [n.strip() for n in s.split(',')]
    takes = [(r[1], r[2], names(r[3])) for r in rows if r[0] == 'takes']
    faults = []
    for r in rows:
        if r[0] != 'sys':
            continue
        tag, cores, kinds = r[4], names(r[3]), names(r[7])
        lines = [(core, exts) for t, core, exts in takes if t == tag]
        if len(lines) > most:
            faults.append(f'{tag}: {len(lines)} takes lines, the launcher keeps {most}')
        if 'hive' not in kinds:
            continue
        opens = {core for core in cores if all('hive' in exts for c, exts in lines if c == core)}
        if not any(core.endswith('_beehive') for core in opens):
            faults.append(f'{tag}: no Beehive core opens its .hive')
        for core in cores:
            if core in opens and not core.endswith('_beehive'):
                faults.append(f'{tag}: {core} opens no .hive and needs a line: '
                              f'takes|{tag}|{core}|<its kinds, without hive>')
    return faults


def zipped(path, inner, size):
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr(inner, b'\0' * size)
        z.writestr('readme.txt', b'a smaller file beside the game')


def card():
    if OUT.exists():
        shutil.rmtree(OUT)
    for d in ('root/cores', 'Roms', 'userdata', 'shared', 'flags', 'Bios/dc',
              'Emulators/Flycast'):
        (OUT / d).mkdir(parents=True)
    rows = []
    for line in (ROOT / 'config/systems.cfg').read_text().splitlines():
        f = line.split('|')
        if (line.startswith('sys|') and f[4] in SHELVES) or \
           (not line.startswith('sys|') and len(f) >= 3 and
            f[1] in SHELVES + ('dc/dc_boot.bin',)):
            rows.append(line)
    rows += TEST
    (OUT / 'root/systems.cfg').write_text('\n'.join(rows) + '\n')
    (OUT / 'root/system-icons').symlink_to(ROOT / 'design/systems/system-icons', target_is_directory=True)
    (OUT / 'root/diatom').write_text(DIATOM)
    (OUT / 'root/diatom').chmod(0o755)
    for core in ('flycast2021', 'mednafen_pce_fast', 'mednafen_supergrafx', 'mednafen_supergrafx_beehive',
                 'yabasanshiro', 'yabasanshiro_beehive', 'snes9x2010', 'snes9x', 'snes9x_beehive',
                 'genesis_plus_gx', 'genesis_plus_gx_beehive', 'picodrive', 'takes_one', 'takes_two'):
        (OUT / f'root/cores/{core}_libretro.so').write_bytes(b'\0' * 64)
    (OUT / 'Emulators/Flycast/Flycast.sh').write_text('#!/bin/sh\nexit 0\n')
    (OUT / 'Emulators/Flycast/Flycast.sh').chmod(0o755)
    (OUT / 'Bios/dc/dc_boot.bin').write_bytes(b'\0' * 2097152)
    dc = OUT / 'Roms/Dreamcast'
    dc.mkdir()
    (dc / 'Crazy Taxi 2 (USA).cdi').write_bytes(b'\0' * 65536)
    for n in (1, 2):
        (dc / f'Skies of Arcadia (USA) (Disc {n}).cdi').write_bytes(b'\0' * 65536)
    (dc / 'Skies of Arcadia (USA).m3u').write_text(
        'Skies of Arcadia (USA) (Disc 1).cdi\nSkies of Arcadia (USA) (Disc 2).cdi\n')
    pce = OUT / 'Roms/TurboGrafx-16'
    pce.mkdir()
    (pce / "Bonk's Adventure (USA).pce").write_bytes(b'\0' * 4096)
    (pce / 'Daimakaimura (Japan) (En).sgx').write_bytes(b'\0' * 4096)
    zipped(pce / '1941 - Counter Attack (Japan).zip', '1941 - Counter Attack (Japan).sgx', 4096)
    zipped(pce / 'Bonk zipped.zip', "Bonk's Revenge (USA).pce", 4096)
    (pce / 'Gate of Thunder (USA).hive').write_bytes(b'\0' * 4096)
    (OUT / 'Bios/saturn_bios.bin').write_bytes(b'\0' * 524288)
    sat = OUT / 'Roms/Saturn'
    sat.mkdir()
    (sat / 'Nights into Dreams (USA).chd').write_bytes(b'\0' * 65536)
    for n in (1, 2):
        (sat / f'Panzer Dragoon Saga (USA) (Disc {n}).chd').write_bytes(b'\0' * 65536)
    (sat / 'Panzer Dragoon Saga (USA).m3u').write_text(
        'Panzer Dragoon Saga (USA) (Disc 1).chd\nPanzer Dragoon Saga (USA) (Disc 2).chd\n')
    (OUT / 'Bios/bios_CD_U.bin').write_bytes(b'\0' * 131072)
    for folder, game, inner in (('SNES', 'F-Zero (USA).sfc', 'Super Metroid (USA).swc'),
                                ('Genesis', 'Ristar (USA).md', 'Vectorman (USA).rom'),
                                ('Sega CD', 'Sonic CD (USA).chd', None)):
        d = OUT / 'Roms' / folder
        d.mkdir()
        (d / game).write_bytes(b'\0' * 65536)
        (d / 'A Pack (USA).hive').write_bytes(b'\0' * 4096)
        if inner:
            zipped(d / 'Zipped Game (USA).zip', game, 4096)
            zipped(d / 'Zipped Other (USA).zip', inner, 4096)
    tk = OUT / 'Roms/Takes Test'
    tk.mkdir()
    (tk / 'Plain One.one').write_bytes(b'\0' * 4096)
    (tk / 'Plain Two.two').write_bytes(b'\0' * 4096)
    zipped(tk / 'Zipped Two.zip', 'Zipped Two.two', 4096)
    zipped(tk / 'Zipped One.zip', 'Zipped One.one', 4096)
    env = os.environ | {'ZYPEROS_HEADLESS': '1', 'SDL_VIDEODRIVER': 'dummy',
                        'SDL_RENDER_DRIVER': 'software', 'ZYPEROS_ROOT': str(OUT / 'root'),
                        'ZYPEROS_CARD': str(OUT), 'ZYPEROS_ROMS': str(OUT / 'Roms'),
                        'ZYPEROS_USERDATA': str(OUT / 'userdata'), 'ZYPEROS_SHARED': str(OUT / 'shared'),
                        'ZYPEROS_WEB': str(OUT), 'ZYPEROS_FONT': str(ROOT / 'design/fonts/menu.ttf'),
                        'ZYPEROS_DIATOM_SOCKET': str(OUT / 'none.sock'),
                        # Its own: each start here ends the Diatom that file
                        # names, and /tmp/diatom.pid may name another check's
                        'ZYPEROS_DIATOM_PIDFILE': str(OUT / 'diatom.pid'),
                        'ZYPEROS_FLAG_DIR': str(OUT / 'flags')}
    env.pop('ZYPEROS_AUTOLAUNCH', None)
    return env


def setting(key, value):
    """The device database's setting `key`, as the launcher keeps a choice;
    None takes it away"""
    with closing(sqlite3.connect(OUT / 'userdata/zyperos.db')) as d, d:
        d.execute('CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY NOT NULL, value TEXT NOT NULL)')
        if value is None:
            d.execute('DELETE FROM settings WHERE key=?', (key,))
        else:
            d.execute('INSERT OR REPLACE INTO settings(key, value) VALUES(?, ?)', (key, value))


def start(env, tag, file, folder):
    """ZYPEROS_AUTOLAUNCH on `file`: the core the launcher started it on, by
    its launch line, or None, and the log"""
    r = subprocess.run([str(BIN)], env=env | {'ZYPEROS_AUTOLAUNCH': f'{tag}\t{file}'},
                       cwd=ROOT, capture_output=True, text=True, timeout=60)
    head = f'launch: {folder}/{file} on '
    cores = [ln[len(head):] for ln in r.stderr.splitlines() if ln.startswith(head)]
    return (cores[0] if len(cores) == 1 else None), r.stderr


def on(env, tag, folder, file, want, what):
    got, log = start(env, tag, file, folder)
    check(f'{what}: {file} on {want}', got == want, got if got else log[-600:])


CFG = (ROOT / 'config/systems.cfg').read_text()
MOST = int(re.search(r'^#define CFG_TAKES (\d+)', (ROOT / 'src/config.h').read_text(), re.M)[1])
got = row_faults(CFG, MOST)
check('on every shelf with .hive each core but the Beehive one has a takes line without it', not got, got)
# The same rows with one thing wrong each, so the rule is seen to hold
SNES = 'snes9x2010,snes9x_beehive,snes9x|'
LINE = 'takes|SFC|snes9x|sfc,smc\n'
for what, bad, says in (
        ('a core added to the SNES with no line', CFG.replace(SNES, 'new_core,' + SNES), 'SFC: new_core opens no .hive'),
        ('a stock core whose line lists .hive', CFG.replace(LINE, LINE.replace('smc', 'smc,hive')), 'SFC: snes9x opens no .hive'),
        ('a shelf whose Beehive core is gone', CFG.replace(SNES, 'snes9x2010,snes9x|'), 'SFC: no Beehive core'),
        ('a line more than the launcher keeps', CFG + ''.join(f'takes|SFC|more{n}|sfc\n' for n in range(MOST)),
         f'SFC: {MOST + 2} takes lines')):
    got = row_faults(bad, MOST)
    check(f'{what} is found', bad != CFG and len(got) == 1 and got[0].startswith(says), got)

if not BIN.exists():
    print(f'check-core-takes: no {BIN} (make native)')
    raise SystemExit(1)
env = card()
cdi, m3u = 'Crazy Taxi 2 (USA).cdi', 'Skies of Arcadia (USA).m3u'

on(env, 'DC', 'Dreamcast', cdi, 'flycast2021', 'the shelf on flycast2021')
on(env, 'DC', 'Dreamcast', m3u, 'flycast2021', 'the shelf on flycast2021')
got, log = start(env, 'DC', 'Skies of Arcadia (USA) (Disc 1).cdi', 'Dreamcast')
check('a disc the .m3u names is not on the shelf', got is None and 'no DC / Skies' in log, got)

setting('core.DC', FLYCAST)
on(env, 'DC', 'Dreamcast', cdi, FLYCAST, 'the shelf on the standalone Flycast')
on(env, 'DC', 'Dreamcast', m3u, 'flycast2021', 'the shelf on the standalone Flycast, which opens no .m3u')

setting('core.DC', None)
setting(f'core.DC.{m3u}', FLYCAST)
setting(f'core.DC.{cdi}', FLYCAST)
on(env, 'DC', 'Dreamcast', m3u, 'flycast2021', 'the .m3u set to the standalone Flycast for itself')
on(env, 'DC', 'Dreamcast', cdi, FLYCAST, 'the .cdi set to the standalone Flycast for itself')
setting(f'core.DC.{m3u}', None)
setting(f'core.DC.{cdi}', None)

PCE, SGX, HIVE = 'mednafen_pce_fast', 'mednafen_supergrafx', 'mednafen_supergrafx_beehive'
on(env, 'PCE', 'TurboGrafx-16', "Bonk's Adventure (USA).pce", PCE, 'the shelf on Beetle PCE Fast')
on(env, 'PCE', 'TurboGrafx-16', 'Bonk zipped.zip', PCE, 'the shelf on Beetle PCE Fast, a zipped .pce')
on(env, 'PCE', 'TurboGrafx-16', 'Daimakaimura (Japan) (En).sgx', SGX, 'a SuperGrafx game, which it does not play')
on(env, 'PCE', 'TurboGrafx-16', '1941 - Counter Attack (Japan).zip', SGX, 'a zipped SuperGrafx game, by its game')
on(env, 'PCE', 'TurboGrafx-16', 'Gate of Thunder (USA).hive', HIVE, 'a Beehive pack, which it does not play')
setting('core.PCE', SGX)
on(env, 'PCE', 'TurboGrafx-16', "Bonk's Adventure (USA).pce", SGX, 'the shelf on Beetle SuperGrafx')
on(env, 'PCE', 'TurboGrafx-16', 'Gate of Thunder (USA).hive', HIVE, 'a Beehive pack, which Beetle SuperGrafx does not play')
setting('core.PCE', None)

on(env, 'SATURN', 'Saturn', 'Nights into Dreams (USA).chd', 'yabasanshiro', 'the shelf on YabaSanshiro')
on(env, 'SATURN', 'Saturn', 'Panzer Dragoon Saga (USA).m3u', 'yabasanshiro_beehive',
   'a .m3u, which YabaSanshiro does not open')

for tag, folder, game, fork, stock in (
        ('SFC', 'SNES', 'F-Zero (USA).sfc', 'snes9x_beehive', ('snes9x2010', 'snes9x')),
        ('MD', 'Genesis', 'Ristar (USA).md', 'genesis_plus_gx_beehive', ('genesis_plus_gx', 'picodrive')),
        ('SEGACD', 'Sega CD', 'Sonic CD (USA).chd', 'genesis_plus_gx_beehive', ('picodrive',))):
    for core in stock:
        setting(f'core.{tag}', core)
        on(env, tag, folder, 'A Pack (USA).hive', fork, f'{folder} on {core}, a Beehive pack, which it does not play')
        on(env, tag, folder, game, core, f'{folder} on {core}')
        if tag != 'SEGACD':
            on(env, tag, folder, 'Zipped Game (USA).zip', core, f'{folder} on {core}, a zipped game')
            on(env, tag, folder, 'Zipped Other (USA).zip', core,
               f'{folder} on {core}, a zipped game of a kind the shelf does not list')
    setting(f'core.{tag}', None)

on(env, 'TKS', 'Takes Test', 'Plain One.one', 'takes_one', 'the test shelf on takes_one')
on(env, 'TKS', 'Takes Test', 'Plain Two.two', 'takes_two', 'a kind takes_one does not open')
on(env, 'TKS', 'Takes Test', 'Zipped Two.zip', 'takes_two', 'a zip of that kind, by its game')
on(env, 'TKS', 'Takes Test', 'Zipped One.zip', 'takes_one', 'a zip of the kind takes_one opens')
setting('core.TKS', 'takes_two')
on(env, 'TKS', 'Takes Test', 'Plain One.one', 'takes_two', 'the shelf on takes_two, which takes every kind')

if fails:
    print(f'check-core-takes: {len(fails)} FAILED')
    raise SystemExit(1)
print('check-core-takes: ok')

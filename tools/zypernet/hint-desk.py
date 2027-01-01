#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""One scratch card, real launcher and Diatom, seven systems with a test core.
Run after make native and make -C diatom check-multiplayer. No display or LAN.
"""
from contextlib import closing
import importlib.machinery
import importlib.util
import json
import os
from pathlib import Path
import shutil
import socket
import sqlite3
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / 'tools'))
loader = importlib.machinery.SourceFileLoader('desk', str(root / 'tools/desk'))
desk = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
loader.exec_module(desk)


def request(path, text):
    with socket.socket(socket.AF_UNIX) as s:
        s.settimeout(10)
        s.connect(str(path))
        s.sendall((text + '\n').encode())
        return s.makefile().readline().strip()


def wait(condition):
    end = time.monotonic() + 10
    while not condition():
        assert time.monotonic() < end, condition
        time.sleep(0.06)


def test(tmp):
    device = 'pixel2'
    desk.DESK, desk.CORES = tmp, tmp / 'cores'
    desk.CORES.mkdir()
    for name in ('mgba', 'dsperate', 'fceumm', 'snes9x2010', 'parallel_n64'):
        shutil.copyfile(root / 'diatom/build/desktop/multiplayer-stub.so', desk.CORES / f'{name}_libretro.so')
    card = tmp / device
    desk.make_card(card, device, False)
    roms = card / 'Roms'
    library = card / 'shared/.zyperos/library.db'
    fb = tmp / f'{device}.fb'
    # A previous install already showed both hints and opened the menu.
    with closing(sqlite3.connect(card / 'userdata/zyperos.db')) as dev, dev:
        dev.executemany("insert or replace into settings(key, value) values(?, '2')",
                        [('p2.hint',), ('p2.hint.NES',), ('p2.hint.GBA',)])
    # Only the older consoles get a player count. GBA and NDS must
    # rely on an event, including one in the first warmup frame.
    with closing(sqlite3.connect(library)) as lib, lib:
        for tag, suffix in (
            ('NES', 'nes'),
            ('SFC', 'sfc'),
            ('GB', 'gb'),
            ('GBC', 'gbc'),
            ('GBA', 'gba'),
            ('NDS', 'nds'),
            ('N64', 'z64'),
        ):
            (roms / tag).mkdir(exist_ok=True)
            file = 'Offer.' + suffix
            (roms / tag / file).write_bytes(dict(GBA=b'W', NDS=b'W').get(tag, b'-'))
            if tag not in ('GBA', 'NDS'):
                lib.execute("insert into games(folder,file,players) values(?,?,'1-2')", (tag, file))
        lib.execute("insert into games(folder,file,players) values('NES','Silent.nes','1')")
    for tag, ext in [('GBA', 'gba'), ('NDS', 'nds')]:
        (roms / tag / ('Later.' + ext)).write_bytes(b'L')
    (roms / 'GBA/Silent.gba').write_bytes(b'-')
    (roms / 'NES/Silent.nes').write_bytes(b'P')
    (roms / 'SFC/Fetch.sfc').write_bytes(b'-' * 0x7FC0 + b'FETCH                ')
    flags = tmp / 'flags'
    flags.mkdir()
    sock = desk.sock_path(device)
    ctl = desk.ctl_dir(device)
    ctl.mkdir(mode=0o700)
    env = desk.card_env(card, None)
    trigger = tmp / "request-link"
    env.update(
        STUBCORE_LINK_REQUEST=str(trigger),
        SDL_VIDEODRIVER='dummy',
        SDL_AUDIODRIVER='dummy',
        ZYPEROS_DESK_FORCE='1',
        ZYPEROS_DESK_SOCK=str(sock),
        ZYPEROS_FLAG_DIR=str(flags),
        ZYPEROS_CTL_DIR=str(ctl),
    )
    env.pop('ZYPEROS_HEADLESS', None)
    diatom = desk.start_diatom(SimpleNamespace(no_build=True, no_cores=True, device=device), card, env)
    assert diatom, 'Build Diatom and its multiplayer stub first'

    def cmd(line):
        result = json.loads(request(sock, line))
        assert result['ok'], (line, result)
        return result

    def on_menu(screen, focus=None):
        # While Diatom still draws, state retains the previous panel label.
        state = cmd('state')
        return not state['game'] and state['screen'] == screen and (focus is None or state['focus'] == focus)

    def cues():
        return cmd('state')['multiplayer_hints']

    def frame():
        # diatom_deskfb.frames counts visible frames across RUNs.
        if not fb.exists():
            return 0
        with fb.open('rb') as panel:
            return int.from_bytes(panel.read(32)[28:], 'little')

    def play(path, expected=True, act=False, dismiss=False, replace=False, late=False):
        before, start = cues(), frame()
        line = request(ctl / 'ctl.sock', f'open\tpath={roms/path}\tfresh=1')
        assert line.startswith('ok'), line
        wait(lambda: cmd('state').get('game'))
        if expected:
            wait(lambda: cues() > before)
            if late:
                # No second request exists yet. The toast must come from the
                # previous launch, even if a slow test driver missed frame 75.
                assert not trigger.exists()
        if late:
            wait(lambda: frame() - start >= 30)
            assert cues() == before + int(expected), 'no hint before first evidence'
            trigger.touch()
            emitted = frame()
            wait(lambda: frame() - emitted >= 30)
            trigger.unlink()
        elif not expected:
            wait(lambda: frame() - start >= 30)
        assert cues() == before + int(expected), (path, before, cues())
        if dismiss or replace:
            if dismiss:
                cmd('tap menu')
                wait(lambda: on_menu('Game', 'Multiplayer'))
                time.sleep(0.35)
                cmd('tap b')
                wait(lambda: cmd('state').get('game'))
            if replace:
                cmd('tap select+r1')
            time.sleep(0.55)
            cmd('tap menu')
            wait(lambda: on_menu('Game'))
            assert cmd('state')['focus'] == 'Continue', cmd('state')
            time.sleep(0.35)
            cmd('tap b')
            wait(lambda: cmd('state').get('game'))
        if act:
            cmd('tap menu')
            wait(lambda: on_menu('Game', 'Multiplayer'))
            # Wait for the Game tab to settle before opening its row.
            time.sleep(0.35)
            cmd('tap a')
            wait(lambda: on_menu('Multiplayer'))
            time.sleep(0.35)
            cmd('tap b')
            time.sleep(0.45)
            cmd('tap b')
            wait(lambda: cmd('state').get('game'))
            assert cues() == before + 1
        assert request(ctl / 'ctl.sock', 'quit').startswith('ok')
        wait(lambda: not cmd('state').get('game'))
        time.sleep(0.35)

    with open(tmp / 'launch.log', 'w') as log:
        launcher = subprocess.Popen(
            [root / 'build-native/zyperos', '--device', device], env=env, stdout=log, stderr=log
        )
        try:
            wait(lambda: sock.exists() and (ctl / 'ctl.sock').exists())
            wait(lambda: cmd('state')['screen'] == 'systems')
            play('NES/Silent.nes', False)
            play('GBA/Silent.gba', False)
            play('GBA/Offer.gba', act=True)
            play('GBA/Offer.gba')
            play('NDS/Offer.nds')
            play('N64/Offer.z64', act=True)
            play('SFC/Fetch.sfc')
            play('SFC/Offer.sfc')
            play('GB/Offer.gb')
            play('GBC/Offer.gbc')
            play('NES/Offer.nes', dismiss=True)
            play('NES/Offer.nes', replace=True)
            play('NES/Offer.nes', act=True)
            play('NES/Offer.nes')
            for tag, ext in [('GBA', 'gba'), ('NDS', 'nds')]:
                path = f'{tag}/Later.{ext}'
                play(path, False, late=True)
                play(path, late=True)
                game = roms / path
                stamp = game.stat()
                game.write_bytes(b'-')
                os.utime(game, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
                play(path, False)  # Different bytes at the same path, size and mtime.
            with closing(sqlite3.connect(library)) as lib:
                assert lib.execute("select count(*) from settings where key like 'mp.seen.v1.%'").fetchone()[0] == 4
                assert not lib.execute("select 1 from games where file like 'Later.%'").fetchone()
            cmd('quit')
            assert launcher.wait(timeout=10) == 0
        except BaseException:
            print((tmp / 'launch.log').read_text(errors='replace')[-1200:], file=sys.stderr)
            raise
        finally:
            for p in (launcher, diatom):
                if p.poll() is None:
                    p.terminate()
                p.wait(timeout=10)
    print('Multiplayer in desk: seven systems, silent starts, live signals, MENU, repeat launches, late signals, replaced files')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='zn-play-') as scratch:
        test(Path(scratch))

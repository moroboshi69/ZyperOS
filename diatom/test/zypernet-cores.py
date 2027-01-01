#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Two loopback brokers and two Diatoms. Only the generated cartridges enter a session."""
import os
from pathlib import Path
import runpy
import select
import socket
import subprocess as sp
import sys
import tempfile

binary, probe, broker, cores = (Path(arg).resolve() for arg in sys.argv[1:])
fixtures = Path(__file__).resolve().parents[2] / 'tools' / 'zypernet'
pads = runpy.run_path(str(fixtures / 'roms.py'))
handheld = runpy.run_path(str(fixtures / 'gba/rom.py'))
systems = {
    'N64': ('parallel_n64', 'n64', 'z64', pads['n64']()),
    'NES': ('fceumm', 'nes', 'nes', pads['nes']()),
    'SFC': ('snes9x2010', 'snes', 'sfc', pads['snes']()),
    'GBA': ('mgba_zypernet', 'gba', 'gba', handheld['cartridge']()),
    'GB': ('mgba_zypernet', 'gb', 'gb', handheld['gb_probe'](False, False)),
    'GBC': ('mgba_zypernet', 'gbc', 'gbc', handheld['gb_probe'](True, False)),
}


def line(p, prefix):
    assert select.select([p.stdout], [], [], 10)[0], ('timeout', prefix)
    text = p.stdout.readline().decode().strip()
    assert text.startswith(prefix), (prefix, text)
    return text


def run(system, mode, program):
    name, kind, ext, raw = systems[system]
    gb = kind in ('gb', 'gbc')
    frames = 210 if gb else 90
    core = cores / (name + '_libretro.so')
    assert core.is_file(), core
    with tempfile.TemporaryDirectory(prefix='diatom-pair-') as tmp:
        rooms = [Path(tmp) / role for role in ('host', 'join')]
        original = Path(tmp) / ('test.' + ext)
        original.write_bytes(raw)
        with socket.socket() as s:
            s.bind(('127.0.0.1', 0))
            port = s.getsockname()[1]
        children = []

        def launch(role, room, *args):
            room.mkdir(mode=0o700)
            p = sp.Popen([broker, role, '--dir', room, '--bind', '127.0.0.1', '--port', str(port), *args],
                         stdin=sp.PIPE, stdout=sp.PIPE, bufsize=0)
            children.append(p)
            line(p, 'WAIT')
            return p

        try:
            a = launch('--host', rooms[0], '--system', system, '--core', core, '--rom', original)
            b = launch('--join', rooms[1], '--cores', cores)
            assert line(a, 'PAIR ') == line(b, 'PAIR ')
            for p in (a, b):
                p.stdin.write(b'YES\n')
            line(b, 'TITLE ')
            for p, prompt in ((a, 'SEND '), (b, 'TAKE ')):
                assert line(p, prompt) == prompt + str(len(raw))
                p.stdin.write(b'YES\n')
            for room, p, button in zip(rooms, (a, b), ('a', 'b')):
                assert line(p, 'READY ') == 'READY ' + system
                rom = room / ('game.' + ext)
                assert rom.read_bytes() == raw
                env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy',
                           SDL_RENDER_DRIVER='software', DIATOM_INPUT_SCRIPT='8:' + button)
                if kind == 'n64':
                    env['DIATOM_INPUT_SCRIPT'] = ('8:a+l2+right+rx=-32767+ry=32767' if button == 'a'
                                                  else '8:select;11:select+left;14:select+x+left+ly=-32767')
                if gb:
                    env['DIATOM_INPUT_SCRIPT'] = '12:start;42:' if ((button == 'a') == (kind == 'gb')) else ''
                    env['DIATOM_TEST_LINK_GB'] = '1'
                if kind == 'gba':
                    env['DIATOM_TEST_LINK_GBA'] = '1'
                children.append(sp.Popen([program, '--core', core, '--rom', rom, '--zypernet', room.name,
                                          kind, mode, room / 'play.sock', '--frames', str(frames)], env=env,
                                         stdin=sp.DEVNULL, stdout=sp.PIPE, stderr=sp.STDOUT, text=True))
            states = []
            for i, game in enumerate(children[2:]):
                output = game.communicate(timeout=15)[0]
                assert game.returncode == 0 and f'ZyperNet ticks={frames + 3}' in output, output
                if program == probe:
                    ram = next([int(x) for x in s.split()[1:]] for s in output.splitlines() if s.startswith('PROBE '))
                    if kind == 'n64':
                        # P1 A+Z, C-left/down, stick right. P2 D-left,
                        # C-up and stick up. Axes precede buttons in RDRAM.
                        assert ram == [0x5000, 0xa006, 0x0050, 0x0208], ram
                    elif gb:
                        assert min(ram[0], ram[1], ram[3], ram[4]) >= 16 and not (ram[2] or ram[5]), ram
                    elif kind == 'gba':
                        assert ram.pop(0) == i, 'the wrong GBA picture'
                        assert ram[:4] == [1, 1, 2, 0] and ram[5:9] == [2, 1, 2, 1], ram
                        assert ram[4] and ram[9], ram
                    else:
                        assert ram[:2] == ([1, 2] if kind == 'nes' else [256, 1]), ram
                    states.append(ram)
            if program == probe:
                assert states[0] == states[1], states
            for p, room in zip((a, b), rooms):
                assert p.wait(timeout=5) == 0 and not list(room.iterdir())
            assert original.read_bytes() == raw
            print('ZyperNet', program.name, system, mode, frames + 3, 'ticks passed')
        finally:
            for p in children:
                if p.poll() is None:
                    p.kill()
                p.wait()


for executable in (binary, probe):
    for platform in systems:
        run(platform, 'delay', executable)
        if platform in ('NES', 'SFC'):
            run(platform, 'rollback', executable)

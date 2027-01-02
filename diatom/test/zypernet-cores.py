#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The matches of the real cores: two brokers over loopback and two resident
Diatoms. Only the generated cartridges enter a session.

The match is the same on both from its first frame on only if the core starts
the same on both. So one handheld has played before it, another game and then
the same one with its save, and its heap hands out memory that is not zero;
the other one has played nothing. ZyperNet itself compares the two memories as
the match starts and while it runs. After it the first one's save and state
are byte for byte what they were, and its game goes on from them.

Usage: zypernet-cores.py DIATOM PROBE BROKER CORES [SYSTEM...]"""
import os
from pathlib import Path
import re
import runpy
import select
import socket
import struct
import subprocess as sp
import sys
import tempfile

binary, probe, broker, cores = (Path(arg).resolve() for arg in sys.argv[1:5])
here = Path(__file__).resolve()
root = here.parents[2]
pair = runpy.run_path(str(here.with_name('zypernet.py')))
Side, solo, until = pair['Side'], pair['solo'], pair['until']
pads = runpy.run_path(str(root / 'tools/zypernet/roms.py'))
handheld = runpy.run_path(str(root / 'tools/zypernet/gba/rom.py'))
N64_OPTIONS = re.findall(r'X\("([^"]+)", "([^"]+)"\)', (root / 'src/zypernet/n64.h').read_text())
FRAMES = 200            # of them the two memories are compared more than once
SAVE = bytes([0x5A]) * 8192


def battery(rom, kind):
    """The cartridge with a save of its own, which its program never touches"""
    rom = bytearray(rom)
    if kind == 'nes':
        rom[6] |= 2
    elif kind == 'snes':
        rom[0x7FD6], rom[0x7FD8] = 2, 3
        rom[0x7FDC:0x7FE0] = bytes(4)
        total = (sum(rom) + 510) & 0xFFFF
        struct.pack_into('<HH', rom, 0x7FDC, total ^ 0xFFFF, total)
    elif kind in ('gb', 'gbc'):
        rom[0x147], rom[0x149] = 3, 2
        rom[0x14d] = (-sum(rom[0x134:0x14d]) - 25) & 255
    elif kind == 'gba':
        rom += b'SRAM_V113\0\0\0'
    return bytes(rom)


SYSTEMS = {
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


def frames(s):
    with s.fb.open('rb') as f:
        return struct.unpack_from('<I', f.read(32), 28)[0]


def ran(s, n=20):
    """Pictures of the game, as the panel had them"""
    until(s.fb.exists, 'the panel')
    at = frames(s)
    until(lambda: frames(s) >= at + n, f'{n} pictures of {s.system} on p{s.seat + 1}', 60)


def brokers(tmp, system, core, rom, stack):
    """As the launcher pairs two handhelds, one with no copy of the game"""
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        port = s.getsockname()[1]
    both = []
    for role, own in (('host', ['--system', system, '--core', core, '--rom', rom]), ('join', ['--cores', cores])):
        room = tmp / role
        room.mkdir(mode=0o700)
        p = sp.Popen([broker, '--' + role, '--dir', room, '--bind', '127.0.0.1', '--port', str(port), *own],
                     stdin=sp.PIPE, stdout=sp.PIPE, bufsize=0)
        stack.append(p)
        both.append((room, p))
        line(p, 'WAIT')
    (_, a), (_, b) = both
    assert line(a, 'PAIR ') == line(b, 'PAIR ')
    for p in (a, b):
        p.stdin.write(b'YES\n')
    line(b, 'TITLE ')
    size = str(rom.stat().st_size)
    for p, prompt in ((a, 'SEND '), (b, 'TAKE ')):
        assert line(p, prompt) == prompt + size
        p.stdin.write(b'YES\n')
    for p in (a, b):
        assert line(p, 'READY ') == 'READY ' + system
    return both


def pictured(kind, seat, ram):
    """What both pads did to the memory of this one's game in the match"""
    if kind == 'n64':
        # P1 A+Z, C-left/down, stick right. P2 D-left, C-up and stick up. Axes
        # precede buttons in RDRAM.
        assert ram == [0x5000, 0xa006, 0x0050, 0x0208], ram
    elif kind in ('gb', 'gbc'):
        assert min(ram[0], ram[1], ram[3], ram[4]) >= 16 and not (ram[2] or ram[5]), ram
    elif kind == 'gba':
        assert ram[0] == seat, 'the wrong GBA picture'
        assert ram[1:5] == [1, 1, 2, 0] and ram[6:10] == [2, 1, 2, 1] and ram[5] and ram[10], ram
    else:
        assert ram[:2] == ([1, 2] if kind == 'nes' else [256, 1]), ram


def check(system, program, dirty):
    name, kind, ext, raw = SYSTEMS[system]
    core = cores / (name + '_libretro.so')
    # A linked core has no game of one player: that is another core's
    alone_on = cores / 'mgba_libretro.so' if name == 'mgba_zypernet' else core
    assert core.is_file() and alone_on.is_file(), (core, alone_on)
    raw = battery(raw, kind)
    n64 = kind == 'n64'
    with tempfile.TemporaryDirectory(prefix='dcore-') as scratch:
        tmp, children, sides = Path(scratch), [], []
        try:
            game = tmp / ('game.' + ext)
            game.write_bytes(raw)
            for seat in (0, 1):
                env = {}
                if n64:
                    env.update(DIATOM_INPUT_SCRIPT=('3:select;6:select+left;9:select+x+left+ly=-32767' if seat else
                                                    '3:a+l2+right+rx=-32767+ry=32767'),
                               DIATOM_INPUT_SCRIPT_WAIT=f'2:{tmp}/go')
                if kind in ('gb', 'gbc', 'gba'):
                    env['DIATOM_TEST_LINK_' + ('GBA' if kind == 'gba' else 'GB')] = '1'
                if seat == dirty:
                    env['MALLOC_PERTURB_'] = '165'
                s = Side(tmp, seat, kind, raw, program, **env)
                s.ran = lambda n=20, s=s: ran(s, n)
                sides.append(s)
            a, b = sides
            s = sides[dirty]
            s.rom = s.rom.rename(s.home / ('own.' + ext))
            other = s.home / ('other.' + ext)
            other.write_bytes(raw[:-1] + bytes([raw[-1] ^ 1]))

            def alone(rom, **keys):
                if kind == 'n64':
                    for key, value in N64_OPTIONS:
                        s.say(f'SETOPT\tkey={key}\tvalue={value}')
                solo(s, core=alone_on, rom=rom, stick=None, **keys)

            (s.solo / 'own.srm').write_bytes(SAVE)
            state = s.solo / 'own.state'
            if alone_on == core:
                alone(other)
            else:
                # Two players on this handheld alone: the match's own core
                solo(s, core=core, rom=other, stick=None, temporary=1, saves=s.saves)
            alone(s.rom, exit_state=state)
            kept = {p.name: p.read_bytes() for p in s.solo.iterdir()}
            assert kept['own.srm'][:len(SAVE)] == SAVE and kept['own.state'], sorted(kept)

            # The match itself
            pipes = brokers(tmp, system, core, game, children)
            for s_, (room, _) in zip(sides, pipes):
                s_.link, s_.rom = room / 'play.sock', room / ('game.' + ext)
                assert s_.rom.read_bytes() == raw
                s_.say(s_.run(core=core))
            for s_ in sides:
                s_.begin()
            # Held for one, and on
            a.ran()
            a.ask('PAUSE', 'PAUSED')
            assert b.hear('PAUSED') == 'PAUSED\tfor=link'
            a.ask('RESUME', 'RUNNING')
            b.hear('LINKBACK')
            b.ask('RESUME', 'RUNNING')
            (tmp / 'go').touch()
            # What is down as the player resumes is the menu's, until let go
            a.ran(1)
            b.ran(1)
            if kind in ('gb', 'gbc'):
                # START on one of them gives it the clock
                first = sides[kind == 'gbc']
                first.hold('start')
                first.ran()
                first.hold()
            elif not n64:
                a.hold('a')
                b.hold('b')
            a.ran(FRAMES)
            pair['ends'](a, b)
            for _, p in pipes:
                p.wait(timeout=12)      # it ends with the match, and its room is empty below
            for s_, (room, _) in zip(sides, pipes):
                assert not any(room.iterdir()) and not any(s_.saves.iterdir()) and not any(s_.cards.iterdir())
            # Alone again, from the save and the state it had
            assert {p.name: p.read_bytes() for p in s.solo.iterdir()} == kept, 'a match changed a save'
            # ParallelN64 takes no state before its first frame when it draws with
            # the processor, as it does here, with a match before or without one
            alone(s.home / ('own.' + ext), **{'load' if n64 else 'resume': state})
            assert 'no usable state' not in s.log.read_text(errors='replace')
            assert (s.solo / 'own.srm').read_bytes() == kept['own.srm']
            for s_ in sides:
                s_.quit()
                if program == probe:
                    pictured(kind, s_.seat, [[int(x) for x in row.split()[1:]] for row in s_.log.read_text().splitlines()
                                             if row.startswith('PROBE')][2 if s_ is s else 0])
        except BaseException:
            for s_ in sides:
                print(f'--- {system} p{s_.seat + 1}, said {s_.said[-12:]}\n' +
                      s_.log.read_text(errors='replace')[-2500:], file=sys.stderr)
            raise
        finally:
            for s_ in sides:
                s_.close()
            for p in children:
                if p.poll() is None:
                    p.kill()
                p.wait()


pair['main']({f'{system}, {"host" if dirty == 0 else "guest"} played before, {program.name}':
              lambda system=system, program=program, dirty=dirty: check(system, program, dirty)
              for system in sys.argv[5:] or SYSTEMS for program, dirty in ((binary, 0), (probe, 1))}, [], 3)

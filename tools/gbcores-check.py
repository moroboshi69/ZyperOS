#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""One save on both Game Boy cores, the two real ones in Diatom: a game that
the player has on mGBA is linked with another handheld on Gambatte, and goes
on on mGBA after that. The save and the clock that one of them leaves on the
card must be what the other one's game reads.

The cartridge is this test's own (tools/gblink-rom.py's few bytes of
assembler): it counts its frames on its battery, reads its clock and writes
there what it read, and sets the clock when the save says so. Then it leaves
its save alone, as a game does once it has saved: mGBA writes its clock down
then. So what is checked is what a game sees, and not what a core hands over.

  - an MBC1's 8 KiB, an MBC5's 32 KiB and an MBC3's 32 KiB with its clock: the
    count goes on over each change of core, and every other byte stays;
  - the clock that the game reads is the same one in both, over days and in
    the ninth bit of its days;
  - a clock that the game sets on one core is the one it reads on the other;
  - the card's files keep their sizes.

GBLINK_CORE is Gambatte for this computer (tools/gblink-core.sh --path), and
MGBA_CORE is mGBA for it. Run after make -C diatom."""
import importlib.util
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import time

root = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location('gblink_rom', root / 'tools/gblink-rom.py')
rom = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rom)
CORES = {'mGBA': os.environ['MGBA_CORE'], 'Gambatte': os.environ['GBLINK_CORE']}
DAY = 86400
# The save: the frames it ran, the clock it read last, and a clock to set
COUNT, READ, SET, SET_TO = 0x000, 0x010, 0x020, 0x021
SAVES, FRAMES = 20, 90       # it saves for so many frames of a run
OURS = {*range(COUNT, COUNT + 2), *range(READ, READ + 5), *range(SET, SET_TO + 5)}


def cartridge(kind, size):
    """`kind`: the header's: MBC1 or MBC5 with a battery, or an MBC3 with its timer too"""
    a = rom.Asm(0x150)
    clock = kind == 0x10
    a.db(0xF3, 0x31, 0xFE, 0xFF)                        # di; ld sp,$FFFE
    a.db(0x3E, 0x0A, 0xEA, 0x00, 0x00)                  # RAM and clock on
    a.db(0xAF, 0xEA, 0x00, 0x40)                        # bank 0
    if clock:
        a.db(0xFA, SET, 0xA0, 0xB7); a.rel(0x28, 'main')        # a clock to set?
        a.db(0xAF, 0xEA, 0x00, 0x60, 0x3C, 0xEA, 0x00, 0x60)    # latched first, as a game does
        for i in range(5):
            a.db(0xAF, 0xEA, 0x00, 0x40, 0xFA, SET_TO + i, 0xA0, 0x47)      # ld b,(new)
            a.db(0x3E, 0x08 + i, 0xEA, 0x00, 0x40, 0x78, 0xEA, 0x00, 0xA0)
        a.db(0xAF, 0xEA, 0x00, 0x40, 0xEA, SET, 0xA0)           # done, once
    a.label('main')
    a.db(0x06, SAVES)                                           # so many frames, ld b
    a.label('frame')
    a.db(0xF0, rom.LY, 0xFE, 144); a.rel(0x20, 'frame')
    if clock:
        a.db(0xAF, 0xEA, 0x00, 0x60, 0x3C, 0xEA, 0x00, 0x60)    # latched
        for i in range(5):
            a.db(0x3E, 0x08 + i, 0xEA, 0x00, 0x40, 0xFA, 0x00, 0xA0, 0x4F)
            a.db(0xAF, 0xEA, 0x00, 0x40, 0x79, 0xEA, READ + i, 0xA0)
    a.db(0x21, COUNT, 0xA0, 0x34); a.rel(0x20, 'over')          # a count of 16 bits
    a.db(0x23, 0x34)
    a.label('over')
    a.db(0xF0, rom.LY, 0xFE, 144); a.rel(0x28, 'over')
    a.db(0x05); a.rel(0x20, 'frame')
    a.label('done'); a.rel(0x18, 'done')
    r = bytearray(0x8000)
    r[0x100:0x104] = bytes([0x00, 0xC3, 0x50, 0x01])
    r[0x104:0x134] = rom.LOGO
    r[0x134:0x143] = b'ZYPEROSSAVE'.ljust(15, b'\0')
    r[0x147], r[0x149] = kind, 2 if size == 0x2000 else 3
    c = a.done()
    r[0x150:0x150 + len(c)] = c
    x = 0
    for b in r[0x134:0x14D]:
        x = (x - b - 1) & 0xFF
    r[0x14D] = x
    r[0x14E:0x150] = struct.pack('>H', (sum(r) - r[0x14E] - r[0x14F]) & 0xFFFF)
    return bytes(r)


class Card:
    def __init__(self, tmp, name, kind, size):
        random.seed(name)
        self.dir, self.name, self.size = tmp, name, size
        self.rom = tmp / f'{name}.gb'
        self.rom.write_bytes(cartridge(kind, size))
        self.before = bytearray(random.randbytes(size))
        self.before[COUNT:COUNT + 2] = self.before[SET:SET + 1] = b''
        self.before = bytearray(bytes(2) + self.before[:SET - 2] + bytes(1) + self.before[SET - 2:])
        assert len(self.before) == size
        self.save, self.clock = tmp / f'{name}.srm', tmp / f'{name}.rtc'
        self.save.write_bytes(self.before)
        self.count = 0

    def run(self, core):
        """One start to end on `core`. The count goes on, and no byte but the game's own changed"""
        p = subprocess.run([root / 'diatom/build/desktop/diatom', '--core', CORES[core], '--rom', self.rom,
                            '--save', self.dir, '--system', self.dir, '--frames', str(FRAMES)],
                           env=dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_RENDER_DRIVER='software',
                                    SDL_AUDIODRIVER='dummy', HOME=str(self.dir)),
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace', timeout=60)
        assert not p.returncode, (core, p.returncode, p.stdout[-800:])
        save = self.save.read_bytes()
        assert len(save) == self.size, (self.name, core, 'the save is', len(save))
        count = struct.unpack_from('<H', save, COUNT)[0]
        assert count == self.count + SAVES, (self.name, core, 'from', self.count, 'to', count)
        self.count = count
        for i, (was, is_) in enumerate(zip(self.before, save)):
            assert was == is_ or i in OURS, (self.name, core, 'a byte that the game never wrote', hex(i))
        return save

    def reads(self, core):
        """Between which two Unix times the clock that the game read on `core` was at day 0, and its
        days' ninth bit, its halt and its carry"""
        start = time.time()
        save = self.run(core)
        s, m, h, low, high = save[READ:READ + 5]
        assert self.clock.stat().st_size == 48, 'the clock on the card'
        count = s + 60 * m + 3600 * h + DAY * (low | (high & 1) << 8)
        return start - count - 1, time.time() - count, high & 0xC1

    def set(self, seconds):
        days, rest = divmod(seconds, DAY)
        save = bytearray(self.save.read_bytes())
        save[SET:SET + 6] = bytes([1, rest % 60, rest // 60 % 60, rest // 3600, days & 255, days >> 8])
        self.save.write_bytes(save)


def footer(seconds, at):
    days, rest = divmod(seconds, DAY)
    regs = [rest % 60, rest // 60 % 60, rest // 3600, days & 255, days >> 8]
    return struct.pack('<5I5IQ', *regs, *regs, at)


def same(got, want):
    """One clock, for two readings of whole seconds each"""
    return got[0] < want[1] + 1 and want[0] < got[1] + 1 and got[2] == want[2]


with tempfile.TemporaryDirectory(prefix='gbcores-') as tmp:
    there_and_back = ('mGBA', 'Gambatte', 'mGBA', 'Gambatte', 'Gambatte', 'mGBA')
    for name, kind, size in (('MBC1', 0x03, 0x2000), ('MBC5', 0x1B, 0x8000)):
        card = Card(Path(tmp), name, kind, size)
        for core in there_and_back:
            card.run(core)
        print(f'one save on both cores: {name}, {size >> 10} KiB, {len(there_and_back)} starts: passed', flush=True)
    now = int(time.time())
    for seconds in (3 * DAY + 4 * 3600 + 5 * 60 + 6, 300 * DAY + 23 * 3600 + 59 * 60 + 50):
        card = Card(Path(tmp), f'MBC3 {seconds // DAY}', 0x10, 0x8000)
        card.clock.write_bytes(footer(seconds, now - 1000))
        want = (now - 1000 - seconds, now - 1000 - seconds, seconds // DAY >> 8)
        for core in there_and_back:
            got = card.reads(core)
            assert same(got, want), (core, 'its game read', got, 'and not', want)
        for core, other, new in (('Gambatte', 'mGBA', 17 * DAY + 12 * 3600 + 34 * 60 + 56),
                                 ('mGBA', 'Gambatte', 401 * DAY + 3600)):
            card.set(new)
            start = time.time()
            want = card.reads(core)
            assert same(want, (start - new, time.time() - new, new // DAY >> 8)), (core, 'set by its game, and it read', want, start - new)
            for core in (other, core):
                got = card.reads(core)
                assert same(got, want), (core, 'after the game set it on the other one: read', got, 'and not', want)
        print(f'one save on both cores: MBC3 with its clock on day {seconds // DAY}: passed', flush=True)

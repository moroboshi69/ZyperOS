#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""three-tracks.chd, made by hand once with chdman (MAME) and kept: a CD of a
data track and two audio tracks for mk/yabasanshiro-chd-check.c. No game's
data. Data sectors carry the sync and their own address, audio sectors a tone
that is another in each sector. The tracks' lengths are no multiple of four,
which a CHD pads each track to.

    python3 tools/fixtures/chd-tracks/make.py [FOLDER]   the .bin and .cue stay in FOLDER, for a look
"""
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import scratch  # noqa: E402

LENGTHS = (29, 30, 27)
here = Path(__file__).resolve().parent
work = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(scratch.folder('zyperos-chd-tracks-'))
bcd = lambda v: v // 10 << 4 | v % 10
out = bytearray()
for n in range(sum(LENGTHS)):
    fad = 150 + n
    if n < LENGTHS[0]:
        head = b'\0' + b'\xff' * 10 + b'\0' + bytes((bcd(fad // 4500), bcd(fad // 75 % 60), bcd(fad % 75), 1))
        out += head + bytes((n,)) * 2048 + bytes(288)
    else:
        out += b''.join(struct.pack('<hh', (i % 98 - 49) * n, n * 256 + i % 256) for i in range(588))
(work / 'three-tracks.bin').write_bytes(out)
at = 0
cue = 'FILE "three-tracks.bin" BINARY\n'
for t, n in enumerate(LENGTHS, 1):
    cue += f'  TRACK {t:02} {"AUDIO" if t > 1 else "MODE1/2352"}\n    INDEX 01 00:{at // 75:02}:{at % 75:02}\n'
    at += n
(work / 'three-tracks.cue').write_text(cue)
subprocess.run(['chdman', 'createcd', '-f', '-i', work / 'three-tracks.cue', '-o', here / 'three-tracks.chd'], check=True, stdout=subprocess.DEVNULL)

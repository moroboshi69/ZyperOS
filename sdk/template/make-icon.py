#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The app's icon, drawn here and written as icon.png.

    python3 make-icon.py            write icon.png beside this file
    python3 make-icon.py --check    fail unless icon.png is this picture

The icon rule: pixel art on a flat plate, a square PNG that is a whole-number
scale of a 16, 24, 32, 48 or 64 grid, at most 32 colors, its four corners one
color (the plate), no words. `zyper check` holds icon.png to it. This one is
a 16 grid at 16 pixels a cell: change ART and COLORS, a letter a cell, and
run it again. An icon drawn in a pixel art program is as good: export it as
icon.png and delete this file.

It needs Python alone: the PNG is written with zlib.
"""
from pathlib import Path
import struct
import sys
import zlib

GRID = 16
CELL = 16
HERE = Path(__file__).resolve().parent

COLORS = {
    '.': (18, 22, 38),      # the plate
    'e': (78, 92, 132),     # the square's edge
    'k': (214, 222, 240),   # the square
    'l': (255, 198, 64),    # where it goes
}

ART = [
    '................',
    '................',
    '..eeeeee........',
    '..ekkkke........',
    '..ekkkke........',
    '..ekkkke..l.....',
    '..ekkkke...l....',
    '..eeeeee....l...',
    '.............l..',
    '.........l....l.',
    '..........l..ll.',
    '...........llll.',
    '..........lllll.',
    '................',
    '................',
    '................',
]


def png():
    """The picture as a PNG's bytes: 8-bit RGB, no filter"""
    assert len(ART) == GRID and all(len(row) == GRID for row in ART)
    raw = b''
    for row in ART:
        line = b'\0' + b''.join(bytes(COLORS[c]) * CELL for c in row)
        raw += line * CELL

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

    head = struct.pack('>IIBBBBB', GRID * CELL, GRID * CELL, 8, 2, 0, 0, 0)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', head) +
            chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def main():
    icon = HERE / 'icon.png'
    if sys.argv[1:] == ['--check']:
        if not icon.is_file() or icon.read_bytes() != png():
            print('icon.png is not the picture make-icon.py draws (run it again)')
            return 1
        return 0
    if sys.argv[1:]:
        print(__doc__)
        return 2
    icon.write_bytes(png())
    return 0


if __name__ == '__main__':
    sys.exit(main())

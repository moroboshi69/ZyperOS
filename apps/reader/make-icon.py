#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Books' icon, drawn here and written as icon.png: a closed blue book with
its ribbon, on an orange plate.

    python3 make-icon.py            write icon.png beside this file
    python3 make-icon.py --check    fail unless icon.png is this picture

The icon rule (sdk/docs/rules.md): pixel art on a flat plate, a square PNG
that is a whole-number scale of a 16, 24, 32, 48 or 64 grid, at most 32
colors, its four corners one color, no words. This one is a 24 grid at 16
pixels a cell. It needs Python alone: the PNG is written with zlib.
"""
from pathlib import Path
import struct
import sys
import zlib

GRID = 24
CELL = 16
HERE = Path(__file__).resolve().parent

COLORS = {
    '.': (0xd9, 0x72, 0x2f),    # the plate
    'B': (0x27, 0x46, 0x7c),    # the cover
    'd': (0x1b, 0x33, 0x60),    # its spine
    'l': (0x3a, 0x5c, 0x96),    # the spine's fold, and the cover's lower line
    'p': (0xf6, 0xec, 0xd2),    # the pages, and the name's plate on the cover
    's': (0xd6, 0xc6, 0x9c),    # the pages' shade
    'w': (0x9d, 0xb3, 0xd8),    # the writer's line
    'r': (0xf2, 0xc1, 0x4e),    # the ribbon
}

ART = [
    '........................',
    '........................',
    '........................',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBppppppppBB....',
    '.....ddlBBppppppppBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBwwwwwBBBBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBllllllllBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBBBBBBBBBBB....',
    '.....ddlBBBBBBBBBBBB....',
    '......ppppppppprrrpp....',
    '......sssssssssrrrss....',
    '...............rrr......',
    '...............r.r......',
    '........................',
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

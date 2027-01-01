#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Saves' icon, drawn here and written as icon.png.

    python3 make-icon.py            write icon.png beside this file
    python3 make-icon.py --check    fail unless icon.png is this picture and
                                    keeps the icon rule

The icon rule (docs/apps.md, "The pack"): pixel art on a flat plate, a square
PNG that is a whole-number scale of a 16, 24, 32, 48 or 64 grid, at most 32
colors, its four corners one color (the plate), no words. This one is a 16
grid at 16 pixels a cell: a floppy disk, its shutter at the top and its label lit.

It needs Python alone: the PNG is written and read with zlib.
"""
from pathlib import Path
import struct
import sys
import zlib

GRID = 16
CELL = 16
HERE = Path(__file__).resolve().parent

COLORS = {
    '.': (38, 28, 48),      # the plate
    'b': (92, 108, 170),    # the disk
    'd': (60, 70, 122),     # its edge
    'k': (214, 222, 240),   # the shutter
    'e': (78, 92, 132),     # the shutter's slot
    'l': (255, 198, 64),    # the label
    's': (176, 122, 28),    # a line on it
}

ART = [
    '................',
    '................',
    '..dddddddddd....',
    '..dbkkkkkkebd...',
    '..dbkkkkkkebbd..',
    '..dbkkkkkkebbd..',
    '..dbbbbbbbbbbd..',
    '..dbbbbbbbbbbd..',
    '..dbllllllllbd..',
    '..dblsssssslbd..',
    '..dbllllllllbd..',
    '..dblsssssslbd..',
    '..dbllllllllbd..',
    '..dddddddddddd..',
    '................',
    '................',
]


def pixels():
    """The picture, a row a list of (r, g, b)"""
    assert len(ART) == GRID and all(len(row) == GRID for row in ART)
    rows = []
    for row in ART:
        line = [COLORS[c] for c in row for _ in range(CELL)]
        rows.extend([line] * CELL)
    return rows


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))


def write(path, rows):
    raw = b''.join(b'\0' + bytes(v for px in row for v in px) for row in rows)
    head = struct.pack('>IIBBBBB', len(rows[0]), len(rows), 8, 2, 0, 0, 0)
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', head) +
                     chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def read(path):
    """A PNG as this script writes one (8-bit RGB, no filter), as rows"""
    data = path.read_bytes()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('not a PNG')
    at, idat, size = 8, b'', None
    while at < len(data):
        n, kind = struct.unpack('>I4s', data[at:at + 8])
        body = data[at + 8:at + 8 + n]
        if kind == b'IHDR':
            w, h, depth, color, _, _, lace = struct.unpack('>IIBBBBB', body)
            if (depth, color, lace) != (8, 2, 0):
                raise ValueError('not 8-bit RGB')
            size = (w, h)
        elif kind == b'IDAT':
            idat += body
        at += 12 + n
    w, h = size
    raw = zlib.decompress(idat)
    rows = []
    for y in range(h):
        line = raw[y * (1 + 3 * w):(y + 1) * (1 + 3 * w)]
        if line[0] != 0:
            raise ValueError('a filtered row')
        rows.append([tuple(line[1 + 3 * x:4 + 3 * x]) for x in range(w)])
    return rows


def rule(rows):
    """What of the icon rule `rows` breaks, a list of sentences"""
    bad = []
    h, w = len(rows), len(rows[0])
    if w != h:
        bad.append(f'{w} x {h} is not square')
    if not any(w % g == 0 for g in (16, 24, 32, 48, 64)):
        bad.append(f'{w} pixels is not a whole-number scale of a 16, 24, 32, 48 or 64 grid')
    colors = {px for row in rows for px in row}
    if len(colors) > 32:
        bad.append(f'{len(colors)} colors, more than 32')
    if len({rows[0][0], rows[0][-1], rows[-1][0], rows[-1][-1]}) != 1:
        bad.append('its four corners are not one color')
    return bad


def main():
    want = pixels()
    icon = HERE / 'icon.png'
    if sys.argv[1:] == ['--check']:
        try:
            have = read(icon)
        except (OSError, ValueError, zlib.error, struct.error) as e:
            print(f'icon.png: {e}')
            return 1
        bad = rule(have)
        if have != want:
            bad.append('it is not the picture make-icon.py draws (run it again)')
        for b in bad:
            print(f'icon.png: {b}')
        return 1 if bad else 0
    if sys.argv[1:]:
        print(__doc__)
        return 2
    write(icon, want)
    return 0


if __name__ == '__main__':
    sys.exit(main())

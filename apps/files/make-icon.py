#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Files' icon, written as icon.png: the design system's folder on a dark
plate.

The folder is site/pixel/icons/folder.png, which
design/tools/site-pixel-icons.py writes: a 20 x 20 grid at 4 pixels a cell,
a lime folder with a cream tab, of one family with the microSD card of
Files' first page. Nothing of it is drawn here: its cells are read from that
file and set on the plate, so the folder is changed in the design system,
and this is run again.

    python3 apps/files/make-icon.py            write icon.png
    python3 apps/files/make-icon.py --check    fail unless icon.png is this picture

The icon rule: pixel art on a flat plate, a square PNG that is a whole-number
scale of a 16, 24, 32, 48 or 64 grid, at most 32 colors, its four corners one
color (the plate), no words. `zyper check` holds icon.png to it. This one is
a 24 grid at 12 pixels a cell: the folder's 20 cells with two of the plate
at each side, set one cell high, as its tab has it sit low.

It needs Python alone: both PNGs are read and written with zlib.
"""
from pathlib import Path
import struct
import sys
import zlib

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
FROM = REPO / "site/pixel/icons/folder.png"
OUT = HERE / "icon.png"

GRID = 24
CELL = 12
PLATE = (0x26, 0x28, 0x2b)   # the icon family's dark: the ground its outlines are made for
FROM_GRID = 20               # the design's cells a side...
FROM_CELL = 4                # ...and its pixels a cell
AT = (2, 1)                  # where its top left cell goes on the plate


def chunks(data):
    """A PNG's chunks: (kind, bytes) in turn"""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"make-icon: {FROM.relative_to(REPO)} is no PNG")
    at = 8
    while at < len(data):
        (n,), kind = struct.unpack(">I", data[at:at + 4]), data[at + 4:at + 8]
        yield kind, data[at + 8:at + 8 + n]
        at += 12 + n


def pixels(data):
    """An 8-bit RGBA PNG with no interlace as rows of (r, g, b, a)"""
    head, packed = None, b""
    for kind, body in chunks(data):
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            packed += body
    if not head or head[2:] != (8, 6, 0, 0, 0):
        sys.exit(f"make-icon: {FROM.relative_to(REPO)} is not 8-bit RGBA with no interlace")
    w, h = head[:2]
    raw, stride, rows, prev = zlib.decompress(packed), w * 4, [], bytes(w * 4)
    for y in range(h):
        kind, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - 4] if i >= 4 else 0
            b = prev[i]
            c = prev[i - 4] if i >= 4 else 0
            if kind == 1:
                line[i] = (line[i] + a) & 255
            elif kind == 2:
                line[i] = (line[i] + b) & 255
            elif kind == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif kind == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
            elif kind:
                sys.exit(f"make-icon: {FROM.relative_to(REPO)} has a row no PNG has")
        rows.append([tuple(line[x * 4:x * 4 + 4]) for x in range(w)])
        prev = bytes(line)
    return w, h, rows


def cells():
    """The design's cells: a color each, None where it is clear. Every cell
    is one color all over, or this is not the picture the design writes."""
    if not FROM.is_file():
        sys.exit(f"make-icon: no {FROM.relative_to(REPO)}")
    w, h, rows = pixels(FROM.read_bytes())
    if (w, h) != (FROM_GRID * FROM_CELL, FROM_GRID * FROM_CELL):
        sys.exit(f"make-icon: {FROM.relative_to(REPO)} is {w} x {h}, not a {FROM_GRID} grid at {FROM_CELL} pixels a cell")
    out = []
    for cy in range(FROM_GRID):
        row = []
        for cx in range(FROM_GRID):
            cell = {rows[cy * FROM_CELL + dy][cx * FROM_CELL + dx] for dy in range(FROM_CELL) for dx in range(FROM_CELL)}
            if len(cell) != 1:
                sys.exit(f"make-icon: {FROM.relative_to(REPO)}: the cell {cx}, {cy} is not one color")
            r, g, b, a = cell.pop()
            if a not in (0, 255):
                sys.exit(f"make-icon: {FROM.relative_to(REPO)}: the cell {cx}, {cy} is half clear")
            row.append((r, g, b) if a else None)
        out.append(row)
    return out


def png():
    """The icon as a PNG's bytes: 8-bit RGB, no filter"""
    art = cells()
    grid = [[PLATE] * GRID for _ in range(GRID)]
    for cy, row in enumerate(art):
        for cx, color in enumerate(row):
            if color:
                grid[cy + AT[1]][cx + AT[0]] = color
    raw = b""
    for row in grid:
        line = b"\0" + b"".join(bytes(color) * CELL for color in row)
        raw += line * CELL

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    head = struct.pack(">IIBBBBB", GRID * CELL, GRID * CELL, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    if sys.argv[1:] == ["--check"]:
        if not OUT.is_file() or OUT.read_bytes() != png():
            print("make-icon: icon.png is not the design system's folder on its plate", file=sys.stderr)
            sys.exit("make-icon: run python3 apps/files/make-icon.py")
        print("ok: Files' icon is the design system's folder")
        return 0
    if sys.argv[1:]:
        print(__doc__)
        return 2
    OUT.write_bytes(png())
    print(f"wrote {OUT.relative_to(REPO)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The installer's own pixel icons, for Add Files' list: one for each kind
of file it copies that the site's icons (design/tools/site-pixel-icons.py)
have none for. Drawn as that tool draws its icons, with its own helpers: 20 x
20 cells, flat colours lit from the top left and shaded on the bottom right,
an outline in a dark shade of the icon's own colour, written at 4 pixels a
cell, so the page shows them at 20 px, one pixel a cell. None in the lime,
which marks the launcher's choice.

    python3 tools/pixel-icons.py           writes icons/<name>.png
    python3 tools/pixel-icons.py --check   fails when a written icon's pixels
                                           differ from its drawing here

tools/design-files.py copies them into ui/px/ before each build. Needs Pillow.
Run it again after an icon changes, and commit what it writes.
"""
import argparse
import importlib.util
import sys
from pathlib import Path

from PIL import Image

INSTALLER = Path(__file__).resolve().parents[1]
REPO = INSTALLER.parent
OUT = INSTALLER / 'icons'

# The site's tool, for its grid, outline, palettes and drawing
_spec = importlib.util.spec_from_file_location('site_pixel_icons', REPO / 'design' / 'tools' / 'site-pixel-icons.py')
site = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(site)
G, N, CREAM, DARK = site.G, site.N, site.CREAM, site.DARK
GOLD = {'P': '#fff1a8', 'Q': '#f2c43c', 'R': '#c9891c'}


def paint(g, cells, light, fill, dark):
    """Light a set of cells into g as the site's icons are lit: light on the
    top and left edges, shade on the bottom and right, its own colour inside"""
    for x, y in cells:
        if (x + 1, y) not in cells or (x, y + 1) not in cells:
            g.px(x, y, dark)
        elif (x - 1, y) not in cells or (x, y - 1) not in cells:
            g.px(x, y, light)
        else:
            g.px(x, y, fill)


def rect(x0, y0, x1, y1):
    return {(x, y) for y in range(y0, y1 + 1) for x in range(x0, x1 + 1)}


def oval(cx, cy, rx, ry=None):
    ry = ry or rx
    return {(x, y) for y in range(N) for x in range(N) if ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1.05}


def note(x0, y0):
    """An eighth note: its head at the bottom left, its flag on the right"""
    return (oval(x0 + 1.5, y0 + 6, 1.9, 1.4) | rect(x0 + 3, y0, x0 + 3, y0 + 6)
            | {(x0 + 4, y0), (x0 + 4, y0 + 1), (x0 + 5, y0 + 1), (x0 + 5, y0 + 2), (x0 + 5, y0 + 3)})


def songs():
    """Two beamed notes, coral"""
    cells = oval(5, 15.5, 2.4, 1.8) | oval(13, 13.5, 2.4, 1.8) | rect(6, 5, 7, 15) | rect(14, 3, 15, 13)
    for x in range(6, 16):
        top = round(5 - (x - 6) * 2 / 9)
        cells |= {(x, top), (x, top + 1), (x, top + 2)}
    g = G()
    paint(g, cells, 'A', 'B', 'C')
    return g.outline(), {'A': '#ffc9a3', 'B': '#ff8a4c', 'C': '#cf5c26', '#': '#4f1f0b'}


def menu_music():
    """A wooden music box, its lid open, its crank out, a gold note rising"""
    g = G()
    paint(g, rect(2, 11, 17, 17), 'A', 'B', 'C')
    g.rect(4, 13, 15, 13, 'C')
    paint(g, rect(3, 8, 16, 10), 'E', 'D', 'F')
    paint(g, rect(18, 13, 19, 14), 'E', 'D', 'F')
    paint(g, note(8, 0), 'P', 'Q', 'R')
    return g.outline(), {'A': '#e3ae70', 'B': '#b97a3d', 'C': '#844f22', **CREAM, **GOLD, '#': '#3a210c'}


def audiobook():
    """A red book, its pages on the edge, a gold note on its cover"""
    g = G()
    paint(g, rect(15, 3, 16, 17), 'D', 'D', 'E')
    for y in range(5, 17, 2):
        g.px(16, y, 'F')
    paint(g, rect(3, 2, 15, 18), 'A', 'B', 'C')
    g.rect(4, 2, 4, 18, 'C')
    paint(g, note(7, 5), 'P', 'Q', 'R')
    return g.outline(), {'A': '#ff98ab', 'B': '#c93a58', 'C': '#8e2239', **CREAM, **GOLD, '#': '#3f0d1b'}


def video():
    """A film clapperboard, its striped arm raised on a red hinge"""
    g = G()
    paint(g, rect(2, 9, 17, 18), 'H', 'I', 'J')
    g.rect(4, 12, 15, 12, 'E'); g.rect(4, 15, 10, 15, 'E'); g.rect(12, 15, 15, 15, 'E')
    for x in range(2, 18):
        top = 6 - round((x - 2) * 4 / 15)
        for y in range(top, top + 3):
            g.px(x, y, 'D' if ((x + (8 - y)) // 3) % 2 == 0 else 'J')
    g.rect(2, 6, 3, 8, 'K')
    return g.outline(), {**DARK, **CREAM, 'K': '#ff6b5a', '#': '#111312'}


def album():
    """A record sliding out of its sleeve, the sleeve's picture sky blue"""
    g = G()
    paint(g, oval(12.5, 10, 7.2), 'H', 'I', 'J')
    for c in oval(12.5, 10, 4.6) - oval(12.5, 10, 3.6):
        g.px(*c, 'H')
    for c in oval(12.5, 10, 2.1):
        g.px(*c, 'M')
    g.px(12, 10, 'J'); g.px(13, 10, 'J')
    paint(g, rect(1, 3, 11, 17), 'K', 'K', 'L')
    g.rect(3, 12, 9, 15, 'L'); g.rect(4, 11, 7, 11, 'L'); g.rect(7, 5, 8, 6, 'P')
    return g.outline(), {**DARK, 'K': '#8cc4ff', 'L': '#4f8fd9', 'M': '#ff8a4c', **GOLD, '#': '#12233d'}


def chip():
    """A chip, its pins on four sides, a gold die, pin one's dot"""
    g = G()
    for i in range(5, 15, 2):
        for c in (rect(i, 2, i, 4), rect(i, 15, i, 17), rect(2, i, 4, i), rect(15, i, 17, i)):
            paint(g, c, 'D', 'E', 'F')
    paint(g, rect(4, 4, 15, 15), 'H', 'I', 'J')
    paint(g, rect(7, 7, 12, 12), 'P', 'Q', 'R')
    g.px(5, 5, 'D')
    return g.outline()


CHIP = {**DARK, **CREAM, **GOLD, '#': '#111312'}


def bios():
    return chip(), CHIP


def bios_missing():
    """The chip, and the warning's red triangle on its corner"""
    tri = {(10 + x, 11 + y) for y, r in enumerate(["....X....", "...XXX...", "...XXX...", "..XXXXX..", "..XXXXX..",
                                                    ".XXXXXXX.", ".XXXXXXX.", "XXXXXXXXX"]) for x, v in enumerate(r) if v == 'X'}
    g = chip()
    for x, y in {(x + dx, y + dy) for x, y in tri for dx in (-1, 0, 1) for dy in (-1, 0, 1)} - tri:
        g.px(x, y, '#')
    paint(g, tri, 'K', 'L', 'M')
    g.rect(14, 13, 14, 15, 'J'); g.px(14, 17, 'J')
    return g, {**CHIP, 'K': '#ffb4a8', 'L': '#ff6b5a', 'M': '#c9402f'}


def cant_copy():
    """A page, its corner folded, a red cross over it"""
    g = G()
    paint(g, rect(3, 1, 16, 18) - {(x, y) for x in range(12, 17) for y in range(1, 6) if x - 12 > y - 1}, 'D', 'D', 'E')
    for j in range(5):
        for i in range(j + 1):
            g.px(12 + i, 1 + j, 'F')
    for i in range(8):
        for d in (0, 1):
            g.px(5 + i + d, 7 + i, 'L'); g.px(13 - i + d, 7 + i, 'L')
    for i in range(8):
        g.px(6 + i, 8 + i, 'M'); g.px(13 - i, 8 + i, 'M')
    return g.outline(), {**CREAM, 'L': '#ff6b5a', 'M': '#c9402f', '#': '#5c5b55'}


ICONS = {'songs': songs, 'menu-music': menu_music, 'audiobook': audiobook, 'video': video, 'album': album,
         'bios': bios, 'bios-missing': bios_missing, 'cant-copy': cant_copy}


def image(name):
    grid, pal = ICONS[name]()
    return site.draw(site.rows_of(grid), pal, 4)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    if a.check:
        bad = []
        for name in ICONS:
            p = OUT / f'{name}.png'
            if not p.is_file():
                bad.append(f'{p.relative_to(REPO)} is missing')
            elif Image.open(p).convert('RGBA').tobytes() != image(name).tobytes():
                bad.append(f'{p.relative_to(REPO)} differs from its drawing')
        for line in bad:
            print(f'pixel-icons: {line}: run tools/pixel-icons.py', file=sys.stderr)
        if bad:
            sys.exit(1)
        print(f'pixel-icons: the {len(ICONS)} icons are as drawn')
        return
    OUT.mkdir(exist_ok=True)
    for p in OUT.glob('*.png'):
        if p.stem not in ICONS:
            p.unlink()
    for name in ICONS:
        image(name).save(OUT / f'{name}.png')
    print(f'pixel-icons: {len(ICONS)} icons in {OUT.relative_to(REPO)}')


if __name__ == '__main__':
    main()

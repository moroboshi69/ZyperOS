#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""make check-sdk-zyper's pictures and programs (tools/sdk-zyper-check.sh),
and the check of the reader `zyper check` reads them with
(sdk/bin/zyper-read.py).

    sdk-zyper-check.py reader              the reader itself, a line a thing
    sdk-zyper-check.py png KIND OUT        a PNG for a case of the check
    sdk-zyper-check.py elf OUT MACHINE [SEARCH [rpath]]
                                           a small ELF64 program for MACHINE
                                           (aarch64, x86-64), its library
                                           search path SEARCH (RUNPATH, or
                                           RPATH)

The reader: a picture written here every way a PNG can hold it (each color
type and bit depth, each row filter, interlaced, a palette's and a color
key's transparency) is read back pixel for pixel; a file cut short, with a
damaged part, with a row filter PNG does not have or a color its palette
lacks is refused in words; pixel data that inflates past what the header
says is refused with no more of it inflated than a byte past that, and a
picture larger than the largest icon before any of it is; the icon rule on
icons that keep it and on ones that break each part of it; a file that is
a link or a fifo is not opened; a program's search path inside the pack and
outside, and a program whose parts say they are larger than any program's;
a folder's entries that are no file and no folder; and a pack's own list
(unsquashfs -lln) with a setuid file, a link, a device, a fifo, a socket,
more bytes than the most, more entries than the most, and a line that is
no entry.
"""
import importlib.util
import os
from pathlib import Path
import struct
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parent.parent
SIGNATURE = b'\x89PNG\r\n\x1a\n'
CHANNELS = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}
ADAM7 = ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2))


def reader():
    spec = importlib.util.spec_from_file_location('zyper_read', ROOT / 'sdk' / 'bin' / 'zyper-read.py')
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


# ---- writing a PNG, every way there is ----

def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)


def pack_row(samples, depth):
    """A row's samples (numbers) as its bytes"""
    if depth == 8:
        return bytes(samples)
    if depth == 16:
        return struct.pack('>%dH' % len(samples), *samples)
    out = bytearray((len(samples) * depth + 7) // 8)
    for i, s in enumerate(samples):
        out[(i * depth) >> 3] |= s << (8 - depth - ((i * depth) & 7))
    return bytes(out)


def filtered(lines, bpp, kind):
    """Rows of bytes, each behind filter `kind` (5: each of the five in turn)"""
    out, prev = bytearray(), bytes(len(lines[0]) if lines else 0)
    for n, line in enumerate(lines):
        k = n % 5 if kind == 5 else kind
        row = bytearray(len(line))
        for i, v in enumerate(line):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if k == 0:
                guess = 0
            elif k == 1:
                guess = a
            elif k == 2:
                guess = b
            elif k == 3:
                guess = (a + b) >> 1
            else:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                guess = a if pa <= pb and pa <= pc else b if pb <= pc else c
            row[i] = (v - guess) & 255
        out.append(k)
        out.extend(row)
        prev = line
    return bytes(out)


def png(rows, color, depth, filt=0, lace=False, palette=None, trns=None, spoil=None):
    """A PNG of `rows` (a row a list of pixels, a pixel a tuple of the color
    type's samples). spoil: 'crc', 'cut', 'filter'; 'more' (a row more than
    the header says), 'short' (a row fewer), 'unended' (the pixel data's
    last bytes gone), 'after' (bytes after the pixel data's end), 'bomb'
    (64 MB of pixel data), 'padded' (a part of 300 KB that is no picture)"""
    h, w = len(rows), len(rows[0])
    channels = CHANNELS[color]
    bpp = max(1, channels * depth // 8)
    raw = b''
    for x0, y0, dx, dy in (ADAM7 if lace else ((0, 0, 1, 1),)):
        part = [[s for px in row[x0::dx] for s in px] for row in rows[y0::dy]]
        if not part or not part[0]:
            continue
        raw += filtered([pack_row(r, depth) for r in part], bpp, filt)
    if spoil == 'filter':
        raw = bytes([9]) + raw[1:]
    elif spoil == 'more':
        raw += bytes(1 + (w * channels * depth + 7) // 8)
    elif spoil == 'short':
        raw = raw[:len(raw) - 1 - (w * channels * depth + 7) // 8]
    elif spoil == 'bomb':
        raw = bytes(64 * 1024 * 1024)
    body = chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, depth, color, 0, 0, 1 if lace else 0))
    if palette is not None:
        body += chunk(b'PLTE', b''.join(bytes(c) for c in palette))
    if trns is not None:
        body += chunk(b'tRNS', trns)
    if spoil == 'padded':
        body += chunk(b'teXt', bytes((i * 7919) % 251 for i in range(300 * 1024)))
    idat = zlib.compress(raw, 9)
    if spoil == 'unended':
        idat = idat[:-5]
    elif spoil == 'after':
        idat += b'more'
    # Two IDAT parts, as a larger file has
    body += chunk(b'IDAT', idat[:len(idat) // 2]) + chunk(b'IDAT', idat[len(idat) // 2:])
    data = SIGNATURE + body + chunk(b'IEND', b'')
    if spoil == 'crc':
        at = data.index(b'IDAT') + 6
        data = data[:at] + bytes([data[at] ^ 0x40]) + data[at + 1:]
    elif spoil == 'cut':
        data = data[:len(data) - 20]
    return data


def rgb(rows):
    return png(rows, 2, 8)


# ---- the pictures ----

PLATE, EDGE, KEY, LIT = (18, 22, 38), (78, 92, 132), (214, 222, 240), (255, 198, 64)


def scaled(cells, cell):
    """A grid of colors as pixels, `cell` pixels a cell"""
    return [[c for c in row for _ in range(cell)] for row in cells for _ in range(cell)]


def icon_cells(n=16):
    """An icon on an n grid: a plate, a framed square, a lit corner of it"""
    cells = [[PLATE] * n for _ in range(n)]
    for y in range(n // 4, n - n // 4):
        for x in range(n // 4, n - n // 4):
            edge = y in (n // 4, n - n // 4 - 1) or x in (n // 4, n - n // 4 - 1)
            cells[y][x] = EDGE if edge else KEY
    cells[n // 4 + 1][n // 4 + 1] = LIT
    return cells


def many_colors(n, count):
    """An icon on an n grid with `count` colors, the plate among them"""
    cells = [[PLATE] * n for _ in range(n)]
    for i in range(count - 1):
        cells[1 + i // (n - 2)][1 + i % (n - 2)] = (40 + 5 * i, 255 - 4 * i, (97 * i) % 256)
    return cells


def kind_png(kind):
    good = scaled(icon_cells(), 16)
    if kind == 'good':
        return rgb(good)
    if kind == 'grid64':
        return rgb(scaled(icon_cells(64), 1))
    if kind == 'grid24':
        return rgb(scaled(icon_cells(24), 5))
    if kind == 'largest':
        return rgb(scaled(icon_cells(64), 16))          # 1024 pixels a side
    if kind == 'too-large':
        return rgb(scaled(icon_cells(16), 65))          # 1040
    if kind == 'bomb':
        return png(good, 2, 8, spoil='bomb')
    if kind == 'padded':
        return png(good, 2, 8, spoil='padded')
    if kind == 'colors32':
        return rgb(scaled(many_colors(16, 32), 4))
    if kind == 'offgrid-size':
        return rgb(scaled(icon_cells(20), 5))           # 100 pixels a side
    if kind == 'offgrid-cell':
        rows = [list(r) for r in good]
        rows[130][77] = LIT                             # one pixel of a cell
        return rgb(rows)
    if kind == 'offgrid-shift':
        # The same art moved three pixels: no cell is whole any more
        return rgb([r[3:] + r[:3] for r in good][3:] + [[PLATE] * 256] * 3)
    if kind == 'tall':
        return rgb(good[:128])
    if kind == 'colors40':
        return rgb(scaled(many_colors(16, 40), 16))
    if kind == 'corners':
        cells = icon_cells()
        cells[15][15] = EDGE
        return rgb(scaled(cells, 16))
    if kind == 'lace-palette':
        colors = [PLATE, EDGE, KEY, LIT]
        return png([[(colors.index(c),) for c in r] for r in good], 3, 2, filt=5, lace=True, palette=colors)
    if kind == 'damaged':
        return png(good, 2, 8, spoil='crc')
    if kind == 'not-png':
        return b'GIF89a' + bytes(64)
    if kind.startswith('shot-'):
        w, h = (int(v) for v in kind[5:].split('x'))
        return rgb([[PLATE] * w for _ in range(h)])
    raise SystemExit('sdk-zyper-check.py: no picture "%s"' % kind)


# ---- the reader, held to what was written ----

fails = 0


def check(ok, what):
    global fails
    print('  %s %s' % ('ok  ' if ok else 'FAIL', what))
    if not ok:
        fails += 1


def pattern(w, h, colors):
    """A picture with no two rows alike, of `colors` in turn"""
    return [[colors[(x * 7 + y * 13 + (x * y) % 5) % len(colors)] for x in range(w)] for y in range(h)]


def check_reader():
    m = reader()
    print('a PNG read back as it was written')
    sizes = ((1, 1), (13, 7), (8, 8), (33, 17))
    full = [(0, 0, 0), (255, 255, 255), PLATE, EDGE, KEY, LIT, (1, 2, 3), (250, 128, 7)]

    def same(what, data, want):
        try:
            w, h, got = m.pixels(data)
        except m.Bad as e:
            print('       %s: refused (%s)' % (what, e))
            return False
        return (w, h) == (len(want[0]), len(want)) and got == want

    for filt, name in ((0, 'no filter'), (1, 'sub'), (2, 'up'), (3, 'average'), (4, 'paeth'), (5, 'each in turn')):
        ok = True
        for lace in (False, True):
            for w, h in sizes:
                rows = pattern(w, h, full)
                ok = same('rgb', png(rows, 2, 8, filt, lace), [[p + (255,) for p in r] for r in rows]) and ok
                rgba = [[p + ((x * 37 + y) % 256,) for x, p in enumerate(r)] for y, r in enumerate(rows)]
                ok = same('rgba', png(rgba, 6, 8, filt, lace), rgba) and ok
                deep = [[tuple(v * 257 for v in p) for p in r] for r in rows]
                ok = same('rgb16', png(deep, 2, 16, filt, lace), [[p + (65535,) for p in r] for r in deep]) and ok
                deepa = [[p + (65535 - 3 * x,) for x, p in enumerate(r)] for r in deep]
                ok = same('rgba16', png(deepa, 6, 16, filt, lace), deepa) and ok
        check(ok, 'color and color with alpha, 8 and 16 bits, %s, whole and interlaced, at four sizes' % name)

    ok = True
    for depth in (1, 2, 4, 8, 16):
        top = (1 << depth) - 1
        grays = [(v,) for v in sorted({0, top, top // 3, top // 2, min(top, 5)})]
        for lace in (False, True):
            for w, h in sizes:
                rows = pattern(w, h, grays)
                want = [[(p[0], p[0], p[0], top) for p in r] for r in rows]
                ok = same('gray', png(rows, 0, depth, 5, lace), want) and ok
                # A color key: one gray is see-through
                key = grays[-1][0]
                want = [[(p[0], p[0], p[0], 0 if p[0] == key else top) for p in r] for r in rows]
                ok = same('gray key', png(rows, 0, depth, 5, lace, trns=struct.pack('>H', key)), want) and ok
    check(ok, 'gray at 1, 2, 4, 8 and 16 bits, with and without a see-through gray')
    ok = True
    for depth in (8, 16):
        top = (1 << depth) - 1
        for w, h in sizes:
            rows = [[(v[0] * top // 255, (x * 5) % (top + 1)) for x, v in enumerate(r)] for r in pattern(w, h, full)]
            want = [[(p[0], p[0], p[0], p[1]) for p in r] for r in rows]
            ok = same('gray alpha', png(rows, 4, depth, 5, True), want) and ok
    check(ok, 'gray with alpha at 8 and 16 bits')
    ok = True
    for depth in (1, 2, 4, 8):
        colors = full[:min(len(full), 1 << depth)]
        for lace in (False, True):
            for w, h in sizes:
                rows = pattern(w, h, [(i,) for i in range(len(colors))])
                want = [[colors[p[0]] + (255,) for p in r] for r in rows]
                ok = same('palette', png(rows, 3, depth, 5, lace, palette=colors), want) and ok
                want = [[colors[p[0]] + (9 if p[0] == 0 else 255,) for p in r] for r in rows]
                ok = same('palette alpha', png(rows, 3, depth, 5, lace, palette=colors, trns=b'\x09'), want) and ok
    check(ok, 'a palette at 1, 2, 4 and 8 bits, with and without a see-through color')
    rows = pattern(13, 7, full)
    want = [[p + (0 if p == KEY else 255,) for p in r] for r in rows]
    check(same('rgb key', png(rows, 2, 8, 5, trns=struct.pack('>3H', *KEY)), want), 'a see-through color of a color picture')

    print('a file that is no picture, refused in words')

    def refused(what, data, words):
        try:
            m.pixels(data)
        except m.Bad as e:
            check(words in str(e), '%s: "%s"' % (what, e))
            return
        except Exception as e:  # noqa: BLE001 - any other end is the reader's fault
            check(False, '%s: the reader fell over (%r)' % (what, e))
            return
        check(False, '%s: read' % what)

    rows = pattern(13, 7, full)
    refused('not a PNG', b'GIF89a' + bytes(40), 'not a PNG')
    refused('nothing', b'', 'not a PNG')
    refused('cut short', png(rows, 2, 8, spoil='cut'), 'cut short')
    refused('a damaged part', png(rows, 2, 8, spoil='crc'), 'damaged')
    refused('a filter PNG does not have', png(rows, 2, 8, spoil='filter'), 'filter')
    refused('a color its palette lacks', png([[(3,)] * 4] * 4, 3, 2, palette=full[:2]), 'palette')
    refused('a palette picture with no palette', png([[(1,)] * 4] * 4, 3, 2), 'no palette')
    whole = png(rows, 2, 8)
    for n in range(0, len(whole), 7):
        try:
            m.pixels(whole[:n])
            check(False, 'the first %d bytes of a PNG: read' % n)
            break
        except m.Bad:
            pass
        except Exception as e:  # noqa: BLE001
            check(False, 'the first %d bytes of a PNG: the reader fell over (%r)' % (n, e))
            break
    else:
        check(True, 'every start of a PNG that is not the whole of it')
    huge = SIGNATURE + chunk(b'IHDR', struct.pack('>IIBBBBB', 60000, 60000, 8, 2, 0, 0, 0)) + \
        chunk(b'IDAT', zlib.compress(bytes(64))) + chunk(b'IEND', b'')
    refused('a picture that says it is 60000 pixels a side', huge, 'at most')

    print('pixel data held to the length the header gives')
    for lace in (False, True):
        how = 'interlaced' if lace else 'whole'
        refused('a row more than its size says, %s' % how, png(rows, 2, 8, 5, lace, spoil='more'), 'more pixels than its size says')
        refused('a row fewer, %s' % how, png(rows, 2, 8, 5, lace, spoil='short'), 'cut short')
    refused('pixel data with its end gone', png(rows, 2, 8, spoil='unended'), 'cut short')
    refused('bytes after the pixel data', png(rows, 2, 8, spoil='after'), 'more after its pixels')
    refused('64 MB of pixel data in a picture of 13 x 7', png(rows, 2, 8, spoil='bomb'), 'more pixels than its size says')
    # The same, counted: no call inflates more than a byte past the length
    most = []

    real = zlib.decompressobj

    class Counted:
        def __init__(self):
            self.d = real()

        def decompress(self, data, max_length=0):
            out = self.d.decompress(data, max_length)
            most.append((max_length, len(out)))
            return out

        def __getattr__(self, name):
            return getattr(self.d, name)

    bomb = png(rows, 2, 8, spoil='bomb')
    zlib.decompressobj = Counted
    try:
        m.pixels(bomb)
    except m.Bad:
        pass
    finally:
        zlib.decompressobj = real
    want = 7 * (13 * 3 + 1)
    check(most == [(want + 1, want + 1)], 'of those 64 MB, %d bytes are inflated: the %d the header gives and one' % (want + 1, want))
    # Larger than the largest icon: refused by its header, its data never read
    big = SIGNATURE + chunk(b'IHDR', struct.pack('>IIBBBBB', m.MOST_SIDE + 16, m.MOST_SIDE + 16, 8, 2, 0, 0, 0)) + \
        chunk(b'IDAT', b'not pixel data at all') + chunk(b'IEND', b'')
    refused('a picture 16 pixels larger than the largest icon, its data no data', big, 'an icon is 1024 a side at most')
    check(m.MOST_SIDE == max(m.GRIDS) * m.MOST_SCALE == 1024, 'the largest icon is the largest grid at its largest scale: 64 at 16, 1024 pixels')

    print('the icon rule')
    with tempfile.TemporaryDirectory() as d:
        def icon(kind):
            p = Path(d) / 'icon.png'
            p.write_bytes(kind_png(kind))
            return m.icon(str(p))

        for kind, says in (('largest', '1024 x 1024, a 64 grid at 16 pixels a cell, 4 colors'),
                           ('good', '256 x 256, a 16 grid at 16 pixels a cell, 4 colors'),
                           ('grid64', '64 x 64, a 64 grid at 1 pixel a cell, 4 colors'),
                           ('grid24', '120 x 120, a 24 grid at 5 pixels a cell, 4 colors'),
                           ('colors32', '64 x 64, a 16 grid at 4 pixels a cell, 32 colors'),
                           ('lace-palette', '256 x 256, a 16 grid at 16 pixels a cell, 4 colors')):
            bad, good = icon(kind)
            check(not bad and good == says, '%s: %s' % (kind, good if not bad else bad))
        for kind, says in (('offgrid-size', '100 pixels a side is not a whole-number scale'),
                           ('offgrid-cell', 'a cell of it has more than one color'),
                           ('offgrid-shift', 'a cell of it has more than one color'),
                           ('tall', '256 x 128 pixels is not square'),
                           ('colors40', '40 colors, more than 32'),
                           ('corners', 'its four corners are not one color')):
            bad, _ = icon(kind)
            check(len(bad) == 1 and says in bad[0], '%s: %s' % (kind, bad))
        cells = many_colors(16, 40)
        cells[0][0] = LIT
        (Path(d) / 'icon.png').write_bytes(rgb(scaled(cells, 16)))
        bad, _ = m.icon(str(Path(d) / 'icon.png'))
        check(len(bad) == 2, 'an icon that breaks two parts of it is told both: %s' % bad)

        def icon_says(what, words):
            try:
                bad, _ = m.icon(str(Path(d) / 'icon.png'))
                check(False, '%s: read (%s)' % (what, bad))
            except m.Bad as e:
                check(words in str(e), '%s: "%s"' % (what, e))

        for kind, words in (('too-large', 'an icon is 1024 a side at most'),
                            ('bomb', 'more pixels than its size says'),
                            ('padded', 'and an icon is 262144 at most')):
            (Path(d) / 'icon.png').write_bytes(kind_png(kind))
            icon_says('an icon that is %s' % kind, words)
        (Path(d) / 'real.png').write_bytes(kind_png('good'))
        os.remove(Path(d) / 'icon.png')
        os.symlink('real.png', Path(d) / 'icon.png')
        icon_says('an icon that is a link to a good one', 'it is a link, not a file')
        os.remove(Path(d) / 'icon.png')
        os.mkfifo(Path(d) / 'icon.png')
        icon_says('an icon that is a fifo (not waited on)', 'it is a fifo, not a file')
        os.remove(Path(d) / 'icon.png')

        print('a program')
        p = Path(d) / 'p'
        for machine, search, tag, want in (
                ('aarch64', '$ORIGIN/../../lib/aarch64', 'runpath', ('aarch64', True, ['$ORIGIN/../../lib/aarch64'], ['libzyper.so.1'], False)),
                ('aarch64', '$ORIGIN/../../lib/aarch64:/usr/local/lib', 'rpath',
                 ('aarch64', True, ['$ORIGIN/../../lib/aarch64', '/usr/local/lib'], ['libzyper.so.1'], False)),
                ('aarch64', None, 'runpath', ('aarch64', True, [], ['libzyper.so.1'], False)),
                ('x86-64', None, 'runpath', ('x86-64', False, [], [], False))):
            p.write_bytes(elf(machine, search, tag))
            got = m.elf(str(p))
            check(got == want, 'an ELF for %s, its search path %s: %s' % (machine, search, got))
        p.write_bytes(elf('aarch64', '$ORIGIN', 'runpath', ('libc.so.6', 'libSDL2-2.0.so.0', 'libown.so.1')))
        check(m.elf(str(p)) == ('aarch64', True, ['$ORIGIN'], ['libc.so.6', 'libSDL2-2.0.so.0', 'libown.so.1'], False),
              'the libraries a program needs are read by name, in their order')
        p.write_bytes(elf('aarch64', '$ORIGIN', 'runpath', ('libc.so.6',), ('SDL_Init', 'dlopen', 'dlsym')))
        check(m.elf(str(p))[4] is True, 'a program that names dlopen among its calls can open a library while it runs')
        p.write_bytes(elf('aarch64', '$ORIGIN', 'runpath', ('libc.so.6',), ('my_dlopen', 'dlopener', 'fdlopen')))
        check(m.elf(str(p))[4] is False, 'and one whose names only have "dlopen" inside them cannot')
        names = m.level_libraries()
        check({'libc.so.6', 'libm.so.6', 'libSDL2-2.0.so.0', 'libSDL2_ttf-2.0.so.0', 'libzyper.so.1'} <= names and
              not any(n.startswith('#') or ' ' in n or '/' in n for n in names),
              'the level\'s list (sdk/abi/needed-1.txt) has the C library, SDL2 and libzyper, each a plain name: %d names' % len(names))
        ok = all(m.inside(e, 'bin/aarch64') for e in ('$ORIGIN', '$ORIGIN/../../lib/aarch64', '${ORIGIN}/../x', '$ORIGIN/./a/..'))
        check(ok, 'a search path at $ORIGIN and inside the pack is inside it')
        ok = not any(m.inside(e, 'bin/aarch64') for e in (
            '', '.', '/usr/lib', 'lib', '$ORIGIN/../../..', '$ORIGIN/../../../lib', '$ORIGINAL/x', '$ORIGIN/$LIB',
            '$ORIGIN/../../lib/../../../etc'))
        check(ok, 'and one that leaves it, or starts anywhere else, is not')

        def elf_says(what, data, words):
            p.write_bytes(data)
            try:
                check(False, '%s: read (%s)' % (what, (m.elf(str(p)),)))
            except m.Bad as e:
                check(words in str(e), '%s: "%s"' % (what, e))

        good = elf('aarch64', '$ORIGIN/../../lib/aarch64')
        # The dynamic part's size, in its program header: 1 TB
        at = 64 + 56 + 32
        elf_says('a program whose dynamic section says it is 1 TB', good[:at] + struct.pack('<Q', 1 << 40) + good[at + 8:],
                 'more than any program has')
        elf_says('a program whose headers are no ELF64 ones', good[:54] + struct.pack('<H', 9999) + good[56:], 'no ELF64 ones')
        elf_says('a program cut in its headers', good[:100], 'cut short')

        print('entries that are no file and no folder')
        root = Path(d) / 'app'
        (root / 'data' / 'deep').mkdir(parents=True)
        (root / 'bin' / 'aarch64').mkdir(parents=True)
        (root / 'other').mkdir()
        (root / 'zyper.manifest').write_text('zyper-pack 1\n')
        (root / 'data' / 'level.txt').write_text('one\n')
        (root / 'bin' / 'aarch64' / 'app').write_bytes(good)
        check(m.not_plain(str(root)) == [] and m.programs(str(root)) == ([], 1, []), 'a folder of files and folders: none')
        os.symlink('/etc/hosts', root / 'data' / 'hosts.txt')
        os.symlink('/tmp', root / 'data' / 'deep' / 'tmp')
        os.mkfifo(root / 'bin' / 'aarch64' / 'pipe')
        os.symlink('/etc', root / 'other' / 'etc')
        # A folder's own entries before its folders' ones
        want = ['bin/aarch64/pipe: it is a fifo: a pack holds files and folders alone',
                'data/hosts.txt: it is a link: a pack holds files and folders alone',
                'data/deep/tmp: it is a link: a pack holds files and folders alone']
        got = m.not_plain(str(root), ['zyper.manifest', 'icon.png', 'data', 'bin'])
        check(got == want, 'a link to a file, a link to a folder and a fifo, under the names asked about: %s' % got)
        got = m.not_plain(str(root))
        check(got == want + ['other/etc: it is a link: a pack holds files and folders alone'], 'and under every name, with none asked')
        os.remove(root / 'zyper.manifest')
        os.symlink('data/level.txt', root / 'zyper.manifest')
        check(m.not_plain(str(root), ['zyper.manifest']) == ['zyper.manifest: it is a link: a pack holds files and folders alone'],
              'a name asked about that is itself a link')
        bad, count, _ = m.programs(str(root))
        check(count == 0 and len(bad) == 5 and all('a pack holds files and folders alone' in b for b in bad),
              'and the programs are not opened while there is one (a fifo is not waited on)')

    print("a pack's own list")
    day = '2026-12-22 17:12'

    def line(mode, size, path):
        return '%s 0/0 %s %s %s' % (mode, str(size).rjust(21), day, path)

    clean = [line('drwxr-xr-x', 113, 'squashfs-root'), line('-rw-r--r--', 1066, 'squashfs-root/LICENSE'),
             line('drwxr-xr-x', 30, 'squashfs-root/bin'), line('drwxr-xr-x', 33, 'squashfs-root/bin/aarch64'),
             line('-rwxr-xr-x', 13728, 'squashfs-root/bin/aarch64/an app'), line('-rw-r--r--', 296, 'squashfs-root/zyper.manifest')]
    check(m.listing(clean, 10 ** 9) == ([], 6, 1066 + 13728 + 296), 'files and folders: how many, and the files\' bytes together')
    # As unsquashfs 4.6.1 lists them
    odd = clean + ['brw------- 0/0                   8,  0 %s squashfs-root/blk' % day,
                   line('-rwxr-sr-x', 2, 'squashfs-root/d/g'), line('-rwsr-xr-x', 2, 'squashfs-root/d/prog'),
                   line('-rwSr--r--', 2, 'squashfs-root/d/data'),
                   'crw-r--r-- 0/0                   1,  3 %s squashfs-root/dev' % day,
                   line('lrwxrwxrwx', 1, 'squashfs-root/dlink -> d'), line('prw-r--r--', 0, 'squashfs-root/fifo'),
                   line('lrwxrwxrwx', 10, 'squashfs-root/link -> /etc/hosts'), line('srwxr-xr-x', 0, 'squashfs-root/sock')]
    bad, _, _ = m.listing(odd, 10 ** 9)
    want = ['blk: it is a device: a pack holds files and folders alone', 'd/g: it has the setuid or setgid bit',
            'd/prog: it has the setuid or setgid bit', 'd/data: it has the setuid or setgid bit',
            'dev: it is a device: a pack holds files and folders alone', 'dlink: it is a link: a pack holds files and folders alone',
            'fifo: it is a fifo: a pack holds files and folders alone', 'link: it is a link: a pack holds files and folders alone',
            'sock: it is a socket: a pack holds files and folders alone']
    check(bad == want, 'a setuid file, a setgid one, a link, a device, a fifo and a socket, each by its name')
    if bad != want:
        print('       %s' % bad)
    bad, _, _ = m.listing(clean + [line('-rw-r--r--', 10 ** 9, 'squashfs-root/data/big')], 10 ** 9)
    check(bad == ['its files are %d bytes together once laid out, and 1000000000 is the most' % (10 ** 9 + 15090)],
          'more bytes together than the most: %s' % bad)
    bad, _, _ = m.listing(clean + [line('-rw-r--r--', 10 ** 9 - 15090, 'squashfs-root/data/big')], 10 ** 9)
    check(bad == [], 'and exactly the most is taken')
    for what, junk in (('a line that is no entry', 'Parallel unsquashfs: Using 16 processors'),
                       ('a name with a line break in it', 'of-a-name'),
                       ('an entry outside the pack\'s own folder', line('-rw-r--r--', 2, '/etc/passwd')),
                       ('a size that is no number', line('-rw-r--r--', '-5', 'squashfs-root/x'))):
        bad, _, _ = m.listing(clean + [junk], 10 ** 9)
        check(len(bad) == 1 and 'cannot be read' in bad[0], '%s: %s' % (what, bad))
    many = (line('-rw-r--r--', 0, 'squashfs-root/f%d' % i) for i in range(m.MOST_ENTRIES + 1))
    bad, _, _ = m.listing(many, 10 ** 9)
    check(bad == ['it holds more than %d files and folders' % m.MOST_ENTRIES], 'more entries than the most: %s' % bad)


# ---- a small ELF ----

def elf(machine, search=None, tag='runpath', needs=('libzyper.so.1',), names=()):
    """An ELF64 program: its header, one loaded part that is the whole
    file, and a dynamic section with its needed libraries and a search path"""
    code = {'aarch64': 183, 'x86-64': 62}[machine]
    strings, entries = b'\0', []
    for name in needs:
        entries.append((1, len(strings)))               # DT_NEEDED
        strings += name.encode() + b'\0'
    at_search = len(strings)
    if search is not None:
        strings += search.encode() + b'\0'
    for name in names:                                  # what it calls, by name
        strings += name.encode() + b'\0'
    ehsize, phsize = 64, 56
    dyn_off = ehsize + 2 * phsize
    if search is not None:
        entries.append((29 if tag == 'runpath' else 15, at_search))
    str_off = dyn_off + 16 * (len(entries) + 3)
    entries += [(5, str_off), (10, len(strings)), (0, 0)]   # DT_STRTAB, DT_STRSZ, DT_NULL
    dyn = b''.join(struct.pack('<qQ', t, v) for t, v in entries)
    size = str_off + len(strings)
    head = b'\x7fELF' + bytes([2, 1, 1, 0]) + bytes(8) + struct.pack(
        '<HHIQQQIHHHHHH', 3, code, 1, 0, ehsize, 0, 0, ehsize, phsize, 2, 0, 0, 0)
    load = struct.pack('<IIQQQQQQ', 1, 5, 0, 0, 0, size, size, 0x1000)
    dynamic = struct.pack('<IIQQQQQQ', 2, 6, dyn_off, dyn_off, dyn_off, len(dyn), len(dyn), 8)
    return head + load + dynamic + dyn + strings


def main(argv):
    if argv[1:] == ['reader']:
        check_reader()
        print('zyper-read: %d failed' % fails)
        return 1 if fails else 0
    if len(argv) == 4 and argv[1] == 'png':
        Path(argv[3]).write_bytes(kind_png(argv[2]))
        return 0
    if len(argv) in (4, 5, 6, 7, 8) and argv[1] == 'elf' and argv[3] in ('aarch64', 'x86-64'):
        Path(argv[2]).write_bytes(elf(argv[3], argv[4] if len(argv) > 4 else None, argv[5] if len(argv) > 5 else 'runpath',
                                      tuple(argv[6].split(',')) if len(argv) > 6 else ('libzyper.so.1',),
                                      tuple(argv[7].split(',')) if len(argv) > 7 else ()))
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))

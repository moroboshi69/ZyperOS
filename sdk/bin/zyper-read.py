#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""What `zyper check` reads that a shell cannot: a PNG, an ELF program, a
folder's entries and a pack's own list of what it holds.

    zyper-read.py icon FILE        the icon rule: the picture in a line and 0,
                                   or what it breaks, a line each, and 1
    zyper-read.py shot FILE        a picture of the app: its size, or why not
    zyper-read.py entries ROOT [NAME...]
                                   every entry under ROOT (or under its
                                   entries NAME, those that are there) is a
                                   file or a folder: no link, device, fifo or
                                   socket. Nothing is opened to find out.
    zyper-read.py programs ROOT    every file of a pack laid out at ROOT: the
                                   same, then no setuid or setgid bit, and
                                   each program and library under bin/ and
                                   lib/ an aarch64 ELF that looks for its
                                   libraries inside the pack alone
    zyper-read.py listing FILE MOST
                                   FILE is what `unsquashfs -lln PACK` said:
                                   every entry a file or a folder, none with
                                   the setuid or setgid bit, and the files no
                                   more than MOST bytes together

What it reads was written by a stranger, in a pack above all. So a file is
opened only once it is known to be a plain file, never through a link, and
read up to a size; a PNG's pixels are inflated up to the length its header
gives and no further; an ELF is read at its header, its program headers and
its dynamic section, each up to a size; and a pack is not laid out before
its own list has been held to the rules here.

The icon rule (docs/apps.md, "The pack"): pixel art on a flat plate, a square
PNG that is a whole-number scale of a 16, 24, 32, 48 or 64 grid, at most 32
colors, its four corners one color. "A whole-number scale of a grid" is read
as it is drawn: the picture is N cells a side, each cell a square of whole
pixels in one color. A photograph of 256 pixels is no 16 grid.

It needs Python alone. A PNG is read with zlib and struct: every color type
and bit depth, every row filter, interlaced or not, a palette's and a color
key's transparency.
"""
import os
import re
import stat
import struct
import sys
import zlib

GRIDS = (16, 24, 32, 48, 64)
MOST_COLORS = 32
# The largest icon: the largest grid, at 16 pixels a cell. One that says it is
# larger is refused by its header, before a byte of it is inflated.
MOST_SCALE = 16
MOST_SIDE = max(GRIDS) * MOST_SCALE
# The most bytes of an icon's file: what the handheld copies out of a pack
# for the shelf, and no more (256 KB; pixel art of 32 colors is a few KB)
ICON_MOST = 256 * 1024
SHOT_SIZES = ((640, 480), (1024, 768))
# And of a picture's: 1024 x 768 with nothing saved by its compression
SHOT_MOST = 8 * 1024 * 1024
# How many entries of a pack are listed before it is not a pack
MOST_ENTRIES = 65536
SIGNATURE = b'\x89PNG\r\n\x1a\n'
# Samples a pixel, by color type
CHANNELS = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}
DEPTHS = {0: (1, 2, 4, 8, 16), 2: (8, 16), 3: (1, 2, 4, 8), 4: (8, 16), 6: (8, 16)}
# Adam7's seven passes: the first column and row, and the step each way
ADAM7 = ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2))
ONLY_PLAIN = 'a pack holds files and folders alone'


class Bad(Exception):
    """What is wrong with a file, as a sentence"""


# ---- files and folders, opened only as what they are ----

def kind_of(mode):
    """What an entry that is no file and no folder is, in words"""
    if stat.S_ISLNK(mode):
        return 'a link'
    if stat.S_ISCHR(mode) or stat.S_ISBLK(mode):
        return 'a device'
    if stat.S_ISFIFO(mode):
        return 'a fifo'
    if stat.S_ISSOCK(mode):
        return 'a socket'
    return 'no file'


def open_plain(path):
    """`path` open for reading, and its size: a plain file, not through a
    link, and never waited on as a fifo is"""
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    try:
        st = os.fstat(fd)
        if not stat.S_ISREG(st.st_mode):
            raise Bad('it is %s, not a file' % kind_of(st.st_mode))
        return os.fdopen(fd, 'rb'), st.st_size
    except BaseException:
        os.close(fd)
        raise


def read_plain(path, most, what):
    """A plain file's bytes, `most` of them at most"""
    try:
        f, size = open_plain(path)
    except OSError as e:
        if stat.S_ISLNK(os.lstat(path).st_mode):
            raise Bad('it is a link, not a file')
        raise e
    with f:
        if size > most:
            raise Bad('the file is %d bytes, and %s is %d at most' % (size, what, most))
        data = f.read(most + 1)
    if len(data) > most:
        raise Bad('the file is more than %d bytes, the most of %s' % (most, what))
    return data


def walk(root, names=None):
    """Every entry under `root`, or under its entries `names` (those that are
    there), as (its path from root, its lstat), in the names' order and
    through no link. Nothing is opened but folders."""
    if names is None:
        todo = ['']
    else:
        todo = []
        for name in sorted(names, reverse=True):
            try:
                st = os.lstat(os.path.join(root, name))
            except FileNotFoundError:
                continue
            if stat.S_ISDIR(st.st_mode):
                todo.append(name)
            else:
                yield name, st
    while todo:
        rel = todo.pop()
        if rel:
            yield rel, os.lstat(os.path.join(root, rel))
        with os.scandir(os.path.join(root, rel)) as it:
            entries = sorted(it, key=lambda e: e.name, reverse=True)
        files = []
        for e in entries:
            path = rel + '/' + e.name if rel else e.name
            st = e.stat(follow_symlinks=False)
            if stat.S_ISDIR(st.st_mode):
                todo.append(path)
            else:
                files.append((path, st))
        for path, st in reversed(files):
            yield path, st


def not_plain(root, names=None):
    """The entries that are neither a file nor a folder, a sentence each"""
    return ['%s: it is %s: %s' % (rel, kind_of(st.st_mode), ONLY_PLAIN)
            for rel, st in walk(root, names)
            if not stat.S_ISREG(st.st_mode) and not stat.S_ISDIR(st.st_mode)]


# ---- a PNG ----

def chunks(data):
    """A PNG's chunks as (kind, body), each one's CRC checked"""
    if data[:8] != SIGNATURE:
        raise Bad('it is not a PNG')
    at, got = 8, []
    while at < len(data):
        if at + 8 > len(data):
            raise Bad('it is cut short')
        n, kind = struct.unpack('>I4s', data[at:at + 8])
        if at + 12 + n > len(data):
            raise Bad('it is cut short')
        body = data[at + 8:at + 8 + n]
        crc, = struct.unpack('>I', data[at + 8 + n:at + 12 + n])
        if zlib.crc32(kind + body) & 0xffffffff != crc:
            raise Bad('a part of it (%s) is damaged' % kind.decode('latin-1'))
        got.append((kind, body))
        at += 12 + n
        if kind == b'IEND':
            break
    if not got or got[0][0] != b'IHDR' or len(got[0][1]) != 13:
        raise Bad('it has no header')
    if got[-1][0] != b'IEND':
        raise Bad('it is cut short')
    return got


def header(got):
    w, h, depth, color, comp, filt, lace = struct.unpack('>IIBBBBB', got[0][1])
    if w == 0 or h == 0:
        raise Bad('it has no pixels')
    if color not in CHANNELS or depth not in DEPTHS[color] or comp != 0 or filt != 0 or lace not in (0, 1):
        raise Bad('its header is no PNG header')
    return w, h, depth, color, lace


def unfilter(raw, at, rows, stride, bpp):
    """`rows` rows of `stride` bytes at raw[at:], their filters undone"""
    out, prev = [], bytes(stride)
    for _ in range(rows):
        if at + 1 + stride > len(raw):
            raise Bad('its pixels are cut short')
        kind = raw[at]
        line = bytearray(raw[at + 1:at + 1 + stride])
        at += 1 + stride
        if kind == 1:
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 255
        elif kind == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 255
        elif kind == 3:
            for i in range(stride):
                left = line[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + ((left + prev[i]) >> 1)) & 255
        elif kind == 4:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        elif kind != 0:
            raise Bad('a row has a filter PNG does not have')
        prev = bytes(line)
        out.append(prev)
    return out, at


def samples(line, w, depth, channels):
    """A row's samples as numbers: `w` pixels of `channels` each"""
    n = w * channels
    if depth == 8:
        return list(line[:n])
    if depth == 16:
        return list(struct.unpack('>%dH' % n, line[:2 * n]))
    out, mask = [], (1 << depth) - 1
    for i in range(n):
        byte = line[(i * depth) >> 3]
        out.append((byte >> (8 - depth - ((i * depth) & 7))) & mask)
    return out


def inflate(data, expected):
    """A PNG's pixel data inflated: `expected` bytes, the length its header
    gives. No more is ever inflated than one byte past that, whatever the
    data says it holds."""
    d = zlib.decompressobj()
    try:
        raw = d.decompress(data, expected + 1)
    except zlib.error:
        raise Bad('its pixels are damaged')
    if len(raw) > expected or d.unconsumed_tail:
        raise Bad('it holds more pixels than its size says')
    if not d.eof or len(raw) < expected:
        raise Bad('its pixels are cut short')
    if d.unused_data:
        raise Bad('there is more after its pixels than a PNG has')
    return raw


def pixels(data):
    """A PNG's picture: (w, h, rows), a row a list of (r, g, b, a) as the
    file's own numbers (0 to 255, or to 65535 at 16 bits; a gray or a
    palette's color as its red, green and blue)"""
    got = chunks(data)
    w, h, depth, color, lace = header(got)
    if w > MOST_SIDE or h > MOST_SIDE:
        raise Bad('it is %d x %d pixels, and an icon is %d a side at most (a %d grid at %d pixels a cell)'
                  % (w, h, MOST_SIDE, max(GRIDS), MOST_SCALE))
    palette = trns = None
    idat = []
    for kind, body in got[1:]:
        if kind == b'PLTE':
            if len(body) % 3 or not body:
                raise Bad('its palette is damaged')
            palette = [tuple(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif kind == b'tRNS':
            trns = body
        elif kind == b'IDAT':
            idat.append(body)
    if color == 3 and palette is None:
        raise Bad('it has no palette')
    channels = CHANNELS[color]
    # Each pass that has pixels: where it starts, its steps, its size and a
    # row's bytes. The data is each row and a byte before it for its filter.
    passes, expected = [], 0
    for x0, y0, dx, dy in (ADAM7 if lace else ((0, 0, 1, 1),)):
        pw = (w - x0 + dx - 1) // dx
        ph = (h - y0 + dy - 1) // dy
        if pw <= 0 or ph <= 0:
            continue
        stride = (pw * channels * depth + 7) // 8
        passes.append((x0, y0, dx, dy, pw, ph, stride))
        expected += ph * (stride + 1)
    raw = inflate(b''.join(idat), expected)
    bpp = max(1, channels * depth // 8)
    top = (1 << depth) - 1
    key = None
    if trns is not None and color == 0 and len(trns) >= 2:
        key = struct.unpack('>H', trns[:2])
    elif trns is not None and color == 2 and len(trns) >= 6:
        key = struct.unpack('>3H', trns[:6])

    def pixel(s):
        if color == 3:
            if s[0] >= len(palette):
                raise Bad('a pixel names a color its palette does not have')
            alpha = trns[s[0]] if trns is not None and s[0] < len(trns) else 255
            return palette[s[0]] + (alpha,)
        if color == 0:
            return (s[0], s[0], s[0], 0 if key == (s[0],) else top)
        if color == 2:
            return (s[0], s[1], s[2], 0 if key == tuple(s) else top)
        if color == 4:
            return (s[0], s[0], s[0], s[1])
        return tuple(s)

    rows = [[None] * w for _ in range(h)]
    at = 0
    for x0, y0, dx, dy, pw, ph, stride in passes:
        lines, at = unfilter(raw, at, ph, stride, bpp)
        for j, line in enumerate(lines):
            s = samples(line, pw, depth, channels)
            row = rows[y0 + j * dy]
            for i in range(pw):
                row[x0 + i * dx] = pixel(s[i * channels:(i + 1) * channels])
    return w, h, rows


def grid_of(rows, side):
    """The coarsest of the grids the picture is drawn on, or None: `side`
    pixels are N cells of whole pixels, and each cell is one color"""
    for n in GRIDS:
        if side % n:
            continue
        cell = side // n
        flat = True
        for cy in range(n):
            base = rows[cy * cell]
            want = [base[cx * cell] for cx in range(n) for _ in range(cell)]
            if any(rows[cy * cell + k] != want for k in range(cell)):
                flat = False
                break
        if flat:
            return n
    return None


def icon_rule(data):
    """What of the icon rule a PNG's bytes break, and the picture in a line
    when they break none of it"""
    w, h, rows = pixels(data)
    bad = []
    grid = None
    if w != h:
        bad.append('%d x %d pixels is not square' % (w, h))
    elif not any(w % n == 0 for n in GRIDS):
        bad.append('%d pixels a side is not a whole-number scale of a 16, 24, 32, 48 or 64 grid' % w)
    else:
        grid = grid_of(rows, w)
        if grid is None:
            bad.append('it is not drawn on a 16, 24, 32, 48 or 64 grid: a cell of it has more than one color')
    colors = {px for row in rows for px in row}
    if len(colors) > MOST_COLORS:
        bad.append('%d colors, more than %d' % (len(colors), MOST_COLORS))
    if len({rows[0][0], rows[0][-1], rows[-1][0], rows[-1][-1]}) != 1:
        bad.append('its four corners are not one color')
    if bad:
        return bad, None
    cell = w // grid
    return [], '%d x %d, a %d grid at %d pixel%s a cell, %d color%s' % (
        w, h, grid, cell, '' if cell == 1 else 's', len(colors), '' if len(colors) == 1 else 's')


def icon(path):
    return icon_rule(read_plain(path, ICON_MOST, 'an icon'))


def shot(path):
    w, h = header(chunks(read_plain(path, SHOT_MOST, 'a picture')))[:2]
    if (w, h) not in SHOT_SIZES:
        raise Bad('%d x %d pixels: a picture is 640 x 480 or 1024 x 768' % (w, h))
    return '%d x %d' % (w, h)


# ---- ELF ----

EM_AARCH64 = 183
PT_LOAD, PT_DYNAMIC = 1, 2
DT_NULL, DT_NEEDED, DT_STRTAB, DT_STRSZ, DT_RPATH, DT_RUNPATH = 0, 1, 5, 10, 15, 29
MACHINES = {3: 'x86', 40: 'arm, 32 bits', 62: 'x86-64', 183: 'aarch64', 243: 'RISC-V'}
# The most of a program's dynamic section and of one search path that is
# read: far past any program's own
DYNAMIC_MOST = 1024 * 1024
SEARCH_MOST = 4096
NEEDED_MOST = 256
# The most of a program's table of names that is read for the calls that
# open a library while the program runs
NAMES_MOST = 8 * 1024 * 1024
OPENERS = (b'dlopen', b'dlmopen')


def level_libraries():
    """The system's libraries an app may need without carrying them, by
    name: the level's own list (sdk/abi/needed-<level>.txt, which zyper
    names in ZYPER_NEEDED_LIST; level 1's beside this file with none). A
    line that begins with # says why, and is no name."""
    path = os.environ.get('ZYPER_NEEDED_LIST') or os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', 'abi', 'needed-1.txt')
    try:
        with open(path, encoding='utf-8') as f:
            names = set(line.strip() for line in f if line.strip() and not line.startswith('#'))
    except OSError as e:
        raise Bad('the list of the level\'s libraries cannot be read (%s): %s' % (path, e.strerror))
    if not names:
        raise Bad('the list of the level\'s libraries is empty (%s)' % path)
    return names


def is_elf(path):
    try:
        f, _ = open_plain(path)
    except (OSError, Bad):
        return False
    with f:
        return f.read(4) == b'\x7fELF'


def elf(path):
    """An ELF's (machine in words, is it aarch64, its library search paths,
    the libraries it needs by name, does it name a call that opens a
    library while it runs). Read where each part is, up to a size, and
    never whole."""
    f, _ = open_plain(path)
    with f:
        head = f.read(64)
        if len(head) < 64 or head[:4] != b'\x7fELF':
            raise Bad('it is not an ELF program')
        bits, order = head[4], head[5]
        machine, = struct.unpack('<H' if order == 1 else '>H', head[18:20])
        name = MACHINES.get(machine, 'machine %d' % machine)
        if bits != 2 or order != 1 or machine != EM_AARCH64:
            return name + ('' if machine != EM_AARCH64 else ', but not 64 bits little-endian'), False, [], [], False
        phoff, = struct.unpack('<Q', head[32:40])
        phentsize, phnum = struct.unpack('<HH', head[54:58])
        if phnum and phentsize != 56:
            raise Bad('its program headers are no ELF64 ones')
        f.seek(phoff)
        table = f.read(phentsize * phnum)
        if len(table) < phentsize * phnum:
            raise Bad('its program headers are cut short')
        loads, dynamic = [], None
        for i in range(phnum):
            kind, _, offset, vaddr, _, filesz = struct.unpack('<IIQQQQ', table[i * 56:i * 56 + 40])
            if kind == PT_LOAD:
                loads.append((vaddr, offset, filesz))
            elif kind == PT_DYNAMIC:
                dynamic = (offset, filesz)
        if not dynamic:
            return name, True, [], [], False
        offset, size = dynamic
        if size > DYNAMIC_MOST:
            raise Bad('its dynamic section is %d bytes, more than any program has' % size)
        f.seek(offset)
        section = f.read(size)
        if len(section) < size:
            raise Bad('its dynamic section is cut short')
        entries = []
        for at in range(0, size - 15, 16):
            tag, value = struct.unpack('<qQ', section[at:at + 16])
            if tag == DT_NULL:
                break
            entries.append((tag, value))
        strtab = None
        for tag, value in entries:
            if tag == DT_STRTAB:
                for vaddr, off, filesz in loads:
                    if vaddr <= value < vaddr + filesz:
                        strtab = off + value - vaddr
        paths, needed = [], []
        for tag, value in entries:
            if tag not in (DT_RPATH, DT_RUNPATH, DT_NEEDED):
                continue
            what = 'the name of a library it needs' if tag == DT_NEEDED else 'its library search path'
            if strtab is None:
                raise Bad('%s cannot be read' % what)
            f.seek(strtab + value)
            text = f.read(SEARCH_MOST)
            end = text.find(b'\0')
            if end < 0:
                raise Bad('%s cannot be read' % what)
            if tag == DT_NEEDED:
                if len(needed) >= NEEDED_MOST:
                    raise Bad('it needs more than %d libraries' % NEEDED_MOST)
                needed.append(text[:end].decode('utf-8', 'replace'))
            else:
                paths.extend(text[:end].decode('utf-8', 'replace').split(':'))
        # dlopen among its names: it can open a library no list here shows
        opens = False
        size = dict(entries).get(DT_STRSZ, 0)
        if strtab is not None and size:
            f.seek(strtab)
            table = b'\0' + f.read(min(size, NAMES_MOST))
            opens = any(b'\0' + word + b'\0' in table for word in OPENERS)
        return name, True, paths, needed, opens


def inside(entry, folder):
    """Whether a search path `entry` of a file in `folder` (its folder
    inside the pack, "bin/aarch64") stays inside the pack"""
    for origin in ('$ORIGIN', '${ORIGIN}'):
        if entry == origin or entry.startswith(origin + '/'):
            rest = entry[len(origin):]
            break
    else:
        return False
    depth = len([p for p in folder.split('/') if p])
    for part in rest.split('/'):
        if part in ('', '.'):
            continue
        if '$' in part:
            return False
        depth += -1 if part == '..' else 1
        if depth < 0:
            return False
    return True


def programs(root):
    """What of the program rules the pack at `root` breaks, how many
    programs and libraries it has, and which of them can open a library
    while they run. An entry that is no file and no folder is said first,
    and then no file is opened at all."""
    bad = not_plain(root)
    if bad:
        return bad, 0, []
    count, openers = 0, []
    try:
        promised = level_libraries()
    except Bad as e:
        return [str(e)], 0, []
    # What the pack carries itself: a file of its lib/, by its name
    carried = set(rel.rsplit('/', 1)[-1] for rel, st in walk(root)
                  if stat.S_ISREG(st.st_mode) and rel.startswith('lib/') and rel.count('/') >= 2)
    for rel, st in walk(root):
        if not stat.S_ISREG(st.st_mode):
            continue
        path = os.path.join(root, rel)
        if st.st_mode & (stat.S_ISUID | stat.S_ISGID):
            bad.append('%s: it has the setuid or setgid bit' % rel)
        top = rel.split('/')[0]
        if top not in ('bin', 'lib') or '/' not in rel:
            continue
        if not is_elf(path):
            if top == 'bin':
                bad.append('%s: it is not an ELF program' % rel)
            continue
        count += 1
        try:
            machine, good, paths, needed, opens = elf(path)
        except Bad as e:
            bad.append('%s: %s' % (rel, e))
            continue
        except (struct.error, IndexError, OverflowError, OSError):
            bad.append('%s: it is a damaged ELF program' % rel)
            continue
        if not good:
            bad.append('%s: it is built for %s, and the handhelds are aarch64' % (rel, machine))
            continue
        for entry in paths:
            if not inside(entry, os.path.dirname(rel)):
                bad.append('%s: it looks for libraries in "%s", outside the pack '
                           '(only $ORIGIN and below it)' % (rel, entry))
        for lib in needed:
            if lib not in promised and lib not in carried:
                bad.append('%s: it needs "%s", which its API level does not promise and the pack does not carry '
                           '(a library of the pack goes in lib/aarch64/)' % (rel, lib))
        if opens:
            openers.append(rel)
    return bad, count, openers


# ---- a pack's own list ----

# A line of `unsquashfs -lln`: the kind and the mode, the owner by number,
# the size (a device's two numbers), the day and the time, the path
LISTED = re.compile(r'^([-dlcbps])([-rwxsStT]{9}) \d+/\d+ +(\d+|\d+, *\d+) \d{4}-\d\d-\d\d \d\d:\d\d '
                    r'squashfs-root(?:/(.*))?$')
LISTED_KINDS = {'l': 'a link', 'c': 'a device', 'b': 'a device', 'p': 'a fifo', 's': 'a socket'}


def listing(lines, most):
    """What a pack's own list breaks, a sentence each, and when it breaks
    nothing how many entries it has and their files' bytes together. The
    modes are the image's own: laid out by anyone but root, a file has lost
    its setuid bit, and what is no file was made or was not."""
    bad, count, total = [], 0, 0
    for line in lines:
        line = line.rstrip('\n')
        m = LISTED.match(line)
        if not m:
            return ['its list of what it holds cannot be read ("%s")' % line[:60]], 0, 0
        kind, mode, size, rel = m.group(1), m.group(2), m.group(3), m.group(4) or '.'
        count += 1
        if count > MOST_ENTRIES:
            return ['it holds more than %d files and folders' % MOST_ENTRIES], 0, 0
        if kind in LISTED_KINDS:
            if kind == 'l':
                rel = rel.split(' -> ')[0]
            bad.append('%s: it is %s: %s' % (rel, LISTED_KINDS[kind], ONLY_PLAIN))
            continue
        if mode[2] in 'sS' or mode[5] in 'sS':
            bad.append('%s: it has the setuid or setgid bit' % rel)
        if kind == '-':
            total += int(size)
    if total > most:
        bad.append('its files are %d bytes together once laid out, and %d is the most' % (total, most))
    return bad, count, total


def main(argv):
    what = argv[1] if len(argv) > 1 else ''
    if not ((what in ('icon', 'shot', 'programs', 'openers') and len(argv) == 3) or (what == 'entries' and len(argv) >= 3) or
            (what == 'listing' and len(argv) == 4 and argv[3].isdigit())):
        print(__doc__, file=sys.stderr)
        return 2
    path = argv[2]
    try:
        if what == 'programs':
            bad, count, openers = programs(path)
            good = '%d aarch64 file%s under bin/ and lib/' % (count, '' if count == 1 else 's')
        elif what == 'openers':
            # The programs that can open a library while they run, a line each
            bad, count, openers = programs(path)
            if not bad:
                print('\n'.join(openers), end='\n' if openers else '')
                return 0
            good = ''
        elif what == 'entries':
            bad = not_plain(path, argv[3:] or None)
            good = 'files and folders alone'
        elif what == 'listing':
            with open(path, errors='replace') as f:
                bad, count, total = listing(f, int(argv[3]))
            good = '%d files and folders, %d bytes once laid out' % (count, total)
        elif what == 'icon':
            bad, good = icon(path)
        else:
            bad, good = [], shot(path)
        for b in bad:
            print(b)
        if not bad:
            print(good)
        return 1 if bad else 0
    except Bad as e:
        print(e)
        return 1
    except (struct.error, IndexError, OverflowError):
        print('it is damaged')
        return 1
    except OSError as e:
        print(e.strerror or str(e))
        return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))

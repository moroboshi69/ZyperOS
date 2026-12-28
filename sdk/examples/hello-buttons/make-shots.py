#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""An app's pictures for the store, taken from the app itself and written as
shots/1.png and shots/2.png. It is the same file beside every example of
the SDK: copy it beside an app of your own, with a shots.keys.

    python3 make-shots.py

The store shows one to five pictures of an app, `shots/1.png` up to
`shots/5.png`, each 640 x 480 or 1024 x 768 (docs/apps.md, "The pack").
These two are taken by a script for the buttons, shots.keys beside this
file (docs/script.md): it drives the app to what a picture is to show and
says `shot 1` there, then `shot 2`, and `quit` at its end.

    shots/1.png    640 x 480     the script's `shot 1`, as a handheld with
                                 that screen (zyper run --as)
    shots/2.png    1024 x 768    its `shot 2`, as no handheld

`zyper run --headless --keys shots.keys` has the library write each frame
the script names as it is shown, as a BMP in the screen's own pixels; this
runs it on a copy of the folder, once a size, with no window and no sound,
and writes the BMP again as a PNG. It names no handheld: for a size, it
takes the first of the SDK's facts files (sdk/facts/) whose screen is that
size, and for an app that shows video the first of those that plays any. Under a script the app's time counts frames, and the status bar is
given a time of day and a battery here, so the same source makes the same
pictures: run it when a screen in them changes, and commit what it wrote.

It needs what `zyper run` needs (a C compiler, make, SDL2 and SDL2_ttf) and
Python alone: the BMP is read with struct and the PNG written with zlib.
"""
from pathlib import Path
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
# The picture's name, its size, and whether it is taken as a handheld with
# that screen (as no handheld the SDK's own screen is 1024 x 768)
SHOTS = (('1', (640, 480), True), ('2', (1024, 768), False))
KEYS = 'shots.keys'
WAIT = 120      # seconds, for the build and the script's run
# What the status bar shows in a picture, whatever the clock says
STATUS = {'ZY_TIME': '10:08', 'ZY_BATTERY': '82'}


def bmp_rows(path):
    """A BMP as SDL writes one (24 or 32 bits a pixel, not compressed), as
    its width, its height and its rows of R, G, B bytes from the top"""
    data = path.read_bytes()
    if data[:2] != b'BM':
        raise ValueError('not a BMP')
    start, head = struct.unpack_from('<I', data, 10)[0], struct.unpack_from('<I', data, 14)[0]
    w, h, _, bits, packed = struct.unpack_from('<iiHHI', data, 18)
    if head < 40 or bits not in (24, 32) or packed not in (0, 3) or w <= 0 or h == 0:
        raise ValueError('a BMP of a kind SDL does not write')
    step = bits // 8
    # Where each color's byte is in a pixel: blue, green, red unless the
    # header's masks say otherwise
    at = (2, 1, 0)
    if packed == 3:
        masks = struct.unpack_from('<III', data, 54)
        at = tuple({0xff: 0, 0xff00: 1, 0xff0000: 2, 0xff000000: 3}[m] for m in masks)
    line = (w * step + 3) & ~3
    rows = []
    for y in range(abs(h)):
        row = data[start + y * line:start + y * line + w * step]
        if len(row) != w * step:
            raise ValueError('cut short')
        rows.append(b''.join(bytes((row[x + at[0]], row[x + at[1]], row[x + at[2]]))
                             for x in range(0, w * step, step)))
    if h > 0:
        rows.reverse()      # a BMP's rows go from the bottom up
    return w, abs(h), rows


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))


def png_write(path, w, h, rows):
    """8-bit RGB, no filter, as make-icon.py writes the icon"""
    raw = b''.join(b'\0' + row for row in rows)
    head = struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', head) +
                     chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def zyper():
    """The SDK's command: the one this example is beside, or, for a copy of
    this script beside an app of your own, the one on the PATH"""
    own = HERE.parent.parent / 'bin' / 'zyper'
    if own.is_file():
        return own
    found = shutil.which('zyper')
    if not found:
        raise SystemExit('make-shots: zyper is not on the PATH')
    return Path(os.path.realpath(found))


def with_screen(size):
    """The first handheld of the SDK's facts whose screen is `size`, by its
    id: the word zyper run --as takes. An app that shows video has a picture
    of it only as one that plays some (its `video` lines)."""
    video = any('<zyper/video.h>' in f.read_text() for f in [*HERE.glob('*.c'), *HERE.glob('src/*.c')])
    for facts in sorted((zyper().parent.parent / 'facts').glob('*.txt')):
        lines = facts.read_text().splitlines()
        if 'screen %d %d' % size in lines and (not video or any(l.startswith('video ') for l in lines)):
            return facts.stem
    raise SystemExit('make-shots: no handheld of the SDK has a screen of %d x %d%s' % (*size, ' and plays video' if video else ''))


def shoot(app, handheld, out, env):
    """The app run by its script as the handheld, with no window: its shots
    into the folder `out`"""
    cmd = ['sh', str(zyper()), 'run', '--headless', '--keys', str(app / KEYS), '--shots', str(out)]
    if handheld:
        cmd += ['--as', handheld]
    try:
        run = subprocess.run(cmd + [str(app)], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=WAIT)
    except subprocess.TimeoutExpired:
        raise SystemExit('make-shots: the script did not end in %d seconds: its last line is `quit`?' % WAIT)
    if run.returncode != 0:
        raise SystemExit('make-shots: zyper run ended with %d:\n%s' % (run.returncode, run.stdout.decode('utf-8', 'replace')))


def main():
    if not (HERE / KEYS).is_file():
        raise SystemExit('make-shots: no %s beside this script' % KEYS)
    # As the handheld gives an app nothing of the player's yet: the themes
    # as they ship, English, and no picture or facts of another run's
    env = {k: v for k, v in os.environ.items() if not k.startswith('ZY_')}
    env.update(STATUS)
    with tempfile.TemporaryDirectory() as tmp:
        app = Path(tmp) / HERE.name
        shutil.copytree(HERE, app, ignore=shutil.ignore_patterns('build', 'shots'))
        (HERE / 'shots').mkdir(exist_ok=True)
        for name, size, as_one in SHOTS:
            handheld = with_screen(size) if as_one else None
            out = Path(tmp) / ('shots-' + name)
            out.mkdir()
            shoot(app, handheld, out, env)
            # A run starts from nothing: what the last one saved goes
            shutil.rmtree(app / 'build' / 'data', ignore_errors=True)
            bmp = out / (name + '.bmp')
            if not bmp.exists():
                raise SystemExit('make-shots: %s has no `shot %s`' % (KEYS, name))
            w, h, rows = bmp_rows(bmp)
            if (w, h) != size:
                raise SystemExit('make-shots: %s.png came out %d x %d, not %d x %d' % ((name, w, h) + size))
            if len(set(rows)) == 1 and len(set(rows[0][i:i + 3] for i in range(0, len(rows[0]), 3))) == 1:
                raise SystemExit('make-shots: %s.png is one flat color: the app drew nothing' % name)
            png_write(HERE / 'shots' / (name + '.png'), w, h, rows)
            print('wrote shots/%s.png: %d x %d, as %s' % (name, w, h, handheld or 'no handheld'))
    return 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A PPM picture written again as a PNG, for tools/qemu-run.sh shot on a
computer with no sips (Linux): px2-shot in the VM writes the screen as a
binary PPM, and a picture to look at, or to put in a report, is a PNG.

    tools/qemu/ppm-png.py IN.ppm OUT.png

It reads the PPM px2-shot writes: "P6", the width, the height and 255 as
text with white space between them, then three bytes a pixel. The PNG is 8-bit
RGB with no row filter. Python alone: zlib and struct.
"""
import struct
import sys
import zlib


def ppm(data):
    """(width, height, the pixels' bytes) of a binary PPM"""
    words, at = [], 0
    while len(words) < 4:
        while at < len(data) and data[at:at + 1].isspace():
            at += 1
        if data[at:at + 1] == b'#':            # a comment, to its line's end
            at = data.index(b'\n', at) + 1
            continue
        end = at
        while end < len(data) and not data[end:end + 1].isspace():
            end += 1
        if end == at:
            raise ValueError('its header is cut short')
        words.append(data[at:end])
        at = end
    if words[0] != b'P6' or words[3] != b'255':
        raise ValueError('not a binary PPM of 8 bits a color (P6, 255)')
    w, h = int(words[1]), int(words[2])
    pixels = data[at + 1:at + 1 + w * h * 3]    # one white space after 255
    if w <= 0 or h <= 0 or len(pixels) != w * h * 3:
        raise ValueError('%d x %d, and its pixels are cut short' % (w, h))
    return w, h, pixels


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))


def png(w, h, pixels):
    raw = b''.join(b'\0' + pixels[y * w * 3:(y + 1) * w * 3] for y in range(h))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def main(argv):
    if len(argv) != 3:
        sys.stderr.write(__doc__)
        return 2
    try:
        with open(argv[1], 'rb') as f:
            w, h, pixels = ppm(f.read())
        with open(argv[2], 'wb') as f:
            f.write(png(w, h, pixels))
    except (OSError, ValueError) as why:
        sys.stderr.write('ppm-png: %s: %s\n' % (argv[1], why))
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))

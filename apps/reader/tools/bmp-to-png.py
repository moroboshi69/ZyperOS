#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A picture the SDK wrote (ZY_SHOT, a BMP with no compression, 24 or 32 bits
a pixel) as a PNG, for the store's pictures. Python alone.

    python3 bmp-to-png.py IN.bmp OUT.png
"""
import struct
import sys
import zlib


def main(src, out):
    data = open(src, "rb").read()
    if data[:2] != b"BM":
        sys.exit("%s is not a BMP" % src)
    start, = struct.unpack_from("<I", data, 10)
    w, h, _planes, bits, packed = struct.unpack_from("<iiHHI", data, 18)
    if bits not in (24, 32) or packed not in (0, 3) or w <= 0 or h == 0:
        sys.exit("%s: a BMP of a kind this does not read (%d bits, compression %d)" % (src, bits, packed))
    step = bits // 8
    row = (w * step + 3) & ~3
    rows = []
    for y in range(abs(h)):
        # A BMP's rows go from the bottom up unless its height is negative
        at = start + (abs(h) - 1 - y if h > 0 else y) * row
        line = data[at:at + w * step]
        rows.append(b"\0" + b"".join(line[i + 2:i + 3] + line[i + 1:i + 2] + line[i:i + 1] for i in range(0, w * step, step)))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    with open(out, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, abs(h), 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])

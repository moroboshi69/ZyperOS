#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The film a handheld measures itself with (sdk/video/measure.c), in the image
as /usr/share/zyperos/sdk/measure.h264 and in git as sdk/video/measure.h264.

    python3 tools/zyvideo/make-measure.py [FFMPEG]

The first half of the fifth second of make-bench.py's 640 x 480 at 60 in four
slices: the stream the profiles' `video` lines were measured with. It begins
with a key picture and its parameter sets, so it plays round and round."""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "sdk", "video", "measure.h264")
NAME, FPS, SECOND = "h264-640x480-60-s4.h264", 60, 4


def main():
    with tempfile.TemporaryDirectory() as there:
        subprocess.run([sys.executable, os.path.join(HERE, "make-bench.py"), there] + sys.argv[1:] + ["--only", NAME], check=True)
        with open(os.path.join(there, NAME), "rb") as f:
            film = f.read()
    at = [m.start() for m in re.finditer(rb"\x00{2,3}\x01\x09", film)] + [len(film)]
    cut = film[at[SECOND * FPS]:at[SECOND * FPS + FPS // 2]]
    if len(at) != 10 * FPS + 1 or not re.search(rb"\x00\x00\x01[\x67\x27]", cut[:64]):
        raise SystemExit("make-measure: %d units, or the second begins with no key picture" % (len(at) - 1))
    with open(OUT, "wb") as f:
        f.write(cut)
    print("measure.h264: %d bytes, %.1f Mbit/s" % (len(cut), len(cut) * 16 / 1e6))


if __name__ == "__main__":
    main()

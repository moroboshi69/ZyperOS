#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The short streams tools/zyvideo-check.c decodes, kept in git beside this.

    python3 tools/zyvideo/make-streams.py [FFMPEG]

Each picture says its own number: it is one gray, 40 + 6 * number (one to a
picture, 24 pictures), with a white box that moves a little, so the check
knows a picture that was skipped, given twice or given out of order. Every
stream has an access unit delimiter in front of each unit, which is what the
check cuts it by. Made with FFmpeg's libx264 and libx265, which the check
itself does not need."""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
N = 24


def pictures(w, h):
    out = bytearray()
    for n in range(N):
        y = bytearray([40 + 6 * n]) * (w * h)
        x0 = 8 + 2 * n
        for row in range(h // 2 - 8, h // 2 + 8):
            y[row * w + x0:row * w + x0 + 16] = b"\xeb" * 16
        out += y + bytes([128]) * (2 * ((w + 1) // 2) * ((h + 1) // 2))
    return bytes(out)


def make(ffmpeg, name, w, h, codec, params, pix="yuv420p", extra=()):
    x = {"h264": ("libx264", "-x264-params"), "hevc": ("libx265", "-x265-params")}[codec]
    path = os.path.join(HERE, name)
    subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p",
                    "-s", "%dx%d" % (w, h), "-r", "30", "-i", "-", "-c:v", x[0], "-preset", "medium", "-crf", "18",
                    "-pix_fmt", pix, x[1], params, *extra, "-threads", "1", "-f", codec, path],
                   input=pictures(w, h), check=True)
    print("%s %d bytes" % (name, os.path.getsize(path)))


def main():
    ff = sys.argv[1] if len(sys.argv) > 1 else "ffmpeg"
    # As a sender of a game sends it: no B pictures, four slices, a key
    # picture now and then
    make(ff, "low.h264", 160, 120, "h264", "aud=1:bframes=0:slices=4:keyint=8:min-keyint=8:scenecut=0:repeat-headers=1")
    make(ff, "low.hevc", 160, 120, "hevc", "aud=1:bframes=0:keyint=8:min-keyint=8:scenecut=0:repeat-headers=1:open-gop=0:log-level=error")
    # As a file has it: B pictures, one key picture at its start, and a
    # second one that is an open group's
    make(ff, "file.h264", 160, 120, "h264", "aud=1:bframes=2:b-adapt=0:keyint=12:min-keyint=12:scenecut=0:open-gop=1:repeat-headers=1")
    make(ff, "file.hevc", 160, 120, "hevc", "aud=1:bframes=2:b-adapt=0:keyint=12:min-keyint=12:scenecut=0:open-gop=1:repeat-headers=1:log-level=error")
    # What SDL's renderer has no shader for
    make(ff, "ten.hevc", 160, 120, "hevc", "aud=1:bframes=0:keyint=8:min-keyint=8:scenecut=0:repeat-headers=1:log-level=error", "yuv420p10le")
    # Larger than the check opens
    make(ff, "large.h264", 320, 240, "h264", "aud=1:bframes=0:keyint=8:min-keyint=8:scenecut=0:repeat-headers=1")


if __name__ == "__main__":
    main()

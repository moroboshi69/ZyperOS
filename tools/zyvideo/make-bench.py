#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The streams tools/zyvideo-bench.c measures a handheld with, too large for
git: made again when a handheld is measured.

    python3 tools/zyvideo/make-bench.py FOLDER [FFMPEG] [--only NAME]

Each is 10 seconds of a picture that moves all over (a slow zoom into a
Mandelbrot set under FFmpeg's moving test card), at the bitrate a game is
sent with at that size, a steady rate as a sender keeps it: no B pictures,
one key picture a second, and for H.264 four slices a picture or one, since low
delay shares a picture between the cores by its slices alone (sdk/video/decode.c).
HEVC has one: FFmpeg shares its pictures by wavefronts and never by slices
(libavcodec/hevcdec.c), and what a PC sends a game with makes no wavefronts.
Its name says it: h264-640x480-60-s4.h264."""
import os
import subprocess
import sys

# width, height, pictures a second, kbit/s
# (640 x 480 at 60 first: the panel the 640 x 480 handhelds have)
SIZES = ((640, 480, 60, 5000), (1280, 720, 30, 6000), (1280, 720, 60, 10000),
         (640, 480, 30, 3000), (480, 360, 60, 3500), (854, 480, 60, 6500), (1024, 768, 60, 9000))


def main():
    args, only = sys.argv[1:], None
    if "--only" in args[:-1]:
        at = args.index("--only")
        only = args[at + 1]
        del args[at:at + 2]
    if not args:
        raise SystemExit(__doc__)
    out, ff = args[0], args[1] if len(args) > 1 else "ffmpeg"
    os.makedirs(out, exist_ok=True)
    for w, h, fps, rate in SIZES:
        for codec, slices in (("h264", 4), ("h264", 1), ("hevc", 1)):
            name = "%s-%dx%d-%d-s%d.%s" % (codec, w, h, fps, slices, codec)
            if only and name != only:
                continue
            r = rate if codec == "h264" else rate * 7 // 10
            params = "aud=1:bframes=0:slices=%d:keyint=%d:min-keyint=%d:scenecut=0:repeat-headers=1" % (slices, fps, fps)
            # x264's zerolatency cuts a picture by its own threads, whatever `slices` says;
            # and with pictures side by side instead it stays a sixth under the rate
            params += ":open-gop=0:wpp=0:log-level=error" if codec == "hevc" else ":sliced-threads=0:threads=1"
            subprocess.run([ff, "-hide_banner", "-loglevel", "error", "-y",
                            "-f", "lavfi", "-i", "mandelbrot=s=%dx%d:r=%d" % (w, h, fps),
                            "-f", "lavfi", "-i", "testsrc2=s=%dx%d:r=%d" % (w, h, fps),
                            "-filter_complex", "[0][1]blend=all_mode=average,format=yuv420p", "-t", "10",
                            "-c:v", "libx264" if codec == "h264" else "libx265", "-preset", "veryfast", "-tune", "zerolatency",
                            "-b:v", "%dk" % r, "-maxrate", "%dk" % r, "-bufsize", "%dk" % (r // 8),
                            "-x264-params" if codec == "h264" else "-x265-params", params, "-f", codec, os.path.join(out, name)],
                           check=True)
            print("%s %d kbit/s" % (name, os.path.getsize(os.path.join(out, name)) * 8 // 10000))


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The example's clip, drawn here and written as data/clip.h264.

    python3 make-clip.py [FFMPEG]

160 pictures of 320 x 240: hills going by under an evening sky, and a ball
that bounces. Everything moves a whole number of times round, so the last
picture goes on into the first. It is this script's own picture, so nobody
else has a right in it, and it has no sound.

The pictures are drawn with Python alone and encoded with FFmpeg's libx264,
the way a sender of a game would (docs/video.md): no B pictures, four slices
a picture so that a handheld's cores can share one, a delimiter in front of
each picture's unit, which is what main.c cuts the file by, and the encoder's
own note left out. Only this script needs an encoder."""
from math import cos, pi, sin
from pathlib import Path
import subprocess
import sys

W, H, N, FPS = 320, 240, 160, 30
HERE = Path(__file__).resolve().parent


def yuv(r, g, b):
    """BT.601, as a stream this small has it"""
    y = 16 + (65.738 * r + 129.057 * g + 25.064 * b) / 256
    u = 128 + (-37.945 * r - 74.494 * g + 112.439 * b) / 256
    v = 128 + (112.439 * r - 94.154 * g - 18.285 * b) / 256
    return round(y), round(u), round(v)


TOP, LOW = (38, 30, 84), (244, 140, 96)          # the sky, from its top to its foot
FAR, NEAR, GROUND = (112, 72, 124), (64, 44, 92), (34, 28, 60)
BALL, SHINE, SUN = (255, 198, 64), (255, 240, 190), (255, 226, 160)


def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


SKY = [yuv(*mix(TOP, LOW, min(y / 170, 1))) for y in range(H)]
INK = {name: yuv(*color) for name, color in
       (('far', FAR), ('near', NEAR), ('ground', GROUND), ('ball', BALL), ('shine', SHINE), ('sun', SUN))}


def hill(x, base, parts):
    """The top of a row of hills at x, the same again one screen on"""
    return base - sum(h * sin(2 * pi * (k * x / W) + p) for k, h, p in parts)


FAR_TOP = [hill(x, 158, ((1, 16, 0.4), (3, 9, 1.9))) for x in range(W)]
NEAR_TOP = [hill(x, 186, ((2, 11, 2.2), (5, 5, 0.3))) for x in range(W)]


def picture(n):
    # The far hills go by once in the clip, the near ones twice
    far, near = 2 * n, 4 * n
    tops = [(FAR_TOP[(x + far) % W], NEAR_TOP[(x + near) % W]) for x in range(W)]
    # The ball bounces four times and is a little flat as it lands
    t = (n % 40) / 40
    up = 4 * t * (1 - t)
    flat = 1 - 0.22 * max(0, 1 - up * 9)
    bx, r = 160 + 60 * sin(2 * pi * n / N), 19
    by = 214 - r * flat - 104 * up
    y_plane = bytearray(W * H)
    u_plane, v_plane = bytearray(W * H // 4), bytearray(W * H // 4)
    for y in range(H):
        sky = SKY[y]
        for x in range(W):
            dx, dy = (x - bx) * flat, (y - by) / flat
            if dx * dx + dy * dy <= r * r:
                c = INK['shine'] if (dx + 7) ** 2 + (dy + 7) ** 2 <= 16 else INK['ball']
            elif y >= 214:
                c = INK['ground']
            elif y >= tops[x][1]:
                c = INK['near']
            elif y >= tops[x][0]:
                c = INK['far']
            elif (x - 246) ** 2 + (y - 74) ** 2 <= 576:
                c = INK['sun']
            else:
                c = sky
            y_plane[y * W + x] = c[0]
            if not (x | y) & 1:
                at = (y // 2) * (W // 2) + x // 2
                u_plane[at], v_plane[at] = c[1], c[2]
    return bytes(y_plane + u_plane + v_plane)


def main():
    out = HERE / 'data' / 'clip.h264'
    out.parent.mkdir(exist_ok=True)
    x264 = 'aud=1:bframes=0:slices=4:keyint=80:min-keyint=80:scenecut=0:repeat-headers=1:ref=1'
    subprocess.run([sys.argv[1] if len(sys.argv) > 1 else 'ffmpeg', '-hide_banner', '-loglevel', 'error', '-y',
                    '-f', 'rawvideo', '-pix_fmt', 'yuv420p', '-s', f'{W}x{H}', '-r', str(FPS), '-i', '-',
                    '-c:v', 'libx264', '-preset', 'slow', '-crf', '23', '-x264-params', x264, '-threads', '1',
                    '-bsf:v', 'filter_units=remove_types=6', '-f', 'h264', str(out)],
                   input=b''.join(picture(n) for n in range(N)), check=True)
    print(f'{out.relative_to(HERE)} {out.stat().st_size} bytes')


if __name__ == '__main__':
    main()

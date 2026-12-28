#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Packets as a game's sender sends them, for tools/zyvideo-bench.c's `beside`:

    python3 tools/zyvideo/send.py HOST MBITS SECONDS

UDP to HOST's port 47998, 1392 bytes each, in a burst for each of 60 pictures
a second. MBITS is the video's rate; a fifth more goes out, which is what a
sender adds to mend losses. They say nothing: the bench counts them."""
import os
import socket
import sys
import time


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    to, mbits, seconds = (sys.argv[1], 47998), float(sys.argv[2]) * 1.2, float(sys.argv[3])
    packet, s = os.urandom(1392), socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    begun, sent, picture = time.monotonic(), 0, 0
    while picture < seconds * 60:
        picture += 1
        while sent < mbits * 1e6 / 8 * picture / 60:
            try:
                s.sendto(packet, to)
            except OSError as why:
                # Nobody listens yet, or the cable's queue is full
                if not isinstance(why, (ConnectionRefusedError, BlockingIOError)) and why.errno != 55:
                    raise
            sent += len(packet)
        time.sleep(max(0.0, begun + picture / 60 - time.monotonic()))
    print("%.1f Mbit/s for %.0f s" % (sent * 8 / 1e6 / (time.monotonic() - begun), time.monotonic() - begun))


if __name__ == "__main__":
    main()

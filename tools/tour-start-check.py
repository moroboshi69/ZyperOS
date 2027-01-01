#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The launcher's first start shows the tutorial, and the next one the shelf.

    make check-tour-start

It starts the launcher itself, headless, on a fresh database, where the
tutorial must be drawn before the shelf (tour_run says "tour: the first
start's, on the screen" on stderr once it has presented a frame), and again
after `--set tour.done=1`, where the shelf's first frame must come and no
tutorial.

Each start has 15 seconds of real time, so this is in the quiet lane, and only
this: what the tutorial draws is check-tour-shots' (tools/tour-shot-check.py),
whose card and launcher this uses.
"""
import importlib.util
import os
import select
import subprocess
import sys
import time

import scratch

scratch.programs()             # those it starts end with it

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location("tour_shots", os.path.join(ROOT, "tools", "tour-shot-check.py"))
t = importlib.util.module_from_spec(spec)
spec.loader.exec_module(t)


def first_start():
    """Start the launcher with no --shot and read stderr until it says which
    came first, the tutorial or the shelf; then stop it."""
    p = subprocess.Popen([t.BIN], env=t.env(), cwd=ROOT, stdout=subprocess.DEVNULL,
                         stderr=subprocess.PIPE)
    seen = None
    t0 = time.time()
    buf = b""
    try:
        while time.time() - t0 < 15 and seen is None:
            ready, _, _ = select.select([p.stderr], [], [], 0.1)
            if not ready:
                if p.poll() is not None:
                    break
                continue
            chunk = os.read(p.stderr.fileno(), 4096)
            if not chunk:
                break
            buf += chunk
            if b"tour: the first start's, on the screen" in buf:
                seen = "tour"
            elif b"first frame" in buf:
                seen = "shelf"
    finally:
        p.kill()
        p.wait()
    print("  %s after %.1f s" % (seen, time.time() - t0))
    with open(os.path.join(t.D, "log"), "ab") as log:
        log.write(buf)
    return seen


def main():
    ends = t.no_launcher()
    if ends is not None:
        return ends
    t.card(os.path.join(ROOT, "build-native", "tour-start-check"))
    print("the first start shows the tutorial, and not once tour.done is set")
    t.ck(first_start() == "tour", "a fresh database starts with the tutorial")
    with open(os.path.join(t.D, "log"), "a") as log:
        st = subprocess.call([t.BIN, "--set", "tour.done=1"], env=t.env(), cwd=ROOT,
                             stdout=log, stderr=log)
    t.ck(st == 0, "--set tour.done=1 is a setting it knows")
    t.ck(first_start() == "shelf", "with tour.done set, the shelf comes first")
    if t.fails:
        print("\n%d of %d rows FAILED; the launcher's log is in %s" % (t.fails, t.asked, t.D))
        return 1
    print("ok: the first start shows the tutorial once")
    return 0


if __name__ == "__main__":
    sys.exit(main())

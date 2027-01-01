#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-lid-autooff: Auto Off does not count while the lid is shut
(src/zyperdraw.c, idle_ask). A shut lid has its own time and its own rules for
a power-off (src/lid.h), and the first of them is that a game which could not
be saved is not turned off; Auto Off knows nothing of that, and it used to run
on whenever the shut handheld was awake, as it is for a minute after a sleep
that the kernel refused.

The real launcher in desk mode's dummy window with a lid of files
(ZYPEROS_LID_FAKE) whose kernel takes no sleep, and Auto Off at AUTO_S seconds,
in the menu: the lid shut for three times that long, and no power-off; opened, with nobody
there, Auto Off at its time.

    python3 tools/lid-autooff-check.py [--binary PATH]    (make check-lid-autooff, after make native)
"""
import argparse
import importlib.util
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

import scratch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('aosticks', ROOT / 'tools/autooff-sticks-check.py')
ao = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ao)
AUTO_S = ao.AUTO_S


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--binary', default=str(ROOT / 'build-native/zyperos'))
    binary = Path(ap.parse_args().binary)
    if not binary.is_file():
        print(f'check-lid-autooff: {binary} missing (make native)')
        return 1
    desk = ao.module('desk', ROOT / 'tools/desk')
    rs = ao.module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(scratch.folder('zyperos-lidoff-'))
    lid = tmp / 'lid-of-files'
    (lid / 'power').mkdir(parents=True)        # no `state` in it: every sleep is refused
    (lid / 'lid').write_text('0')
    os.environ['ZYPEROS_LID_FAKE'] = str(lid)
    card = tmp / 'card'
    rs.demo_card(card, None, {'artwork': {}})
    desk.card_sounds(card)
    for kv in ('tour.done=1', f'autooff={AUTO_S}'):
        subprocess.run([str(binary), '--set', kv], env=desk.card_env(card, None), check=True,
                       stdout=subprocess.DEVNULL)
    s = ao.Start(binary, desk, tmp, card, 'lid')
    try:
        # The menu: the home has steps of its own before it turns off
        ao.check(s.walk.up('systems') and s.walk.leaves('menu'), 'the menu, the lid open')
        (lid / 'lid').write_text('1')
        ao.check(ao.dw.until(lambda: 'lid: no sleep' in s.walk.text(), 25), 'shut, and the kernel refuses the sleep')
        end = time.monotonic() + 3 * AUTO_S
        while time.monotonic() < end and s.on():
            time.sleep(0.1)
        ao.check(s.on(), f'shut and awake for three times Auto Off\'s {AUTO_S} s: still on')
        (lid / 'lid').write_text('0')
        t0 = time.monotonic()
        off = ao.dw.until(lambda: not s.on(), 4 * AUTO_S)
        after = time.monotonic() - t0
        ao.check(off and after >= AUTO_S - 0.5, f'opened, nobody there: Auto Off at its time ({after:.1f} s)')
    finally:
        s.stop()
    if ao.fails:
        print(s.walk.text()[-1500:])
        print(f'check-lid-autooff: {len(ao.fails)} failed (logs in {tmp})')
        return 1
    shutil.rmtree(tmp, ignore_errors=True)
    print('ok: a shut lid holds Auto Off, and it counts afresh once it is open')
    return 0


if __name__ == '__main__':
    sys.exit(main())

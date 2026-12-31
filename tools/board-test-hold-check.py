#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""make check-board-test, its source half: a Board Test holds what a game's
start holds.

What works by itself behind the launcher (Sync, Immich, Private Network, a cut
recording made whole) stops as a game starts and goes on as it ends
(src/launch_screen.c). A test has the handheld in the same way, so hold() in
src/boardtest_screen.c makes the same calls: one that a game's start has and a
test has not is red, by name. Then it proves itself: each call is taken out of
hold() in turn, in memory, and the same reading has to name it."""
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / 'src'
CALL = re.compile(r'\b(\w+_game_(?:begin|end)|albmend_stop)\(')
# The game's own, which a test has not
OWN = {
    'cheats': 'the cheats that are on for that game',
    'link': 'the Link Cable session it was in',
}
WHOLE = re.compile(r'/\*.*?\*/|//[^\n]*', re.S)


def halves(hold):
    """What hold() does before a test, and after it"""
    m = re.search(r'\tif \(on\) \{\n(.*?)\n\t\} else \{\n(.*?)\n\t\}', hold, re.S)
    return m.groups() if m else ('', '')


def calls(text):
    return {c for c in CALL.findall(text) if c.split('_game_')[0] not in OWN}


def missing(game, hold):
    before, after = (calls(h) for h in halves(hold))
    want = calls(game)
    ends = {c for c in want if c.endswith('_end')}
    return sorted((want - ends) - before) + sorted(ends - after)


def main():
    game = WHOLE.sub('', (SRC / 'launch_screen.c').read_text())
    test = WHOLE.sub('', (SRC / 'boardtest_screen.c').read_text())
    m = re.search(r'\nstatic void hold\(app \*a, bool on\)\n\{\n(.*?)\n\}\n', test, re.S)
    want = calls(game)
    if not m or len(want) < 7:
        print(f'  FAIL a test\'s hold(): {"not found" if not m else f"only {len(want)} calls read in a game{chr(39)}s start"}')
        return 1
    hold = m.group(1)
    bad = missing(game, hold)
    for c in bad:
        print(f"  FAIL a Board Test does not call {c}, and a game does: hold() in src/boardtest_screen.c")
    if bad:
        return 1
    for c in sorted(want):
        if missing(game, re.sub(rf'\b{c}\(', 'nothing(', hold)) != [c]:
            print(f'  FAIL the check itself: {c} taken out, and it is not named')
            return 1
    print(f"  ok   a Board Test holds what a game's start holds: {', '.join(sorted(want))}")
    return 0


if __name__ == '__main__':
    sys.exit(main())

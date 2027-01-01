#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The ZyperOS Board (portal/) knows every handheld in config/handhelds
(make check-board-handhelds).

A handheld's codes (MENU > Help > Report a Bug and Test This Build,
src/reportlink.h) carry its profile's id, and the title of a test in a
release's notes names it in words. This fails, saying what to do, when:
  - an id has no handheld on the Board: no row in site/devices.json for it or
    for the handheld whose image carries it, the two files that
    portal/tools/gen-header.mjs makes HANDHELD_IDS from. Its bug form then
    opens with no handheld, and its test code on the Board's first page;
  - its profile's name is not in NAMED of portal/src/runs.js: a test with it in
    the title then goes to every handheld.

The Board's own tests (portal/test/handheld-ids.test.js) open the pages
themselves for each. They need its node_modules, which a pull request that
adds a handheld has no reason to install; this needs Python alone."""
import json
import re
import sys
from pathlib import Path

from handhelds import rows

ROOT = Path(__file__).resolve().parents[1]
# "R36S" in a title says the whole card, whose handhelds the maintainer picks
WHOLE_CARD = {"r36s"}


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def missing(carried, known, named, name):
    """What the Board lacks of each (id, image): `known` the ids with a row,
    `named` NAMED's words, `name` an id's name by its profile"""
    bad = []
    for d, image in carried:
        if not {d, image} & known:
            bad.append(f"{d}: the Board has no handheld for its codes: a row in site/devices.json, for it or for the "
                       "handheld whose image carries it")
        if d not in WHOLE_CARD and not any(f" {name(d)}".endswith(f" {w}") for w in named):
            bad.append(f'{d}: "{name(d)}" is not in NAMED of portal/src/runs.js: a test with it in the title goes to '
                       "every handheld")
    return bad


def profile_name(d):
    m = re.search(r'^\s*\.name = "([^"]+)"', read(f"src/device/{d}_profile.c"), re.M)
    if not m:
        raise SystemExit(f"  FAIL src/device/{d}_profile.c has no .name")
    return m.group(1)


def main():
    known = {d["id"] for d in json.loads(read("site/devices.json"))["devices"]}
    m = re.search(r"^const NAMED = (\[.*?\]);$", read("portal/src/runs.js"), re.S | re.M)
    if not m:
        raise SystemExit("  FAIL portal/src/runs.js has no NAMED that this can read")
    named = [w for w, _ in json.loads(m.group(1))]
    carried = rows()
    bad = missing(carried, known, named, profile_name)
    # Each of the two is found: one with neither, one on a known card, one with a row and no name
    made_up = {"new": "New One", "newr": "New One", "newn": "New One"}
    want = [("new", 2), ("newr", 1), ("newn", 1)]
    for (d, n), pair in zip(want, [("new", "new"), ("newr", "r36s"), ("newn", "newn")]):
        got = missing([pair], known | {"newn"}, named, made_up.get)
        if len(got) != n:
            bad.append(f"this check itself: a made-up handheld {pair} gives {len(got)} faults, not {n}")
    for line in bad:
        print(f"  FAIL {line}")
    if bad:
        return 1
    print(f"ok: the Board knows each of the {len(carried)} handhelds by the id in its codes and by its name in a "
          "test's title")
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""make check-patch-order: each folder of plastron's patches applies in the
order its numbers say.

The kernels' and U-Boot's build scripts apply a folder's *.patch in the
shell's order, which is by letter: 00010- comes before 0002-, and wear10
before wear2. The patch then meets a source that the ones before it have
not changed yet, and the build stops there, after everything it unpacked.
So the names sorted by letter have to be the names sorted by number.
"""
import re
import subprocess
import sys
from collections import defaultdict


def number_order(name):
    """The name's parts, its numbers as numbers: what a person reads"""
    return [(0, int(p), '') if p.isdigit() else (1, 0, p)
            for p in re.findall(r'\d+|\D+', name.removesuffix('.patch'))]


def out_of_order(names):
    """The first name that applies too early, and the one it comes before"""
    letters, numbers = sorted(names), sorted(names, key=number_order)
    for a, b in zip(letters, numbers):
        if a != b:
            return a, b
    return None


def main():
    # The check itself, on names that are right and names that are not
    right = ['0001-a.patch', '0002-b.patch', '0002a-c.patch', '0010-d.patch']
    if out_of_order(right) or out_of_order(['9-wear.patch', '9-wear2-x.patch']) or \
       out_of_order(right[:3] + ['00010-d.patch']) != ('00010-d.patch', '0002-b.patch') or \
       not out_of_order(['9-wear2.patch', '9-wear10.patch']):
        print('FAIL patch-order-check: its own names')
        return 1
    folders = defaultdict(list)
    files = subprocess.run(['find', 'plastron', '-name', '*.patch', '-type', 'f'],
                           capture_output=True, text=True, check=True).stdout.splitlines()
    for path in files:
        folder, name = path.rsplit('/', 1)
        folders[folder].append(name)
    if not folders:
        print('FAIL patch-order-check: no patches under plastron/')
        return 1
    bad = 0
    for folder, names in sorted(folders.items()):
        found = out_of_order(names)
        if found:
            print(f'FAIL {folder}: {found[0]} applies before {found[1]}: '
                  'its number needs as many digits as the others have')
            bad = 1
    if not bad:
        print(f'ok: {len(files)} patches in {len(folders)} folders apply in the order of their numbers')
    return bad


if __name__ == '__main__':
    sys.exit(main())

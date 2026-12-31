#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The pictures of the design system's that Files carries: the two microSD
cards the tiles of its first page wear, and the lock at a kept folder's row,
copied here.

The cards are site/pixel/icons/sd.png and, for the second card, sd-2.png, the
same card with a 2 for its label, which design/tools/site-pixel-icons.py
writes: an 18 x 22 grid at 4 pixels a cell, a dark card with gold contacts
at its top and the notch on its right side. The system's art has no key for
them yet (zy_image_open_art), and an app is a pack of its own that cannot
read the site's files, so Files carries this one copy of each, byte for byte. The
lock is design/pixel/toys/lock.txt, a sprite as text, a letter a cell, of one
color, which the text beside it gives; it is copied the same way.

    python3 apps/files/make-card.py            write data/card.png, card-2.png and lock.txt
    python3 apps/files/make-card.py --check    fail unless they are the design system's files

Nothing is drawn or changed here: a picture is changed in the design
system, and this is run again. It needs Python alone.
"""
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
COPIES = [
    (REPO / "site/pixel/icons/sd.png", HERE / "data/card.png", "microSD card"),
    (REPO / "site/pixel/icons/sd-2.png", HERE / "data/card-2.png", "second microSD card"),
    (REPO / "design/pixel/toys/lock.txt", HERE / "data/lock.txt", "lock"),
]


def main():
    check = sys.argv[1:] == ["--check"]
    if sys.argv[1:] and not check:
        sys.exit(__doc__)
    for source, out, what in COPIES:
        if not source.is_file():
            sys.exit(f"make-card: no {source.relative_to(REPO)}")
        want = source.read_bytes()
        if check:
            if not out.is_file() or out.read_bytes() != want:
                print(f"make-card: {out.relative_to(REPO)} is not {source.relative_to(REPO)}", file=sys.stderr)
                sys.exit("make-card: run python3 apps/files/make-card.py")
            print(f"ok: Files' {out.name} is the design system's {what}")
            continue
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(want)
        print(f"wrote {out.relative_to(REPO)}")


if __name__ == "__main__":
    main()

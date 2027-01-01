#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The hyphenation patterns the reader carries, made from the TeX project's
own files (hyph-utf8, https://github.com/hyphenation/tex-hyphen): for each
language its plain pattern list, its list of exceptions where it has one,
and the head of its .tex file, which is its authors' notice and license and
must stay with the patterns. Run it again only to take newer patterns.

    python3 -I make-patterns.py SOURCE_DIR OUT_DIR

SOURCE_DIR holds hyph-<name>.pat.txt, .hyp.txt and .tex as that project
publishes them. A file written here is read by src/hyphen.c:

    % a comment (the notice)
    mins LEFT RIGHT        the fewest letters before and after a break
    .ach4                  a pattern
    =as-so-ciate           a word broken as written
"""
import os
import re
import sys

# The reader's name for the language (a book's dc:language, its first part),
# the TeX project's name, and the fewest letters each side of a break
LANGUAGES = [("en", "en-us", 2, 3), ("es", "es", 2, 2), ("pt", "pt", 2, 3),
             ("fr", "fr", 2, 3), ("de", "de-1996", 2, 2), ("it", "it", 2, 2)]


def main(src, out):
    for name, tex, left, right in LANGUAGES:
        head = []
        with open(os.path.join(src, "hyph-%s.tex" % tex), encoding="utf-8") as f:
            for line in f:
                if not line.startswith("%"):
                    break
                head.append(line.rstrip())
        pats = open(os.path.join(src, "hyph-%s.pat.txt" % tex), encoding="utf-8").read().split()
        hyp = os.path.join(src, "hyph-%s.hyp.txt" % tex)
        words = open(hyp, encoding="utf-8").read().split() if os.path.exists(hyp) else []
        for p in pats:
            if not re.fullmatch(r"[^\s%=]+", p):
                raise SystemExit("%s: not a pattern: %r" % (tex, p))
        with open(os.path.join(out, name + ".txt"), "w", encoding="utf-8", newline="\n") as f:
            f.write("%% Hyphenation patterns for the reader, from the TeX project's hyph-%s\n" % tex)
            f.write("% (hyph-utf8). Its own notice follows, as it wrote it.\n%\n")
            f.write("\n".join(head) + "\n")
            f.write("mins %d %d\n" % (left, right))
            f.write("\n".join(pats) + "\n")
            f.write("".join("=%s\n" % w for w in words))
        print("%s: %d patterns, %d words" % (name, len(pats), len(words)))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: make-patterns.py SOURCE_DIR OUT_DIR")
    main(sys.argv[1], sys.argv[2])

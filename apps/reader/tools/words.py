#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The reader's words, and its files of them in the other languages.

    python3 words.py          list every key the source asks for, a line each
    python3 words.py --check  fail unless each i18n/<language>.txt has every
                              key, no other key, each {1} and {2} its key has,
                              and no line that says nothing

A key is the English text itself (zy_tr gives the key where no file has it),
so there is no i18n/en.txt. The source's keys are the texts it passes to T,
zy_tr and ui_words, and the words of its tables that it passes on to T.
"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LANGS = ["es", "pt-BR", "fr", "de", "it", "vi", "zh-Hans", "ja", "ko", "ru"]
TEXT = r'"((?:[^"\\]|\\.)*)"'


def keys():
    found = []
    for path in sorted(glob.glob(os.path.join(HERE, "src", "*.c"))):
        text = open(path, encoding="utf-8").read()
        for m in re.finditer(r'\b(?:T|zy_tr|ui_words)\(\s*(?:[\w.>&-]+,\s*)?' + TEXT, text):
            found.append(m.group(1))
        # a text with {1} in it is one of ui_words's, also where it is one of two
        found += [w for w in re.findall(TEXT, text) if "{1}" in w and w != "{1}"]
        # static const char *const NAME[..] = { "..", ".." }, whose words go to T(NAME[..])
        for m in re.finditer(r'\*const (\w+)\[[^\]]*\] = \{([^}]*)\}', text):
            if re.search(r'\bT\(%s\[' % m.group(1), text):
                found += [w for w in re.findall(TEXT, m.group(2)) if w]
    seen = []
    for k in found:
        if k not in seen:
            seen.append(k)
    return seen


def read(lang):
    out = {}
    for n, line in enumerate(open(os.path.join(HERE, "i18n", lang + ".txt"), encoding="utf-8"), 1):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        if " = " not in line:
            raise SystemExit("i18n/%s.txt line %d: no \" = \"" % (lang, n))
        key, text = line.split(" = ", 1)
        if key in out:
            raise SystemExit("i18n/%s.txt line %d: \"%s\" twice" % (lang, n, key))
        out[key] = text
    return out


def main():
    want = keys()
    if sys.argv[1:] != ["--check"]:
        print("\n".join(want))
        return 0
    bad = 0
    for lang in LANGS:
        have = read(lang)
        for k in want:
            if k not in have:
                print("i18n/%s.txt: no \"%s\"" % (lang, k))
                bad += 1
            elif not have[k].strip() or sorted(re.findall(r"\{\d\}", have[k])) != sorted(re.findall(r"\{\d\}", k)):
                print("i18n/%s.txt: \"%s\" says nothing, or not the {1} and {2} its key has: %s" % (lang, k, have[k]))
                bad += 1
        for k in have:
            if k not in want:
                print("i18n/%s.txt: \"%s\" is no key of the source" % (lang, k))
                bad += 1
    if bad:
        return 1
    print("check-words: PASS (%d keys in %d languages)" % (len(want), len(LANGS)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

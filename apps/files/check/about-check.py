#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The buttons an app's store text names, held to its manifest.

    about-check.py MANIFEST ABOUT [LANG]

The store's page shows about.txt before the app is installed, and the system
draws the app's keys from the manifest's `control` lines. The two must say
one thing. So:

  - a button the text names (A B X Y L1 R1 L2 R2 L3 R3 START SELECT, as a
    word of its own) is one the manifest gives a control;
  - one sentence that names it says the manifest's word for it, the words
    before a ":" in its line (`control x Details: copy, delete` is Details).
    The word may be bent (Open, opens): its first three letters at a word's
    start are enough, and one sign in a script that has no letters.

With LANG (de, pt-BR ...) the manifest's English word is looked up in that
language: the app's own i18n/<LANG>.txt by the key whose English text is the
word, then ZyperOS's res/strings by the entry whose English is the word. A
word with no translation fails the check: the text cannot be held.
"""
import re
import sys
from pathlib import Path

BUTTON = re.compile(r'(?<![A-Za-z0-9])(START|SELECT|L1|R1|L2|R2|L3|R3|A|B|X|Y)(?![A-Za-z0-9])')
SENTENCE = re.compile(r'[^.!?\u3002\uff01\uff1f\n]+')


def controls(manifest):
    out = {}
    for line in manifest.read_text(encoding='utf-8').splitlines():
        part = line.split(None, 2)
        if len(part) == 3 and part[0] == 'control':
            out[part[1].upper()] = part[2].split(':')[0].strip()
    return out


def keyed(path):
    out = {}
    for line in path.read_text(encoding='utf-8').splitlines():
        if line.startswith('#') or ' = ' not in line:
            continue
        key, text = line.split(' = ', 1)
        out[key.strip()] = text.strip()
    return out


def in_language(word, lang, app, root):
    if lang == 'en':
        return word
    english, theirs = keyed(app / 'i18n' / 'en.txt'), keyed(app / 'i18n' / f'{lang}.txt')
    for key, text in english.items():
        if text == word and key in theirs:
            return theirs[key]
    for strings in sorted((root / 'res' / 'strings').glob('*.txt')):
        block = None
        for line in strings.read_text(encoding='utf-8').splitlines():
            if line.startswith('['):
                block = {}
            elif block is not None and ' = ' in line:
                key, text = line.split(' = ', 1)
                block[key.strip()] = text.strip()
                if block.get('en') == word and lang in block:
                    return block[lang]
    return None


def says(sentence, word):
    sentence, word = sentence.casefold(), word.casefold()
    if word in sentence:
        return True
    if not (word[0].isascii() or '\u00c0' <= word[0] <= '\u1eff'):
        return word[:1] in sentence          # no letters, and no space between words
    return re.search(r'(?<![^\W\d_])' + re.escape(word[:3]), sentence) is not None


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    manifest, about = Path(sys.argv[1]), Path(sys.argv[2])
    lang = sys.argv[3] if len(sys.argv) == 4 else 'en'
    app, root = manifest.resolve().parent, Path(__file__).resolve().parents[3]
    given = controls(manifest)
    named = {}
    for sentence in SENTENCE.findall(about.read_text(encoding='utf-8')):
        for button in set(BUTTON.findall(sentence)):
            named.setdefault(button, []).append(sentence.strip())
    wrong = []
    for button in sorted(named):
        if button not in given:
            wrong.append(f'{about}: names {button}, and {manifest.name} has no `control {button.lower()}`')
            continue
        word = in_language(given[button], lang, app, root)
        if word is None:
            wrong.append(f'{about}: no word in {lang} for "{given[button]}", the manifest\'s word for {button}')
        elif not any(says(s, word) for s in named[button]):
            wrong.append(f'{about}: names {button} in {len(named[button])} sentence(s) and never as "{word}", '
                         f'the manifest\'s word for it (control {button.lower()} {given[button]})')
    for line in wrong:
        print(line, file=sys.stderr)
    if wrong:
        sys.exit(1)
    print(f'ok: {about.name} ({lang}) names {", ".join(sorted(named)) or "no button"}, each as {manifest.name} does')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""An app's pop-up texts, held to the two lines a pop-up has.

    python3 zyper-popups.py APP_DIR         fail if a pop-up text would be cut on
                                            a handheld, in a language of the app
    python3 zyper-popups.py APP_DIR --list  print each text and its worst case too
        --call NAME       NAME is a function of the app that shows a pop-up, as
                          zy_popup does (more than one --call may be given)
        --margin PERCENT  the part of the room that is kept free (3)

zy_popup wraps its text and shows two lines of it: a third is cut and nothing
says so. This reads the app's C sources for the texts, i18n/ for the other
languages, sdk/facts for the handhelds and design/fonts for the widths of the
letters. It builds nothing and opens no window.

Where the app has i18n/en.txt, a text is one of its keys. Where it has none,
the key is the English text. A text that is put together before the call is not
seen here: --list names each call with no text of the app in it.

The widths are the font files' own, each letter's on a whole pixel. What draws
the text can differ by a pixel here and there, which is what the margin is for.
"""
import argparse
import bisect
import collections
import glob
import os
import re
import struct
import sys

SDK = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(os.path.dirname(SDK), "design", "fonts")

# LINES of popup.c
LINES = 2
# FILES of text.c, the Regular ones: the pop-up's role is no SemiBold
FILES = {"lexend": "menu.ttf", "zh": "zh-menu.otf", "ja": "ja-menu.otf", "ko": "ko-menu.ttf",
         "ru": "ru-menu.ttf"}
# REST of face_for in text.c
REST = ["ja", "zh", "ko"]
TRANSLATE = {"T", "zy_tr", "ui_words"}
VALUE = re.compile(r"\{\d\}|%[-+#0-9.]*(?:hh|h|ll|l|z)?[a-zA-Z]")


def stop(why):
    print("check-popups: " + why, file=sys.stderr)
    raise SystemExit(2)


def slurp(path):
    try:
        with open(path, encoding="utf-8-sig") as f:
            return f.read()
    except (OSError, UnicodeDecodeError) as e:
        stop("%s cannot be read: %s" % (path, e))


# ---- The app's sources ----

TOKEN = re.compile(r"""
    (?P<gone>\s+ | \\\n | //(?:\\\n|[^\n])* | /\*.*?\*/)
  | (?P<text>"(?:\\.|[^"\\\n])*")
  | (?P<char>'(?:\\.|[^'\\\n])+')
  | (?P<name>[A-Za-z_]\w*)
  | (?P<other>.)""", re.X | re.S)
ESCAPE = re.compile(r"\\(?:x([0-9a-fA-F]+)|([0-7]{1,3})|u([0-9a-fA-F]{4})|U([0-9a-fA-F]{8})|(\n)|(.))", re.S)
PLAIN = {"n": "\n", "t": "\t", "r": "\r", "a": "\a", "b": "\b", "f": "\f", "v": "\v"}


def literal(inside):
    """The text a C literal stands for; its \\x and octal escapes are bytes."""
    out, at = b"", 0
    for m in ESCAPE.finditer(inside):
        out += inside[at:m.start()].encode()
        at = m.end()
        if m.group(1) or m.group(2):
            out += bytes([(int(m.group(1), 16) if m.group(1) else int(m.group(2), 8)) & 0xFF])
        elif m.group(3) or m.group(4):
            out += chr(int(m.group(3) or m.group(4), 16)).encode()
        elif m.group(6):
            out += PLAIN.get(m.group(6), m.group(6)).encode()
    return (out + inside[at:].encode()).decode("utf-8", "replace")


def calls(path, names):
    """Each call of one of `names`: its line, and its literals as (text, translated)."""
    toks = []
    line = 1
    for m in TOKEN.finditer(slurp(path)):
        if m.lastgroup != "gone":
            toks.append((m.lastgroup, m.group(), line))
        line += m.group().count("\n")
    found = []
    for i, (kind, word, line) in enumerate(toks[:-1]):
        if kind != "name" or word not in names or toks[i + 1][1] != "(":
            continue
        # A type before the name: the function itself is written here, not called
        if i and (toks[i - 1][1] == "*" or toks[i - 1][0] == "name" and toks[i - 1][1] not in ("else", "do", "return")):
            continue
        texts, inside, j = [], [], i + 1
        while j < len(toks):
            kind, word = toks[j][:2]
            if word == "(":
                inside.append(toks[j - 1][1] if toks[j - 1][0] == "name" else "")
            elif word == ")":
                inside.pop()
                if not inside:
                    break
            elif kind == "text":
                whole = literal(word[1:-1])
                while j + 1 < len(toks) and toks[j + 1][0] == "text":
                    j += 1
                    whole += literal(toks[j][1][1:-1])
                texts.append((whole, any(name in TRANSLATE for name in inside)))
            j += 1
        found.append((line, texts))
    return found


def words(path):
    """A language file's keys and texts, as words_read in look.c reads them."""
    out = {}
    for line in slurp(path).split("\n"):
        line = line.strip(" \t\r")
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, text = line.split("=", 1)
        if key.strip(" \t\r"):
            out[key.strip(" \t\r")] = text.strip(" \t\r")
    return out


# ---- The faces ----

class Face:
    """What a font file says of its letters' widths."""

    def __init__(self, path):
        try:
            with open(path, "rb") as f:
                self.d = f.read()
        except OSError as e:
            stop("%s cannot be read: %s" % (path, e))
        table = {}
        for i in range(self.at(">H", 4)[0]):
            tag, _, off, _ = self.at(">4sIII", 12 + 16 * i)
            table[tag] = off
        for tag in (b"head", b"hhea", b"hmtx", b"cmap"):
            if tag not in table:
                stop("%s has no %s table" % (path, tag.decode()))
        self.em = self.at(">H", table[b"head"] + 18)[0]
        n = self.at(">H", table[b"hhea"] + 34)[0]
        self.advances = self.at(">" + "Hh" * n, table[b"hmtx"])[::2]
        self.glyph = self.cmap(table[b"cmap"])
        if not self.glyph:
            stop("%s has no cmap this reads (formats 4 and 12)" % path)

    def at(self, form, off):
        return struct.unpack_from(form, self.d, off)

    def cmap(self, base):
        subs = {}
        for i in range(self.at(">H", base + 2)[0]):
            platform, encoding, off = self.at(">HHI", base + 4 + 8 * i)
            subs[platform, encoding] = base + off
        for key in ((3, 10), (0, 4), (0, 6), (3, 1), (0, 3)):
            if key not in subs:
                continue
            s, out = subs[key], {}
            form = self.at(">H", s)[0]
            if form == 12:
                for i in range(self.at(">I", s + 12)[0]):
                    first, last, glyph = self.at(">III", s + 16 + 12 * i)
                    out.update(zip(range(first, last + 1), range(glyph, glyph + last - first + 1)))
            elif form == 4:
                n = self.at(">H", s + 6)[0] // 2
                many = ">%dH" % n
                ends, starts = self.at(many, s + 14), self.at(many, s + 16 + 2 * n)
                deltas, offs_at = self.at(many, s + 16 + 4 * n), s + 16 + 6 * n
                offs = self.at(many, offs_at)
                for i in range(n):
                    for c in range(starts[i], ends[i] + 1):
                        glyph = c
                        if offs[i]:
                            glyph = self.at(">H", offs_at + 2 * i + offs[i] + 2 * (c - starts[i]))[0]
                            if not glyph:
                                continue
                        out[c] = (glyph + deltas[i]) & 0xFFFF
                out.pop(0xFFFF, None)
            else:
                continue
            return {c: g for c, g in out.items() if g}
        return {}

    def advance(self, c, px):
        """In whole pixels. A character the face lacks is as wide as glyph 0."""
        units = self.advances[min(self.glyph.get(ord(c), 0), len(self.advances) - 1)]
        # FreeType's scale in 16.16 and its width in 26.6, then a whole pixel
        scale = ((px * 64 << 16) + self.em // 2) // self.em
        return ((units * scale + 0x8000 >> 16) + 32) >> 6

    def lacks(self, text):
        """lacks in text.c"""
        return sum(1 for c in text if c > " " and c != "\u00a0" and ord(c) not in self.glyph)


def face_for(faces, lang, text):
    """face_for in text.c: one face for the whole text, the one that lacks least."""
    best = faces["lexend"]
    if text.isascii():
        return best
    least = best.lacks(text)
    first = [lang[:2]] if lang[:2] in REST else []
    cyrillic = ["ru"] if any("\u0400" <= c <= "\u04ff" for c in text) else []
    for name in cyrillic + first + [r for r in REST if r not in first]:
        if not least:
            break
        lacks = faces[name].lacks(text)
        if lacks < least:
            least, best = lacks, faces[name]
    return best


def breaks_anywhere(c):
    """breaks_anywhere in text.c"""
    c = ord(c)
    return 0x2E80 <= c <= 0x9FFF or 0xF900 <= c <= 0xFAFF or 0xFF00 <= c <= 0xFFEF or 0x20000 <= c <= 0x2FFFF


def wrap(face, px, text, maxw):
    """zy__wrap in text.c: the lines, each as (text, its width)."""
    sums = [0]
    for c in text:
        sums.append(sums[-1] + face.advance(c, px))
    lines, start = [], 0
    while start < len(text):
        fit, p = None, start
        while True:
            c = text[p] if p < len(text) else "\n"
            if c in " \n" or breaks_anywhere(c):
                here = p if c in " \n" else p + 1
                if here > start and sums[here] - sums[start] > maxw:
                    break
                if here > start or c == "\n":
                    fit = here
                if c == "\n":
                    break
            p += 1
        if fit is None:
            # One word wider than the room: what fits of it, one character at least
            fit = max(start + 1, bisect.bisect_right(sums, sums[start] + maxw) - 1)
        end = fit
        while end > start and text[end - 1] == " ":
            end -= 1
        lines.append((text[start:end], sums[end] - sums[start]))
        if text[fit:fit + 1] == "\n":
            fit += 1
        else:
            while text[fit:fit + 1] == " ":
                fit += 1
        start = fit
    return lines


# ---- The handhelds ----

Handheld = collections.namedtuple("Handheld", "id name px room")


def defined(path, pattern, what):
    m = re.search(pattern, slurp(path), re.M)
    if not m:
        stop("%s does not say %s" % (path, what))
    return int(m.group(1))


def handhelds(margin):
    tokens = os.path.join(SDK, "include", "zyper", "tokens.h")
    meta, side, pad = (defined(tokens, r"^#define\s+%s\s+(\d+)\b" % n, n) for n in ("ZY_TYPE_META", "ZY_MARGIN", "ZY_SPACE_5"))
    out = []
    for path in sorted(glob.glob(os.path.join(SDK, "facts", "*.txt"))):
        said = dict(line.split(" ", 1) for line in slurp(path).splitlines() if re.match(r"(id|name|units|scale) ", line))
        try:
            wide, scale = int(said["units"].split()[0]), float(said["scale"])
            # zy__role_px in text.c, on zy__pxf in look.c
            px = max(1, int(meta * scale + 0.5))
            # `most` of zy__popup_draw in popup.c, through zy_px in look.c
            room = int((wide - 2 * side - 2 * pad) * scale + 0.5)
            out.append(Handheld(said["id"], said["name"], px, int(room * (100 - margin) / 100)))
        except (KeyError, ValueError, IndexError) as e:
            stop("%s: no id, name, units or scale this can read (%s)" % (path, e))
    if not out:
        stop("no handheld in %s" % os.path.join(SDK, "facts"))
    return out


def percent(word):
    value = float(word)
    if not 0 <= value < 100:
        raise argparse.ArgumentTypeError("from 0 to less than 100")
    return value


def main():
    ask = argparse.ArgumentParser(description="Fails if a pop-up text of an app would be cut on a handheld.")
    ask.add_argument("app", metavar="APP_DIR")
    ask.add_argument("--call", action="append", default=[], metavar="NAME", help="a function of the app that shows a pop-up")
    ask.add_argument("--margin", type=percent, default=3, metavar="PERCENT", help="the part of the room kept free (3)")
    ask.add_argument("--list", action="store_true", help="print each text and its worst case")
    ask = ask.parse_args()

    sources = sorted(glob.glob(os.path.join(ask.app, "*.c")) + glob.glob(os.path.join(ask.app, "src", "*.c")))
    if not sources:
        stop("no C source in %s or its src/" % ask.app)
    langs = {os.path.basename(p)[:-4]: words(p) for p in sorted(glob.glob(os.path.join(ask.app, "i18n", "*.txt")))
             if not p.endswith(".about.txt")}
    ids = "en" in langs
    known = set(langs["en"]) if ids else {k for have in langs.values() for k in have}

    where, silent = {}, []
    for path in sources:
        for line, texts in calls(path, {"zy_popup", *ask.call}):
            at = "%s:%d" % (os.path.relpath(path, ask.app), line)
            mine = [t for t, translated in texts if t and (t in known or translated and not ids)]
            for t in mine:
                where.setdefault(t, []).append(at)
            if not mine:
                silent.append(at)

    # The English text is the key where there is no en.txt. A language without
    # a key shows the English (zy_tr in look.c), which is measured as English.
    say = {"en": langs["en"] if ids else {k: k for k in where}}
    say.update((lang, have) for lang, have in langs.items() if lang != "en")

    machines = handhelds(ask.margin)
    narrow = min(machines, key=lambda h: h.room / h.px)
    faces = {name: Face(os.path.join(FONTS, f)) for name, f in FILES.items()}
    # The bytes a pop-up keeps, its last one the end's: zy_popup copies no more
    keeps = defined(os.path.join(SDK, "src", "internal.h"), r"\bpopup\[(\d+)\]", "how long a pop-up is") - 1

    failures, cut = [], set()
    if ask.list:
        print("The worst case of each text on the narrowest handheld, %s (%s): %d pixels a line (%g%% less than it has), letters of %d"
              % (narrow.id, narrow.name, narrow.room, ask.margin, narrow.px))
    for key in where:
        worst = None
        for lang, have in say.items():
            text = have.get(key)
            if not text:
                continue
            face = face_for(faces, lang, text)
            size = len(text.encode())
            notes = "; has a value: longer on screen" if VALUE.search(text) else ""
            if size > keeps:
                notes += "; %d bytes, and a pop-up keeps %d" % (size, keeps)
            for h in machines:
                lines = wrap(face, h.px, text, h.room)
                if len(lines) > LINES or size > keeps:
                    failures.append("%s %s: %d lines, %d characters: %s%s" % (lang, h.id, len(lines), len(text), key, notes))
                    cut.add((lang, key))
                if h is narrow:
                    # The lines before the last are full: no word more goes in them
                    full = 100 * (len(lines) - 1 + lines[-1][1] / h.room) / LINES
                    if not worst or (len(lines), full) > worst[:2]:
                        worst = (len(lines), full, lang, text, notes)
        if ask.list and worst:
            print("%s (%s)" % (key, ", ".join(where[key])))
            print("    %s: %d line%s, %d%% of the room%s: %s"
                  % (worst[2], worst[0], "" if worst[0] == 1 else "s", worst[1] + 0.5, worst[4], worst[3]))
    if ask.list:
        for at in silent:
            print("%s: no text of the app in this call, so nothing is measured" % at)
    for line in failures:
        print(line)
    if failures:
        print("check-popups: FAIL (%d text%s would be cut)" % (len(cut), "" if len(cut) == 1 else "s"))
        return 1
    print("check-popups: PASS (%d texts in %d languages on %d handhelds, the room less %g%%)"
          % (len(where), len(say), len(machines), ask.margin))
    return 0


if __name__ == "__main__":
    sys.exit(main())

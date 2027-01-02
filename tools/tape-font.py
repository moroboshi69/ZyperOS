#!/usr/bin/env python3
"""Build design/fonts/tape.ttf: a video recorder's letters as a font, for
Album's pages with VHS Effect on (DESIGN.md 11.68).

    python3 tools/tape-font.py            # writes it
    python3 tools/tape-font.py --check    # the one there is this one

The letters are diatom/src/tapefont.h's, 5 x 7 dots, which a rewind and a
clip's own controls are written in, so Album's pages and a tape's picture are
in one hand. What those need no sign for is drawn here, and a letter with a
mark is its letter under the mark. Small letters are capitals, as a recorder
has no others. No fontTools: a dot is a square, and the file's tables are
written as they are.
"""
import math, re, struct, sys, unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "design/fonts/tape.ttf"
DOT = 100                                # units; 1000 to the em, so capitals are Lexend's 700
UP, DOWN, WIDE = 1000, -250, 600         # Lexend's own line, so the words stand where they did

OWN = {                                  # a row a number, the leftmost dot its highest bit
    '"': (10, 10, 10, 0, 0, 0, 0), "#": (10, 10, 31, 10, 31, 10, 10), "$": (4, 15, 20, 14, 5, 30, 4),
    "%": (24, 25, 2, 4, 8, 19, 3), "(": (2, 4, 8, 8, 8, 4, 2), ")": (8, 4, 2, 2, 2, 4, 8),
    "*": (0, 21, 14, 31, 14, 21, 0), ";": (0, 4, 4, 0, 4, 4, 8), "=": (0, 0, 31, 0, 31, 0, 0),
    "@": (14, 17, 23, 21, 23, 16, 15), "[": (14, 8, 8, 8, 8, 8, 14), "\\": (16, 16, 8, 4, 2, 1, 1),
    "]": (14, 2, 2, 2, 2, 2, 14), "`": (8, 4, 0, 0, 0, 0, 0), "{": (3, 4, 4, 24, 4, 4, 3),
    "|": (4, 4, 4, 4, 4, 4, 4), "}": (24, 4, 4, 3, 4, 4, 24), "~": (0, 0, 8, 21, 2, 0, 0),
    # Diatom has its arrows at these four, which a file's name has as themselves
    "<": (1, 2, 4, 8, 4, 2, 1), ">": (16, 8, 4, 2, 4, 8, 16), "^": (4, 10, 17, 0, 0, 0, 0), "_": (0, 0, 0, 0, 0, 0, 31),
    "\u00b7": (0, 0, 0, 12, 12, 0, 0), "\u2022": (0, 0, 14, 14, 14, 0, 0), "\u00d7": (0, 17, 10, 4, 10, 17, 0),
    "\u2018": (2, 4, 4, 0, 0, 0, 0), "\u2019": (4, 4, 8, 0, 0, 0, 0), "\u201a": (0, 0, 0, 0, 4, 4, 8),
    "\u201c": (5, 10, 10, 0, 0, 0, 0), "\u201d": (10, 10, 20, 0, 0, 0, 0), "\u201e": (0, 0, 0, 0, 10, 10, 20),
    "\u2013": (0, 0, 0, 31, 0, 0, 0), "\u2014": (0, 0, 0, 31, 0, 0, 0), "\u2026": (0, 0, 0, 0, 0, 0, 21),
    "\u00ab": (0, 5, 10, 20, 10, 5, 0), "\u00bb": (0, 20, 10, 5, 10, 20, 0), "\u2039": (0, 2, 4, 8, 4, 2, 0), "\u203a": (0, 8, 4, 2, 4, 8, 0),
    "\u00a1": (4, 0, 4, 4, 4, 4, 4), "\u00bf": (4, 0, 4, 12, 16, 17, 14), "\u00ba": (14, 17, 14, 0, 31, 0, 0), "\u00b0": (12, 18, 18, 12, 0, 0, 0),
    "\u00df": (12, 18, 18, 20, 18, 17, 22), "\u0110": (14, 9, 9, 29, 9, 9, 14), "\u00d8": (14, 17, 19, 21, 25, 17, 14), "\u0141": (16, 16, 20, 24, 16, 16, 31),
    "\u00c6": (15, 20, 20, 31, 20, 20, 23), "\u0152": (15, 20, 20, 23, 20, 20, 15), "\u2713": (0, 1, 1, 2, 18, 12, 4), "\u266a": (2, 3, 2, 2, 14, 30, 12),
    "\u00a0": (0,) * 7, " ": (0,) * 7,
}
ABOVE = {0x300: (8, 4), 0x301: (2, 4), 0x302: (4, 10), 0x303: (13, 22), 0x304: (14, 0), 0x306: (17, 14), 0x307: (4, 0), 0x308: (10, 0), 0x30a: (4, 10), 0x30c: (10, 4), 0x30b: (5, 10)}
BELOW = {0x323: (0, 4), 0x326: (4, 8), 0x327: (4, 8), 0x328: (4, 6)}


def letters():
    """Each character's dots: {(column, rows up from the line)}"""
    src = (ROOT / "diatom/src/tapefont.h").read_text()
    rows = {chr(int(c)): tuple(int(x) for x in v.split(",") if x.strip())
            for c, v in re.findall(r"\[(\d+)\] = \{([^{}]*)\}", src) if int(c) >= 32}
    arrows = {"\u25c0": rows["<"], "\u25b6": rows[">"], "\u25b2": rows["^"], "\u25bc": rows["_"]}
    rows.update(OWN)
    rows.update(arrows)
    dots = {c: {(x, 6 - y) for y, r in enumerate(v) for x in range(5) if r >> (4 - x) & 1} for c, v in rows.items()}
    for code in range(0xC0, 0x180):
        # The capital's: a small letter is one too
        up = chr(code).upper()
        parts = unicodedata.normalize("NFD", up) if len(up) == 1 else ""
        if len(parts) == 2 and parts[0] in dots and (ord(parts[1]) in ABOVE or ord(parts[1]) in BELOW):
            k = ord(parts[1])
            at = {(x, 9 - y) for y, r in enumerate(ABOVE.get(k, ())) for x in range(5) if r >> (4 - x) & 1}
            at |= {(x, -1 - y) for y, r in enumerate(BELOW.get(k, ())) for x in range(5) if r >> (4 - x) & 1}
            dots[chr(code)] = dots[parts[0]] | at
    for c in list(dots):
        low = c.lower()
        if len(low) == 1 and low not in dots: dots[low] = dots[c]
    dots["\u0131"] = dots["I"]
    return dots


def outline(dots):
    """A glyf entry: each run of dots in a row a rectangle, as tall as the run goes on above it"""
    boxes, last = [], {}
    for y in sorted({y for _, y in dots}):
        x = 0
        while x < 5:
            at = x
            while (x, y) in dots: x += 1
            if x == at:
                x += 1
                continue
            up = last.get((at, x, y))
            if up is None:
                up = len(boxes)
                boxes.append(None)
                last[up] = y * DOT
            boxes[up] = (at * DOT, last[up], x * DOT, (y + 1) * DOT)
            last[(at, x, y + 1)] = up
    if not boxes: return b""
    pts = [p for a, b, c, d in boxes for p in ((a, b), (a, d), (c, d), (c, b))]
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    out = struct.pack(">hhhhh", len(boxes), min(xs), min(ys), max(xs), max(ys))
    out += b"".join(struct.pack(">H", 4 * i + 3) for i in range(len(boxes))) + b"\0\0" + b"\1" * len(pts)
    for axis in (xs, ys):
        was = 0
        for v in axis:
            out += struct.pack(">h", v - was)
            was = v
    return out + b"\0" * (-len(out) % 4)


def powers(n):
    """What a table's head has for a search by halves: the greatest power of 2 to n, and its exponent"""
    k = int(math.log2(n))
    return 1 << k, k


def checksum(d):
    d += b"\0" * (-len(d) % 4)
    return sum(struct.unpack(">%dI" % (len(d) // 4), d)) & 0xFFFFFFFF


def font(dots):
    codes = sorted(map(ord, dots))
    n = len(codes) + 1
    glyf, loca = b"", [0]
    for d in [{(x, y) for x in range(5) for y in range(7) if x in (0, 4) or y in (0, 6)}] + [dots[chr(c)] for c in codes]:
        glyf += outline(d)
        loca.append(len(glyf))
    segs = [(c, (i + 1 - c) & 0xFFFF) for i, c in enumerate(codes)] + [(0xFFFF, 1)]
    s, (p, k) = len(segs), powers(len(segs))
    sub = struct.pack(">HHHHHHH", 4, 16 + 8 * s, 0, s * 2, p * 2, k, (s - p) * 2)
    ends = b"".join(struct.pack(">H", c) for c, _ in segs)
    sub += ends + b"\0\0" + ends + b"".join(struct.pack(">H", d) for _, d in segs) + b"\0\0" * s
    most = max(len(outline(d)) for d in dots.values()) // 10
    names, recs, text = ("ZyperOS Tape", "Regular", "ZyperOS Tape", "ZyperOS Tape", "1", "ZyperOSTape"), b"", b""
    for i, v in enumerate(names):
        b = v.encode("utf-16-be")
        recs += struct.pack(">HHHHHH", 3, 1, 0x409, i + 1, len(b), len(text))
        text += b
    tables = {
        "cmap": struct.pack(">HHHHI", 0, 1, 3, 1, 12) + sub,
        "glyf": glyf,
        "head": struct.pack(">IIIIHHQQhhhhHHhhh", 0x10000, 0x10000, 0, 0x5F0F3CF5, 3, 1000, 0, 0, 0, -200, 500, 1000, 0, 8, 2, 1, 0),
        "hhea": struct.pack(">IhhhHhhhhhhhhhhhH", 0x10000, UP, DOWN, 0, WIDE, 0, 0, 500, 1, 0, 0, 0, 0, 0, 0, 0, n),
        # How far in each begins, as its own outline has it
        "hmtx": b"".join(struct.pack(">Hh", WIDE, struct.unpack_from(">h", glyf, loca[i] + 2)[0] if loca[i + 1] > loca[i] else 0) for i in range(n)),
        "loca": b"".join(struct.pack(">I", x) for x in loca),
        "maxp": struct.pack(">IHHHHHHHHHHHHHH", 0x10000, n, most * 4, most, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0),
        "name": struct.pack(">HHH", 0, len(names), 6 + 12 * len(names)) + recs + text,
        "post": struct.pack(">IIhhIIIII", 0x30000, 0, -100, 50, 1, 0, 0, 0, 0),
        "OS/2": struct.pack(">HhHHHhhhhhhhhhhh10sIIII4sHHHhhhHH", 3, WIDE, 400, 5, 0, 650, 600, 0, 75, 650, 600, 0, 350, 50, 250, 0, b"\0" * 10,
                            1, 0, 0, 0, b"ZYPR", 64, 32, 0xFFFF, UP, DOWN, 0, UP, -DOWN) + struct.pack(">IIhhHHH", 1, 0, 700, 700, 0, 32, 1),
    }
    p, k = powers(len(tables))
    head, body, at = struct.pack(">IHHHH", 0x10000, len(tables), p * 16, k, (len(tables) - p) * 16), b"", 12 + 16 * len(tables)
    for tag in sorted(tables):
        d = tables[tag]
        head += tag.encode() + struct.pack(">III", checksum(d), at + len(body), len(d))
        if tag == "head": whole = at + len(body) + 8
        body += d + b"\0" * (-len(d) % 4)
    out = bytearray(head + body)
    struct.pack_into(">I", out, whole, (0xB1B0AFBA - checksum(bytes(out))) & 0xFFFFFFFF)
    return bytes(out)


def main():
    made = font(letters())
    if "--check" in sys.argv:
        if not OUT.exists() or OUT.read_bytes() != made: raise SystemExit("tape.ttf is not tools/tape-font.py's: run it")
        print("tape-font: ok")
        return
    OUT.write_bytes(made)
    print(f"{OUT.relative_to(ROOT)}: {len(letters())} letters, {len(made)} bytes")


if __name__ == "__main__":
    main()

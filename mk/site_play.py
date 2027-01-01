#!/usr/bin/env python3
"""The Player 2 page for zyperos.com's demo phone: OUT/play-demo/.

python3 mk/site_play.py --out OUT

The landing page's Player 2 section shows a phone, and the page in it is the
play page itself, the files the handheld serves (res/web/play), so the demo
and the handheld never show different pads. Where the handheld would be is
site/play-demo/demo.js, a stand-in that speaks its messages; the game it
shows is the landing page's own (site/player-two.js).

Copied as they are: every script and style sheet of the page's own that
index.html loads (so a file the play page gains comes too), and Zyper
(res/web/zyper.svg). Changed, each change checked so that a new play page
cannot leave it undone without a failed build:

- frame.css: the handheld's two font files become the site's Lexend
  (/fonts/, the header's own faces under the page's family name)
- index.html, once a language as <code>.html: the handheld's /i18n.js
  becomes that language's words (res/web/i18n/<code>.js, here as
  i18n/<code>.js), demo.css comes after the page's style sheets and demo.js
  before play.js, and it asks search engines to leave it out
- theme.css, the handheld's own look, is empty: the page's own colors
- host.js, what the handheld plays, says a game whose picture it sends

Every file a page here names has a version of its content in its address
(?v=), as the landing page's own scripts have, and so has the page's address
in the landing page's frame (data-p2-v, which site/player-two.js puts there).
Such a file is kept for a year, the pages themselves never: the rules are
written here too, at the end of the build's _headers, one for each file named.
A browser keeps a script for hours: with one name for every version, a
visitor who came back had the new landing page with the pad.js of before.
"""
import argparse
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PLAY = ROOT / "res/web/play"
WORDS = ROOT / "res/web/i18n"
DEMO = ROOT / "site/play-demo"
CHANGED = ("frame.css", "theme.css", "host.js")


def fail(message):
    print("site_play:", message, file=sys.stderr)
    sys.exit(1)


def swap(text, old, new, what, count=1):
    if text.count(old) != count:
        fail(f"{what}: expected {count} of {old!r}")
    return text.replace(old, new)


def own_files(page):
    """The page's own scripts and style sheets, the ones made here left out:
    as index.html loads them, so none is left behind"""
    names = re.findall(r'<(?:script src|link rel="stylesheet" href)="([^"/:]+)"', page)
    if "play.js" not in names or any(c not in names for c in CHANGED):
        fail(f"index.html: expected play.js, {' and '.join(CHANGED)} among what it loads, got {names}")
    return [n for n in names if n not in CHANGED]


def faces():
    """The header's Lexend faces, under the play page's family name"""
    css = (ROOT / "site/header.css").read_text(encoding="utf-8")
    found = re.findall(r"@font-face \{ font-family: Lexend; [^}]*\}", css)
    if len(found) != 6:
        fail("site/header.css: expected Lexend's six faces")
    return "\n".join(f.replace("font-family: Lexend;", 'font-family: "ZyperOS";') for f in found)


def version(data):
    return hashlib.sha256(data).hexdigest()[:12]


def versioned(page, out, named):
    """Each file the page names, with its content's version in the address;
    named collects them"""
    def one(m):
        f = out / m[2]
        if not f.is_file():
            fail(f"index.html names {m[2]}, which the demo has not")
        named.add(m[2])
        return f'{m[1]}="{m[2]}?v={version(f.read_bytes())}"'
    return re.sub(r'\b(href|src)="([^"]+)"', one, page)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    site = Path(ap.parse_args().out)
    out = site / "play-demo"
    (out / "i18n").mkdir(parents=True, exist_ok=True)
    page = (PLAY / "index.html").read_text(encoding="utf-8")
    for name in own_files(page):
        shutil.copyfile(PLAY / name, out / name)
    for f in DEMO.iterdir():
        shutil.copyfile(f, out / f.name)
    shutil.copyfile(ROOT / "res/web/zyper.svg", out / "zyper.svg")
    (out / "theme.css").write_text("/* The demo has no handheld: the page's own colors */\n", encoding="utf-8")

    (out / "host.js").write_text("window.ZYPERNET = { ds: false };\n", encoding="utf-8")

    css = (PLAY / "frame.css").read_text(encoding="utf-8")
    own = re.findall(r'@font-face \{\s*font-family: "ZyperOS";[^}]*\}\n', css)
    if len(own) != 2 or "menu.ttf" not in own[0] or "title.ttf" not in own[1]:
        fail("frame.css: expected the two faces of menu.ttf and title.ttf")
    css = css.replace(own[0], faces() + "\n").replace(own[1], "")
    (out / "frame.css").write_text(css, encoding="utf-8")

    page = swap(page, '<link rel="stylesheet" href="theme.css">',
                '<link rel="stylesheet" href="theme.css">\n<link rel="stylesheet" href="demo.css">', "index.html")
    # No page of the site's own: out of the search engines, and said so in
    # the words every page of the build has (mk/blog.py --check)
    page = swap(page, '<title></title>', '<title>Player 2</title>\n<meta name="robots" content="noindex">\n'
                '<meta name="description" content="The Player 2 page of ZyperOS, as zyperos.com\'s demo phone shows it.">', "index.html")
    page = swap(page, '<script src="play.js"></script>',
                '<script src="demo.js"></script>\n<script src="play.js"></script>', "index.html")
    languages = json.loads((ROOT / "site/i18n/languages.json").read_text(encoding="utf-8"))["languages"]
    pages, named = [], set()
    for code in (l["code"] for l in languages):
        words = WORDS / f"{code}.js"
        if not words.is_file():
            fail(f"res/web/i18n has no {code}.js")
        shutil.copyfile(words, out / "i18n" / f"{code}.js")
        text = swap(page, '<script src="/i18n.js"></script>', f'<script src="i18n/{code}.js"></script>', "index.html")
        text = swap(text, '<html lang="en">', f'<html lang="{code}">', "index.html")
        text = versioned(text, out, named)
        (out / f"{code}.html").write_text(text, encoding="utf-8")
        pages.append(text)
    # The landing page's frame, in each language: one version for them all
    now = version("".join(pages).encode())
    for l in languages:
        home = site / l["dir"] / "index.html"
        text = swap(home.read_text(encoding="utf-8"), "<iframe data-p2-page ", f'<iframe data-p2-page data-p2-v="{now}" ', str(home))
        home.write_text(text, encoding="utf-8")
    rules = site / "_headers"
    text = rules.read_text(encoding="utf-8")
    if "/play-demo/" in text:
        fail("_headers has rules for /play-demo/ already: they are written here")
    rules.write_text(text.rstrip("\n") + "\n# The demo phone's files (mk/site_play.py), never its pages\n" + "".join(
        f"/play-demo/{n}\n  Cache-Control: public, max-age=31536000, immutable\n" for n in sorted(named)), encoding="utf-8")


if __name__ == "__main__":
    main()

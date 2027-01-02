#!/usr/bin/env python3
"""The Nintendo DS guest's page on zyperos.com: OUT/play/.

python3 mk/site_guest.py --out OUT

The page is the handheld's own (res/web/play), so the two never differ. It is
here too because Safari on iOS 27 compiles no code on a page from a plain http
address, which a handheld's page always is, and the browser's DS then runs at
a few frames a second. The code on the handheld's screen opens this one.

Of its own it has site/play:
- start.js, in the page's head: reads the code after the #, and sends each
  phone that is fast on the handheld's page on to that
- direct.js: WebRTC to the handheld in place of the page's WebSocket
- sw.js: the page is kept on the phone, for a hotspot with no internet
- ds.js and ds.wasm: the DS emulator, the two files of
  mk/build-dsperate-wasm.sh, held to the sums in it

Changed, as mk/site_play.py does for the demo: the two font files become the
site's Lexend, theme.css is empty, host.js says a Nintendo DS, and the words of
every language are in one words.js, from which the browser's own language is
taken.

Nothing of the page may go to a server. Its rule in _headers says so to the
browser: no script, style, picture or connection but this site's own files. A
visit's count or a script that somebody adds to the whole site stays out.
"""
import argparse
import base64
import hashlib
import json
import re
import shutil
from pathlib import Path

from site_play import PLAY, ROOT, WORDS, faces, fail, own_files, swap, version

OWN = ROOT / "site/play"
LATER = ("ds-loading.css", "ds-view.js", "ds-loading.js", "guest.js", "ds-worker.js")   # what play.js loads for a DS
CORE = ("ds.js", "ds.wasm")
RULE = """
# The Nintendo DS guest's page (mk/site_guest.py): this site's own files and nothing else
/play/*
  Cache-Control: no-cache
  Content-Security-Policy: default-src 'none'; script-src 'self' '%s' 'wasm-unsafe-eval'; worker-src 'self'; connect-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; font-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'
  Referrer-Policy: no-referrer
  X-Content-Type-Options: nosniff
"""
PICK = """/* SPDX-License-Identifier: GPL-3.0-only */
/* Written by mk/site_guest.py: the page's words (res/strings), the browser's language */
window.ZYPEROS_PLURAL = n => n === 1 ? 0 : 1;
window.ZYPEROS_STRINGS = (all => {
	for (const want of navigator.languages || [navigator.language]) {
		const code = Object.keys(all).find(c => c.toLowerCase() === want.toLowerCase()) ||
			Object.keys(all).find(c => c.split('-')[0] === want.toLowerCase().split('-')[0]);
		if (code) { document.documentElement.lang = window.ZYPEROS_LANG = code; return all[code]; }
	}
	window.ZYPEROS_LANG = 'en';
	return all.en;
})(%s);
"""


def sha256(data):
    """As a browser writes it (Subresource Integrity)"""
    return "sha256-" + base64.b64encode(hashlib.sha256(data).digest()).decode()


def core():
    """The emulator, as the build's script made it: its sums are there"""
    made = (ROOT / "mk/build-dsperate-wasm.sh").read_text(encoding="utf-8")
    for name, key in zip(CORE, ("js_sha", "wasm_sha")):
        want = re.search(rf"^{key}=([0-9a-f]{{64}})$", made, re.M)
        if not want or hashlib.sha256((OWN / name).read_bytes()).hexdigest() != want[1]:
            fail(f"site/play/{name} is not the one of mk/build-dsperate-wasm.sh: copy vendor/zypernet/{name} here")


def words(page):
    """Each language's words, those that the page and its scripts name"""
    used = set(re.findall(r'data-t(?:-aria)?="([\w.]+)"', page))
    for f in [*PLAY.glob("*.js"), *OWN.glob("*.js")]:
        used |= set(re.findall(r"'((?:play|gate)\.[\w.]+)'", f.read_text(encoding="utf-8")))
    out = {}
    for l in json.loads((ROOT / "site/i18n/languages.json").read_text(encoding="utf-8"))["languages"]:
        text = (WORDS / f"{l['code']}.js").read_text(encoding="utf-8")
        mine = dict(re.findall(r'^  "([\w.]+)": (".*"),?$', text, re.M))   # tools/i18n.py writes one a line
        out[l["code"]] = {k: json.loads(mine[k]) for k in sorted(used) if k in mine}
    return PICK % json.dumps(out, ensure_ascii=False, separators=(",", ":"))


def build(site):
    out = site / "play"
    out.mkdir(parents=True, exist_ok=True)
    core()
    page = (PLAY / "index.html").read_text(encoding="utf-8")
    for name in (*own_files(page), *LATER):
        shutil.copyfile(PLAY / name, out / name)
    for name in ("direct.js", *CORE):
        shutil.copyfile(OWN / name, out / name)
    shutil.copyfile(ROOT / "res/web/zyper.svg", out / "zyper.svg")
    (out / "theme.css").write_text("/* No handheld's look here: the page's own colors */\n", encoding="utf-8")
    (out / "host.js").write_text("window.ZYPERNET = { ds: true };\n", encoding="utf-8")
    (out / "words.js").write_text(words(page), encoding="utf-8")

    css = (PLAY / "frame.css").read_text(encoding="utf-8")
    own = re.findall(r'@font-face \{\s*font-family: "ZyperOS";[^}]*\}\n', css)
    if len(own) != 2 or "menu.ttf" not in own[0] or "title.ttf" not in own[1]:
        fail("frame.css: expected the two faces of menu.ttf and title.ttf")
    lexend = faces()
    (out / "frame.css").write_text(css.replace(own[0], lexend + "\n").replace(own[1], ""), encoding="utf-8")

    start = "\n" + (OWN / "start.js").read_text(encoding="utf-8")
    if "</script" in start:
        fail("start.js may not end a script")
    page = swap(page, "<title></title>", "<title>Nintendo DS</title>\n<meta name=\"robots\" content=\"noindex\">\n"
                "<meta name=\"referrer\" content=\"no-referrer\">\n"
                "<meta name=\"description\" content=\"Play a friend's Nintendo DS game from their ZyperOS handheld.\">\n"
                f"<script>{start}</script>", "index.html")
    page = swap(page, '<script src="/i18n.js"></script>', '<script src="words.js"></script>', "index.html")
    page = swap(page, '<script src="play.js"></script>', '<script src="direct.js"></script>\n<script src="play.js"></script>', "index.html")
    (out / "index.html").write_text(page, encoding="utf-8")

    # One version for all of it, so that the kept page is whole. What it is
    # served with is kept too, so another rule is another version.
    fonts = sorted(set(re.findall(r"url\((/fonts/[^)]+)\)", lexend)))
    files = ["./", *sorted(f.name for f in out.iterdir() if f.name not in ("index.html", "sw.js")), *fonts]
    sums = [sha256((out / "index.html" if f == "./" else site / f[1:] if f[0] == "/" else out / f).read_bytes()) for f in files]
    worker = (OWN / "sw.js").read_text(encoding="utf-8")
    rule = RULE % sha256(start.encode())
    worker = swap(worker, "@VERSION@", version("".join([*sums, rule]).encode()), "sw.js")
    worker = swap(worker, "'@FILES@'", ", ".join(f"['{f}', '{s}']" for f, s in zip(files, sums)), "sw.js")
    (out / "sw.js").write_text(worker, encoding="utf-8")

    rules = site / "_headers"
    text = rules.read_text(encoding="utf-8")
    if "\n/play/" in text:
        fail("_headers has rules for /play/ already: they are written here")
    rules.write_text(text.rstrip("\n") + rule, encoding="utf-8")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    build(Path(ap.parse_args().out))

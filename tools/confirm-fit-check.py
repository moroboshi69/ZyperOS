#!/usr/bin/env python3
"""Every question with two answers fits, in every language, on every handheld
(src/confirmq.h, src/ds/confirm.h, DESIGN.md 11.3).

    python3 tools/confirm-fit-check.py          (make check-confirm)

The host launcher, as each handheld, lays out each question in each language
with the inventory's own words (--confirm-fit; src/shots.c's shot_ask_text:
Delete Game and Delete Screenshot with "Castlevania - Symphony of the Night")
and says, a line a question, how it laid it out. This fails on a question
whose answers are not side by side, whose words are not all shown whole (a
heading or an answer cut), whose question scrolls, whose lines are not its
words (a space where a line was joined to a word that has none), or whose
panel is taller than the room a panel has (the canvas less the status
corner's band and the margin under it); and on a question or a language
missing.

Which questions there are is read from the table of src/confirmq.c, by name
(table_names), and the launcher's lines are held against those names, so a
question the launcher leaves out is named. No number of questions is written
here: one was, and two changes that each added a question each raised it by
one from the same number, so joined they agreed on a number one short, with
no conflict (tools/confirm-check.c says the same of its own).

A question about an app has rows of what the
app asks for, laid out at their most (four rows, two reasons of 60
characters, and the sentence of the whole card): where they do not all fit
they stand in a window the player moves, which is said in the table, and
each row and the sentence must fit that window alone. Update App's two rows
fit with no window on every handheld. Every question's answers stand
confirm-inset from the panel's sides and menu-pad from its foot, a menu
panel's own foot, by the tokens in src/ds/layout.h. The rule over the answers has its room
before the rows have theirs, and is there at every place of a window: rows
that fit only by pushing it out stand in the window. A window is as tall as the most it shows
before its last place, never as tall as the room: at their most, at no place
before the last does more than half a row of it stand empty. While rows are
hidden under a window
the right answer reads Next and A on it reads on; its slab, its neighbour's
and the panel are laid out again with the window at its end, where it reads
Install, and must be the same to the unit, in the same type: the word
changes and nothing else moves. The panel
is as wide on the Smart Pro's wide canvas as on the 4:3 screens (menu_most_w,
my rule for the 4:3 room); with its profile in the tree it is laid out
there too.

Then the fallbacks, with a name made long on purpose: Delete Game's question in
**meta** when **menu** does not fit, and scrolling in its room only past that,
the answers side by side all the while. It prints the table: per language and
handheld, the most lines a question takes and the questions in **meta**.
"""
import importlib.util
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("rs", ROOT / "tools" / "readme-shots.py")
R = importlib.util.module_from_spec(spec)
spec.loader.exec_module(R)

# Every handheld in config/handhelds (tools/handhelds.py); on a wide canvas
# (the Smart Pro's, #398) the panel is its 4:3 width in the middle of it
sys.path.insert(0, str(ROOT / "tools"))
from handhelds import ids  # noqa: E402
DEVICES = tuple(ids())
LANGS = ("en", "zh-Hans", "es", "pt-BR", "fr", "de", "ja", "it", "vi", "ko", "ru")
# A row of the table of questions: [CQ_GAME_DELETE] = { "game-delete", ...
TABLE = re.compile(r'^\s*\[CQ_[A-Z0-9_]+\]\s*=\s*\{\s*"([^"]+)"', re.M)
# One answer alone, as wide as the panel (CQ_ONE): why a port closed, where no
# report can change it
ONE = {"why-retroarch", "why-memory", "why-portmaster", "why-files", "why-room"}
LINE = re.compile(r"confirm-fit: (\S+) (\S+) side=(\d) small=(\d) meta=(\d) lines=(\d+) scroll=(\d) "
                  r"whole=(\d) heading=(\d) rule=(\d) w=(\d+) h=(\d+) more=(\d+) rowfit=(\d) slab=(\d) "
                  r"reads=(\d) band=(\d+) foot=(-?\d+) inset=(-?\d+) words=(\d)")
# Half of a row of what an app asks for (confirm-ask-row and its line of
# support, 100): the most of a rows' window that may stand empty
HALF_ROW = 50
# The questions with rows of what an app asks for: the rule over their
# answers is there at every place of the rows, windowed or not
ROWED = ("app-install", "app-update")


def token(name):
    """A layout token's value, from the header the launcher is built with"""
    m = re.search(r"^#define %s\s+(\d+)" % name, (ROOT / "src/ds/layout.h").read_text(), re.M)
    if not m:
        sys.exit("confirm-fit: no %s in src/ds/layout.h" % name)
    return int(m.group(1))


# The answers' slabs from the panel: confirm-inset from its sides, and
# menu-pad from its foot, a menu panel's own foot under its last row
# (DESIGN.md 11.3): a question and a menu stand on the same base
INSET, FOOT = token("DS_CONFIRM_INSET"), token("DS_MENU_PAD")
# A panel's room on a canvas: under the status corner's band (MENU_TOP), over
# the margin at the foot (MENU_MARGIN), src/panel.h
PANEL_TOP, PANEL_MARGIN = 96, 24
# A page that ends in the same two answers (src/ds/confirm.h's
# ds_answers): Share Games' offer with the most it lists. The answers side by
# side and whole, the foot of what it lists, the rule, the answers' top and
# foot, and the top of the keys under them
PAGE = re.compile(r"answers-page: (\S+) (\S+) side=(\d) whole=(\d) rows=(\d+) rule=(\d+) top=(\d+) "
                  r"foot=(\d+) keys=(\d+)")


def table_names(source=None):
    """The questions' names, as the table of src/confirmq.c has them: a source
    apart from the launcher's own lines, which are held against it"""
    return set(TABLE.findall(Path(source or ROOT / "src/confirmq.c").read_text()))


def unlike(where, laid, table):
    """What is wrong with the questions laid out at `where`, against the
    table: those not laid out, and those laid out that the table does not
    have, each by name. An empty list when they are the table's"""
    out = []
    gone, more = sorted(table - laid), sorted(laid - table)
    if gone:
        out.append("%s: %d of %d questions not laid out: %s" % (where, len(gone), len(table), ", ".join(gone)))
    if more:
        out.append("%s: laid out, and no question of src/confirmq.c: %s" % (where, ", ".join(more)))
    return out


def lay(device, tmp, item=None):
    card = Path(tmp) / "card"
    if not card.exists():
        R.demo_card(card, None, {"artwork": {}})
        (card / "ZyperOS/.last").write_text("PS1\n" + R.FOCUS + ".chd\n")
    cmd = [str(ROOT / "build-native/zyperos"), "--shot", str(Path(tmp) / "s.png"), "--lang", "en",
           "--screen", "systems", "--status", "10:08 24h wifi=off batt=82", "--device", device,
           "--confirm-fit"]
    if item:
        cmd += ["--ask", "game-delete", item]
    r = subprocess.run(cmd, cwd=ROOT, env=R.env_for(card), text=True, errors="replace",
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)
    rows = {}
    for m in LINE.finditer(r.stdout):
        code, name, *v = m.groups()
        rows[(code, name)] = dict(zip(("side", "small", "meta", "lines", "scroll", "whole", "heading",
                                       "rule", "w", "h", "more", "rowfit", "slab", "reads", "band", "foot",
                                       "inset", "words"), map(int, v)))
    r.pages = {}
    for m in PAGE.finditer(r.stdout):
        code, name, *v = m.groups()
        r.pages[(code, name)] = dict(zip(("side", "whole", "rows", "rule", "top", "foot", "keys"), map(int, v)))
    return r, rows


def canvas_h(png):
    """A shot's height: its canvas's, in units"""
    with open(png, "rb") as f:
        head = f.read(24)
    return struct.unpack(">I", head[20:24])[0]


def main():
    binary = ROOT / "build-native" / "zyperos"
    # Before anything is laid out: with no names to hold the launcher's lines
    # against, every question could be missing and nothing would say so
    table = table_names()
    if not table:
        print("FAIL no question's name found in src/confirmq.c: its table was not read")
        return 1
    if subprocess.call(["pkg-config", "--exists", "sdl2", "SDL2_image", "SDL2_ttf"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) != 0:
        print("skipped: no SDL2 here to build the launcher with")
        return 0
    if not binary.is_file():
        print("FAIL no build-native/zyperos: make native first")
        return 1
    fails = []
    for device in DEVICES:
        with tempfile.TemporaryDirectory() as tmp:
            r, rows = lay(device, tmp)
            if r.returncode:
                fails.append("%s: the launcher ended with %d: %s" % (device, r.returncode, r.stdout[-400:]))
                continue
            fails += unlike(device, {n for (_, n) in rows}, table)
            print("  %s: the most lines a question takes, and the questions in meta" % device)
            room = canvas_h(Path(tmp) / "s.png") - PANEL_TOP - PANEL_MARGIN
            for code in LANGS:
                mine = {n: v for (c, n), v in rows.items() if c == code}
                fails += unlike("%s %s" % (device, code), set(mine), table)
                for n, v in sorted(mine.items()):
                    if n in ONE:
                        if v["side"]:
                            fails.append("%s %s %s: one answer, laid out as two" % (device, code, n))
                    elif not v["side"]:
                        fails.append("%s %s %s: the answers stacked" % (device, code, n))
                    if v["scroll"]:
                        fails.append("%s %s %s: the question scrolls (%d lines in meta)" % (device, code, n, v["lines"]))
                    elif not v["whole"]:
                        fails.append("%s %s %s: a word cut (the heading or an answer)" % (device, code, n))
                    if not v["scroll"] and not v["words"]:
                        fails.append("%s %s %s: the lines do not say the question as it is written "
                                     "(a space put in a word, or one lost)" % (device, code, n))
                    if v["h"] > room:
                        fails.append("%s %s %s: the panel is %d units tall in a room of %d" % (device, code, n, v["h"], room))
                    if not v["rowfit"]:
                        fails.append("%s %s %s: a row of what it asks for, or the sentence under them, is taller "
                                     "than the rows' window" % (device, code, n))
                    if not v["slab"]:
                        fails.append("%s %s %s: the answers' slabs or the panel are not the same with the rows' "
                                     "window at its start (Next) and at its end" % (device, code, n))
                    if not v["reads"]:
                        fails.append("%s %s %s: the right answer does not read on exactly while rows are hidden "
                                     "under the window" % (device, code, n))
                    if v["foot"] != FOOT:
                        fails.append("%s %s %s: the answers stand %d from the panel's foot, not menu-pad's %d"
                                     % (device, code, n, v["foot"], FOOT))
                    if v["inset"] != INSET:
                        fails.append("%s %s %s: the answers stand %d from the panel's side, not confirm-inset's %d"
                                     % (device, code, n, v["inset"], INSET))
                    if n in ROWED and not v["rule"]:
                        fails.append("%s %s %s: no rule over the answers at one of the places of its rows: the last "
                                     "row stands on them" % (device, code, n))
                    if v["band"] > HALF_ROW:
                        fails.append("%s %s %s: %d units of the rows' window stand empty under its rows at a place "
                                     "before its last, more than half a row" % (device, code, n, v["band"]))
                    if v["more"] and n != "app-install":
                        fails.append("%s %s %s: its rows stand in a window (%d steps): only Install App's four "
                                     "rows and the sentence may" % (device, code, n, v["more"]))
                    if v["heading"] > 1:
                        print("    note: %s %s %s: the heading on two lines" % (device, code, n))
                most = max(mine.values(), key=lambda v: (v["meta"], v["lines"]), default=None)
                meta = sorted(n for n, v in mine.items() if v["meta"])
                worst = [n for n, v in mine.items() if most and v["lines"] == most["lines"] and v["meta"] == most["meta"]]
                print("    %-7s %s, %s; in meta: %s; small answers: %s; rows in a window: %s" % (
                    code, "%d lines%s" % (most["lines"], " (meta)" if most["meta"] else "") if most else "-",
                    ", ".join(sorted(worst)[:3]), ", ".join(meta) or "none",
                    ", ".join(sorted(n for n, v in mine.items() if v["small"])) or "none",
                    ", ".join("%s (%d steps)" % (n, v["more"]) for n, v in sorted(mine.items()) if v["more"]) or "none"))
            # The page that ends in the two answers (Share Games' offer with
            # the most it lists): what it lists, the rule, the answers side by
            # side and the keys, one under the other and none over another
            for code, page in ((c, p) for c in LANGS for p in ("share-offer", "share-offer-port")):
                v = r.pages.get((code, page))
                if not v:
                    fails.append("%s %s: %s was not laid out" % (device, code, page))
                elif not v["side"] or not v["whole"] or not v["rows"] <= v["rule"] < v["top"] < v["foot"] < v["keys"]:
                    fails.append("%s %s %s: its rows, its answers and its keys do not fit the page: %s"
                                 % (device, code, page, v))
            gd = rows.get(("de", "game-delete"))
            if gd:
                print("    Delete Game, Castlevania - Symphony of the Night, de: %d lines in %s" % (
                    gd["lines"], "meta" if gd["meta"] else "menu"))
            # The fallbacks, on a name made long on purpose. A canvas taller
            # than 768 units (src/canvasfit.h: the R36S Plus's 1056, the
            # Smart Pro's 912, the Brick Pro's 888) gives the question the
            # added height: a long name fits whole in **menu** there, and
            # the longest a question's sentence holds (src/confirmq.c, 511
            # bytes) whole and not scrolling, in **menu** where the canvas
            # is 1024 high or more (its 8 lines), in **meta** where less
            # height was added
            long_name = "Castlevania - Symphony of the Night " * 3
            high = canvas_h(Path(tmp) / "s.png")
            tall, roomy = high > 768, high >= 1024
            r, rows = lay(device, tmp, long_name.strip())
            v = rows.get(("en", "game-delete"))
            if tall:
                if not v or v["meta"] or v["scroll"] or not v["side"] or not v["whole"]:
                    fails.append("%s: a long name does not fit Delete Game's question whole in the taller "
                                 "canvas's room: %s" % (device, v))
            elif not v or not v["meta"] or v["scroll"] or not v["side"] or not v["whole"]:
                fails.append("%s: a long name does not take Delete Game's question to meta, whole: %s" % (device, v))
            r, rows = lay(device, tmp, (long_name * 4).strip())
            v = rows.get(("en", "game-delete"))
            if tall:
                if not v or (roomy and v["meta"]) or v["scroll"] or not v["side"] or not v["whole"]:
                    fails.append("%s: the longest name does not fit Delete Game's question whole in the "
                                 "taller canvas's room (%d units high%s): %s"
                                 % (device, high, ", in menu" if roomy else "", v))
            elif not v or not v["meta"] or not v["scroll"] or not v["side"]:
                fails.append("%s: a name too long even for meta does not scroll: %s" % (device, v))
    for f in fails:
        print("FAIL " + f)
    if not fails:
        print("check-confirm: %d questions in %d languages on %s: side by side, nothing cut, nothing "
              "sliding, the answer that reads on in a slab that holds still" % (len(table), len(LANGS),
                                                                                ", ".join(DEVICES)))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

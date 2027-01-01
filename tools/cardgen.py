#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""What an app with the card permission may ask of a card, written out as
lists: the BIOS names for the system's own doer (src/cardbios.h), and the
names at a card's top that are the system's with the same BIOS names, and
the design each folder of a card wears, for the app SDK
(sdk/src/cardnames.h).

    cardgen.py bios OUT     write src/cardbios.h
    cardgen.py runs OUT     write src/cardruns.h
    cardgen.py sdk OUT      write sdk/src/cardnames.h
    cardgen.py bios|runs|sdk  print it

The BIOS names are config/systems.cfg's: every name of a shelf's disc bios
field and of a bios line, which is what the launcher's "needs Bios/..." line
under a game reads (src/biosfile.h), and every name of a firmware-of line,
which the launcher asks for under no game: a file its system runs without,
or looks for in another place too. Each has the shelf it is for, and the
SDK's list says which kind it is. The names at a card's top are
src/cardown.h's lists.

The folders whose games are programs (src/cardruns.h) are config/systems.cfg's
too: every system says what its games are in a files line, `data` or
`programs`, and a system with no such line, or a line for no system, stops
this program: a new system is not added without the answer. A system that
says `programs` gives its shelf's folder and each of its es names, which an
app's box keeps read only in a games root and at a card's top, and the
folders its fourth field names, each one folder in a folder of the card's
top.

The design a folder wears is the launcher's own table, read where the
launcher has it: the card's own folders from File Transfer's places
(src/xfer.c's add_root lines and res/web/app.js's PLACE_ICON), a shelf's
folder from its sys line and its es line in config/systems.cfg, the key
its tag draws with from src/home.c's asset_for, and the keys there are
from src/systemart_data.h.

The SDK (sdk/) is under the MIT license and links nothing of the launcher;
what it has of the system's is data written out for it, as its facts, its
looks and its words are. make sdk-facts writes both files; make check-sdk
and make check-zyapp write them again and compare.
"""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
SYSTEMS = ROOT / "config" / "systems.cfg"
CARDOWN = ROOT / "src" / "cardown.h"
CARDASK = ROOT / "src" / "cardask.h"
XFER = ROOT / "src" / "xfer.c"
HARE = ROOT / "src" / "hare.c"
WEBAPP = ROOT / "res" / "web" / "app.js"
HOME = ROOT / "src" / "home.c"
SYSTEMART = ROOT / "src" / "systemart_data.h"

# What a name at a card's top may not have in it (src/cardask.c's
# cardask_name_new, which a BIOS name's parts are held to here as well)
BAD = set('"*/:<>?\\|')


def macro_names(path, macro):
    """The names of one X(...) list of a header, in its order."""
    text = path.read_text(encoding="utf-8")
    found = re.search(r"#define %s\(X\)((?:\s*\\\n\s*X\(\"[^\"]*\"\))+)" % re.escape(macro), text)
    if not found:
        sys.exit("cardgen: %s has no list %s(X), one X(\"name\") a line" % (path.name, macro))
    return re.findall(r'X\("([^"]*)"\)', found.group(1))


def bios_most():
    text = CARDASK.read_text(encoding="utf-8")
    found = re.search(r"#define CARDASK_BIOS_MOST \((\d+)u \* 1024 \* 1024\)", text)
    if not found:
        sys.exit("cardgen: src/cardask.h does not say CARDASK_BIOS_MOST as (Nu * 1024 * 1024)")
    return int(found.group(1)) * 1024 * 1024


def part_ok(part):
    return (0 < len(part.encode("utf-8")) <= 255 and part.isascii() and not (set(part) & BAD)
            and all(32 <= ord(c) < 127 for c in part) and part[0] not in ". " and part[-1] not in ". ")


def bios():
    """[(name, system, optional)] in the file's order, and the largest size a
    name has. Optional: no disc bios field and no bios line names it, so the
    launcher asks for it under no game."""
    shelves, order, of, sizes, asked = {}, [], {}, {}, set()

    def named(names, tag):
        for name in names.split(","):
            # A folder (a slash at its end, blueMSX's Machines/) is no file an app can put
            if not name or name.endswith("/"):
                continue
            if name not in of:
                order.append(name)
                of[name] = tag
            elif of[name] is None:
                of[name] = tag

    for raw in SYSTEMS.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        fld = line.split("|")
        if fld[0] == "sys" and len(fld) >= 5:
            shelves[fld[4]] = fld[1]
            if len(fld) > 8:
                named(fld[8], fld[4])
                asked.update(n for n in fld[8].split(",") if n)
        elif fld[0] == "bios" and len(fld) in (3, 4):
            named(fld[2], fld[1])
            asked.update(n for n in fld[2].split(",") if n)
        elif fld[0] == "firmware" and len(fld) == 3:
            named(fld[1], None)
            sizes[fld[1]] = [int(n) for n in fld[2].split(",") if n]
        elif fld[0] == "firmware-of" and len(fld) == 3:
            named(fld[1], fld[2])
    runs = [r.lower() for r in macro_names(CARDASK, "CARDASK_BIOS_RUNS")]
    most = bios_most()
    out, largest = [], 0
    for name in order:
        parts = name.split("/")
        if len(parts) > 2 or not all(part_ok(p) for p in parts):
            sys.exit("cardgen: \"%s\" is not a BIOS name an app can put: a file, or one folder and a file, "
                     "plain names both" % name)
        if any(name.lower().startswith(r) for r in runs):
            sys.exit("cardgen: \"%s\" is in a place of Bios/ the system runs programs from "
                     "(src/cardask.h's CARDASK_BIOS_RUNS): no app puts a file there" % name)
        if of[name] is None:
            sys.exit("cardgen: no shelf says it needs %s: a disc bios field, a bios line, or a "
                     "firmware-of|%s|TAG line in config/systems.cfg" % (name, name))
        if of[name] not in shelves:
            sys.exit("cardgen: %s is for %s, which no sys line has" % (name, of[name]))
        # A name the launcher asks for has its size; one it does not ask for
        # has one where the tree knows it, and is any size under the most
        if name not in sizes and name in asked:
            sys.exit("cardgen: %s has no firmware line (its size)" % name)
        if name in sizes and max(sizes[name]) > most:
            sys.exit("cardgen: %s is %d bytes, over the %d a BIOS may be (CARDASK_BIOS_MOST)"
                     % (name, max(sizes[name]), most))
        if name in sizes:
            largest = max(largest, max(sizes[name]))
        out.append((name, shelves[of[name]], name not in asked))
    lowered = [n.lower() for n, _, _ in out]
    if len(set(lowered)) != len(lowered):
        sys.exit("cardgen: two BIOS names that a card holds to be one")
    return out, largest


def quoted(text):
    out = ""
    for byte in text.encode("utf-8"):
        ch = chr(byte)
        if ch in '"\\':
            out += "\\" + ch
        elif 32 <= byte < 127:
            out += ch
        else:
            out += "\\%03o" % byte
    return '"%s"' % out


def bios_h():
    names, largest = bios()
    lines = [
        "/* SPDX-License-Identifier: GPL-3.0-only */",
        "/* The file names a system lists as its BIOS, each with the system it is",
        " * for, in the order of config/systems.cfg (src/cardask.h, \"Bios\").",
        " * GENERATED by tools/cardgen.py: edit config/systems.cfg and run",
        " * `make sdk-facts`. */",
        "#ifndef ZYPEROS_CARDBIOS_H",
        "#define ZYPEROS_CARDBIOS_H",
        "",
        "/* The most bytes a good copy of any of them has */",
        "#define CARDBIOS_LARGEST %du" % largest,
        "",
        "static const struct {",
        "\tconst char *name, *system;",
        "} CARDBIOS[] = {",
    ]
    lines += ["\t{ %s, %s }," % (quoted(n), quoted(s)) for n, s, _ in names]
    lines += ["};", "", "#endif", ""]
    return "\n".join(lines)


def art():
    """The design a folder wears: [(folder at the system card's top, key,
    whether a system's folder in it wears the system's)], [(a shelf's
    folder, key)] under its own name and then under each of
    EmulationStation's, and every key there is."""
    keys = re.findall(r'^\s*\{ "([A-Z0-9]+)", "system-icons/', SYSTEMART.read_text(encoding="utf-8"), re.M)
    if not keys:
        sys.exit("cardgen: src/systemart_data.h lists no design")
    # File Transfer's places: the folder each is on the card, and its design
    places = dict(re.findall(r'add_root\("([a-z0-9]+)",\s*S_[A-Z0-9_]+,\s*"%s/([^"]+)",\s*card_dir', XFER.read_text(encoding="utf-8")))
    icon = re.search(r"const PLACE_ICON = \{([^}]*)\}", WEBAPP.read_text(encoding="utf-8"))
    if not places or not icon:
        sys.exit("cardgen: File Transfer's places are not where they were (src/xfer.c's add_root, res/web/app.js's PLACE_ICON)")
    icons = dict(re.findall(r"([a-z0-9]+):\s*'([A-Z0-9]+)'", icon.group(1)))
    # Two places are not a folder of the card by add_root's own words: the
    # games root, whose name is the table's, and the states, which File
    # Transfer reads from the system's own copy and the card keeps in the
    # folder the table calls Save States
    roots = macro_names(CARDOWN, "CARDOWN_GAMES_NAMES")
    shelf = macro_names(CARDOWN, "CARDOWN_SHELF_NAMES")
    if "Save States" not in shelf:
        sys.exit("cardgen: src/cardown.h has no Save States among the system's folders")
    places.setdefault("roms", roots[0])
    places.setdefault("states", "Save States")
    # The places whose folders are a system's each, and wear its design
    # (DESIGN.md's folder art: a system's folder in ROMs and in Save States)
    holds = re.search(r"^\s*systems = (.*);$", HARE.read_text(encoding="utf-8"), re.M)
    held = re.findall(r'!strcmp\(req, "([a-z0-9]+)"\)', holds.group(1)) if holds else []
    if not held or any(p not in places for p in held):
        sys.exit("cardgen: src/hare.c does not say which places hold the systems' folders (systems = ...)")
    top = []
    for place, key in icons.items():
        if place not in places or key not in keys:
            sys.exit("cardgen: File Transfer's place %s has no folder of the card, or its design %s no picture" % (place, key))
        top.append((places[place], key, place in held))
    # A tag's design: its own key, or the one src/home.c's asset_for reads it as
    alias = dict(re.findall(r'strcmp\(key,"([A-Z0-9]+)"\)\) key="([A-Z0-9]+)"', HOME.read_text(encoding="utf-8")))
    if not alias:
        sys.exit("cardgen: src/home.c's asset_for is not where it was")
    of, order, es = {}, [], {}
    for raw in SYSTEMS.read_text(encoding="utf-8").splitlines():
        fld = raw.strip().split("|")
        if fld[0] == "sys" and len(fld) >= 5:
            key = alias.get(fld[4], fld[4])
            if key in keys:
                of[fld[4]] = key
                order.append((fld[2], fld[4]))
        elif fld[0] == "es" and len(fld) == 3:
            es[fld[1]] = [n for n in fld[2].split(",") if n]
    folders, seen = [], set()
    for names in ([(f, t) for f, t in order], [(n, t) for _, t in order for n in es.get(t, [])]):
        for name, tag in names:
            if name.lower() in seen:
                continue
            seen.add(name.lower())
            folders.append((name, of[tag]))
    return top, folders, keys


def runs():
    """([folder], [(top, folder)]): the folders of the systems whose games
    are programs, each shelf's own and then its es names, in the file's
    order; and the folders they load programs from beside a games root."""
    shelves, es, said, order = {}, {}, {}, []
    for number, raw in enumerate(SYSTEMS.read_text(encoding="utf-8").splitlines(), 1):
        fld = raw.strip().split("|")
        if fld[0] == "sys" and len(fld) >= 5:
            shelves[fld[4]] = fld[2]
            order.append(fld[4])
        elif fld[0] == "es" and len(fld) == 3:
            es[fld[1]] = [n for n in fld[2].split(",") if n]
        elif fld[0] == "files":
            if len(fld) not in (3, 4) or fld[2] not in ("data", "programs") or (len(fld) == 4 and fld[2] != "programs"):
                sys.exit("cardgen: config/systems.cfg line %d is not files|TAG|data, files|TAG|programs or "
                         "files|TAG|programs|TOP/FOLDER[,TOP/FOLDER]" % number)
            if fld[1] in said:
                sys.exit("cardgen: config/systems.cfg says twice what %s's games are (line %d)" % (fld[1], number))
            said[fld[1]] = (fld[2], [n for n in fld[3].split(",") if n] if len(fld) == 4 else [])
    for tag in order:
        if tag not in said:
            sys.exit("cardgen: config/systems.cfg does not say what %s's games are: a line files|%s|data, or "
                     "files|%s|programs where a game is a program the system runs with its own rights "
                     "(an app's box then keeps the system's folder read only)" % (tag, tag, tag))
    for tag in said:
        if tag not in shelves:
            sys.exit("cardgen: config/systems.cfg has a files line for %s, which no sys line has" % tag)
    folders, seen, under = [], set(), []
    for tag in order:
        if said[tag][0] != "programs":
            continue
        for name in [shelves[tag]] + es.get(tag, []):
            if not part_ok(name):
                sys.exit("cardgen: \"%s\" is no folder's name an app's box can keep" % name)
            if name.lower() not in seen:
                seen.add(name.lower())
                folders.append(name)
        for place in said[tag][1]:
            parts = place.split("/")
            if len(parts) != 2 or not all(part_ok(p) for p in parts):
                sys.exit("cardgen: \"%s\" (files|%s) is not TOP/FOLDER: a folder at the card's top and one "
                         "folder in it, plain names both" % (place, tag))
            if (parts[0].lower(), parts[1].lower()) not in [(t.lower(), f.lower()) for t, f in under]:
                under.append((parts[0], parts[1]))
    if not folders or not under:
        sys.exit("cardgen: config/systems.cfg names no system whose games are programs, or none with a folder "
                 "beside the games root: src/cardruns.h's lists would be empty")
    return folders, under


def runs_h():
    folders, under = runs()
    lines = [
        "/* SPDX-License-Identifier: GPL-3.0-only */",
        "/* The folders of the systems whose games are programs, which the system",
        " * runs with its own rights outside any box: no app writes them",
        " * (src/cardown.h, cardown_runs; src/zyrun.h, \"A card in the box\").",
        " * GENERATED by tools/cardgen.py from config/systems.cfg's files lines:",
        " * edit those and run `make sdk-facts`. */",
        "#ifndef ZYPEROS_CARDRUNS_H",
        "#define ZYPEROS_CARDRUNS_H",
        "",
        "/* In a games root, and at a card's top: each such system's folder, under",
        " * its shelf's name and each name EmulationStation has for it */",
        "#define CARDOWN_RUNS_NAMES(X) \\",
    ]
    lines += ["\tX(%s)%s" % (quoted(f), " \\" if i + 1 < len(folders) else "") for i, f in enumerate(folders)]
    lines += [
        "/* ...and the folders such a system loads programs from in a folder of",
        " * the card's top that is the player's: the top folder, then the folder",
        " * in it */",
        "#define CARDOWN_RUNS_IN(X) \\",
    ]
    lines += ["\tX(%s, %s)%s" % (quoted(t), quoted(f), " \\" if i + 1 < len(under) else "") for i, (t, f) in enumerate(under)]
    lines += ["", "#endif", ""]
    return "\n".join(lines)


def sdk_h():
    names, _ = bios()
    lists = [
        ("ZY__CARD_HIDDEN", "CARDOWN_HIDDEN_NAMES", "The system's own, which an app is given empty"),
        ("ZY__CARD_STEMS", "CARDOWN_STEMS", "The same, and every name that is one of these, a dot and more"),
        ("ZY__CARD_KEPT", "CARDOWN_KEPT_NAMES", "What the system runs programs from: read, never written"),
        ("ZY__CARD_GAMES", "CARDOWN_GAMES_NAMES", "A games root"),
        ("ZY__CARD_PORTS", "CARDOWN_PORTS_NAMES", "The folder of a games root that is its ports: read, never written"),
        ("ZY__CARD_SHELF", "CARDOWN_SHELF_NAMES", "The system's folders of the player's files"),
        ("ZY__CARD_LITTER", "CARDOWN_LITTER_NAMES", "A computer's own, shown only where hidden files are"),
    ]
    lines = [
        "/* SPDX-License-Identifier: MIT */",
        "/* The names at a card's top that are ZyperOS's, the file names a system",
        " * lists as its BIOS, and the design each folder of a card wears (card.c,",
        " * art.c): data the system writes out for its library, so an app asks",
        " * zy_card_top_kind, zy_card_bios_known and zy_card_art and keeps no list.",
        " * GENERATED by tools/cardgen.py from the system's own tables and",
        " * config/systems.cfg: edit those and run `make sdk-facts`. */",
        "#ifndef ZYPER_CARDNAMES_H",
        "#define ZYPER_CARDNAMES_H",
        "",
    ]
    for var, macro, what in lists:
        lines.append("/* %s */" % what)
        lines.append("static const char *const %s[] = {" % var)
        lines.append("\t" + " ".join(quoted(n) + "," for n in macro_names(CARDOWN, macro)))
        lines.append("};")
    folders, under = runs()
    lines += [
        "/* A folder of a games root, or at a card's top, whose games are programs the",
        " * system runs with its own rights: read, never written */",
        "static const char *const ZY__CARD_RUNS[] = {",
        "\t" + " ".join(quoted(n) + "," for n in folders),
        "};",
        "/* ...and the folders such a system loads programs from in one of the",
        " * player's folders at a card's top: read, never written */",
        "static const struct {",
        "\tconst char *top, *folder;",
        "} ZY__CARD_RUNS_IN[] = {",
    ]
    lines += ["\t{ %s, %s }," % (quoted(t), quoted(f)) for t, f in under]
    lines += ["};"]
    lines += [
        "",
        "/* A BIOS name's first part is never one that starts as one of these: the",
        " * places of Bios the system runs programs from */",
        "static const char *const ZY__BIOS_RUNS[] = {",
        "\t" + " ".join(quoted(n) + "," for n in macro_names(CARDASK, "CARDASK_BIOS_RUNS")),
        "};",
        "",
        "/* The most bytes a BIOS file may have */",
        "#define ZY__BIOS_MOST %du" % bios_most(),
        "",
        "/* `optional`: its system runs without it, or looks for it in another place",
        " * too, so nothing says it is missing */",
        "static const struct {",
        "\tconst char *name, *system;",
        "\tunsigned char optional;",
        "} ZY__BIOS[] = {",
    ]
    lines += ["\t{ %s, %s, %d }," % (quoted(n), quoted(s), o) for n, s, o in names]
    top, folders, keys = art()
    lines += [
        "};",
        "",
        "/* Every design of the system's art, by its key */",
        "static const char *const ZY__ART_KEYS[] = {",
    ]
    for i in range(0, len(keys), 10):
        lines.append("\t" + " ".join(quoted(k) + "," for k in keys[i:i + 10]))
    lines += [
        "};",
        "",
        "/* The design a folder at the system card's top wears; `systems`: each",
        " * system's folder in it wears the system's own */",
        "static const struct {",
        "\tconst char *folder, *art;",
        "\tunsigned char systems;",
        "} ZY__ART_TOP[] = {",
    ]
    lines += ["\t{ %s, %s, %d }," % (quoted(f), quoted(k), h) for f, k, h in top]
    lines += [
        "};",
        "",
        "/* ...and a system's folder in one of those: under its own name, and after",
        " * those under each name EmulationStation has for it */",
        "static const struct {",
        "\tconst char *folder, *art;",
        "} ZY__ART_SHELF[] = {",
    ]
    lines += ["\t{ %s, %s }," % (quoted(f), quoted(k)) for f, k in folders]
    lines += ["};", "", "#endif", ""]
    return "\n".join(lines)


def main(argv):
    if len(argv) not in (2, 3) or argv[1] not in ("bios", "runs", "sdk"):
        sys.exit(__doc__.strip())
    text = bios_h() if argv[1] == "bios" else runs_h() if argv[1] == "runs" else sdk_h()
    if len(argv) == 3:
        Path(argv[2]).write_text(text, encoding="utf-8")
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main(sys.argv)

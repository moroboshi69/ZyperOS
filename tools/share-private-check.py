#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Share Games' two secrets are marked for a recording (src/private.h).

    make check-share-private

Receive shows the name of the Wi-Fi network the handheld is on, which tells
where the player is, and the four digits that let anyone near on its own
network. With the recorder in the tree (src/private.h) the name goes through
private_name and the page with the digits calls private_mark. Before it there
is nothing to call, so the marks are not asked for; the rest is.

It reads src/share*.[ch], builds nothing, and fails on:

  - a function that touches a network's name, the digits or the password made
    of them, and is not in KNOWN: a new screen, whose line there says how it
    is hidden, or why it shows nothing
  - a function of KNOWN that touches them more or less often than its line
    says: the new one may be shown with no mark
  - with src/private.h there: a name that recv_draw puts into a text past
    private_name, and digits it gives its panel in a block with no
    private_mark

Then it proves itself, with the recorder and without: the marks are put in, in
memory, and that has to pass; each one is taken out, and one more name and one
more code are shown, and each of those has to fail.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TOUCH = re.compile(r"\b(?:ssid|code|pass)\b|\b(?:on_network|menu_wifi|linknet_code|link_passphrase)\s*\(")

# The function: how often it touches one, and what becomes of it
KNOWN = {
    "recv_draw": (4, "shows both: the name by private_name, the digits' page by private_mark"),
    "recv_page": (21, "gives both to recv_draw, and its own network's name, the handheld's, to the log"),
    "lp_draw": (1, "draws the digits its caller gave the panel: that caller marks"),
    "on_network": (5, "finds the name for its caller"),
    "own_stop": (1, "forgets the digits"),
    "share_tick": (3, "asks whether there is a network"),
    "send_flow": (10, "asks whether there is a network, and whether it has a name"),
    "to_list": (5, "networks that are a handheld's own Receive page, listed by the handheld's name"),
    "own_join": (10, "joins with digits typed on the number pad, which marks itself; shows the handheld's name"),
    "share_shot": (1, "a made-up code for a picture"),
    "share_target_same": (2, "compares two networks"),
}


def plain(text):
    """The C source with no comments and no texts, its lines kept"""
    def gap(m):
        s = m.group(0)
        return '""' if s[0] == '"' else "' '" if s[0] == "'" else re.sub(r"[^\n]", " ", s)
    return re.sub(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", gap, text, flags=re.S)


def functions(text):
    """(name, body) of each function: a line at the margin with a (, then its { at the margin"""
    for m in re.finditer(r"^(?!typedef|struct|enum|#)\w[^;{}]*?\b(\w+)\([^;{}]*\)\s*\n\{\n(.*?)^\}", text, re.S | re.M):
        yield m.group(1), m.group(2)


def block(body, at):
    """The innermost { } of `body` around `at`"""
    deep, i = 0, at
    while i > 0:
        i -= 1
        if body[i] == "}":
            deep += 1
        elif body[i] == "{":
            if not deep:
                break
            deep -= 1
    deep, j = 0, at
    while j < len(body):
        if body[j] == "{":
            deep += 1
        elif body[j] == "}":
            if not deep:
                break
            deep -= 1
        j += 1
    return body[i:j]


def judge(sources, recorder):
    bad, seen = [], {}
    for text in sources.values():
        for name, body in functions(plain(text)):
            n = len(TOUCH.findall(body))
            if n:
                seen[name] = seen.get(name, 0) + n
            if name != "recv_draw" or not recorder:
                continue
            for m in re.finditer(r"\brv->ssid\b(?!\[0\])", body):
                if not body[:m.start()].endswith("private_name("):
                    bad.append("recv_draw shows the Wi-Fi network's name past private_name")
            for m in re.finditer(r"\.code\s*=", body):
                if "private_mark();" not in block(body, m.start()):
                    bad.append("recv_draw shows the four digits with no private_mark() beside them")
    for name, n in seen.items():
        if name not in KNOWN:
            bad.append(f"{name} touches the network's name or its digits ({n}) and is not in KNOWN: "
                       "mark what it shows, or say why it shows nothing")
        elif n != KNOWN[name][0]:
            bad.append(f"{name} touches the network's name or its digits {n} times, KNOWN says {KNOWN[name][0]}: "
                       "is the new one marked?")
    bad += [f"{name} of KNOWN touches neither any more, or is gone: take its line out" for name in KNOWN if name not in seen]
    return bad


TAG = ("rv->self, rv->ssid);", "rv->self, private_name(rv->ssid));")
MARK = ("v.code = rv->code;", "v.code = rv->code;\n\t\tprivate_mark();")


def prove(sources):
    """What the reading above has to say of sources changed in memory; the lines where it does not"""
    name = "share_screen.c"
    text = sources[name]
    for bare, marked in (TAG, MARK):
        if marked.split()[-1] not in text and text.count(bare) == 1:
            text = text.replace(bare, marked)
    if TAG[1] not in text or not re.search(r"v\.code = rv->code;\s*private_mark\(\);", text):
        return ["the lines recv_draw shows them by are written another way now: TAG and MARK here find none"]
    loose = re.sub(r"(v\.code = rv->code;\s*)private_mark\(\);", r"\1", text)
    page = "static void recv_page(app *a)\n{\n"
    wrong = []

    def expect(what, changed, recorder, fails):
        if bool(judge({**sources, name: changed}, recorder)) != fails:
            wrong.append(f"{what}, {'with' if recorder else 'without'} the recorder: "
                         + ("nothing said" if fails else "a fault where there is none"))

    expect("both marked", text, True, False)
    expect("no tag on the name", text.replace(TAG[1], TAG[0]), True, True)
    expect("no mark for the digits", loose, True, True)
    expect("the digits' mark in a comment", loose.replace(MARK[0], MARK[0] + " /* private_mark(); */"), True, True)
    expect("the digits' mark in another block", loose.replace("v.big = T(S_SHARE_OWN_STARTING);",
           "v.big = T(S_SHARE_OWN_STARTING);\n\t\tprivate_mark();", 1), True, True)
    for recorder in (True, False):
        expect("the name on one more page", text.replace(page, page + "\tsay(a, \"\", G.ssid);\n"), recorder, True)
        expect("the digits on a new page", text + "\nstatic void other_page(app *a)\n{\n\tsay(a, \"\", G.code);\n}\n",
               recorder, True)
    return wrong


def main():
    sources = {p.name: p.read_text() for p in sorted((ROOT / "src").glob("share*.[ch]"))
               if not p.name.startswith("shareview")}
    recorder = (ROOT / "src/private.h").exists()
    bad = judge(sources, recorder)
    for b in bad:
        print("  FAIL " + b)
    if not bad:
        bad = prove(sources)
        for b in bad:
            print("  FAIL the check itself: " + b)
    if bad:
        print(f"FAIL: {len(bad)} in Share Games' screens, " + ("with" if recorder else "without") + " the recorder in the tree")
        return 1
    print(f"ok check-share-private: {len(KNOWN)} functions touch the Wi-Fi network's name or the digits, one shows them; "
          + ("both are marked" if recorder else "no recorder in the tree, so no mark is asked for")
          + "; each mark taken out and each new place is caught")
    return 0


if __name__ == "__main__":
    sys.exit(main())

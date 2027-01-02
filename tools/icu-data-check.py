#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ICU's data is made smaller for the .NET ports and keeps all they read.

Runs plastron's board/zyperos/patches/icu/icu-data.sh over a made-up ICU data
file with made-up icupkg, derb and genrb, which do what ICU's do as far as the
script goes: list, take out, put in, and refuse data whose parts are missing
(ICU's own are built with the image, not on every computer that checks). Part
of make check-portlibs.
"""
import json
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOARD = os.path.join(ROOT, "plastron", "buildroot")
SCRIPT = os.path.join(BOARD, "board", "zyperos", "patches", "icu", "icu-data.sh")
bad = 0


def ck(ok, what):
    global bad
    print("  ok    " + what if ok else "  FAIL  " + what)
    bad += not ok


# One program under three names. A data file is a JSON object, name to
# contents; a compiled root.res is its text, with the names it was told are
# parts as a list in front
TOOL = r'''#!%s -I
import json, os, re, sys
me, a = os.path.basename(sys.argv[0]), sys.argv[1:]
def opt(name):
    return a[a.index(name) + 1]
if me == "derb":
    parts, text = json.load(open(os.path.join(opt("-s"), a[-1])))
    out = "// dumped by derb\nroot{\n    %%%%DEPENDENCY{\n" + "".join('        "%%s",\n' %% p for p in parts) + "    }\n" + text + "}\n"
    open(os.path.join(opt("-d"), "root.txt"), "w").write(out)
elif me == "genrb":
    text = open(os.path.join(opt("-s"), a[-1])).read()
    parts = re.findall(r':process\(dependency\) *\{ "([^"]+)" \}', text)
    body = text.split("root{\n", 1)[1].rsplit("}\n", 1)[0].replace(":process(dependency)", "")
    json.dump([parts, body], open(os.path.join(opt("-d"), "root.res"), "w"))
else:
    data = json.load(open(a[-1]))
    if "-l" in a:
        print("\n".join(data))
    elif "-x" in a:
        to = os.path.join(opt("-d"), opt("-x"))
        os.makedirs(os.path.dirname(to), exist_ok=True)
        open(to, "w").write(data[opt("-x")])
    else:
        src = opt("-s")
        for f in (opt("-a"), opt("-r")):
            if not f.endswith(".txt"):
                sys.exit("icupkg: not an ICU data file: " + f)
        for n in open(os.path.join(src, opt("-r"))).read().split():
            del data[n]
        for n in open(os.path.join(src, opt("-a"))).read().split():
            data[n] = open(os.path.join(src, n)).read()
        gone = [p for p in json.loads(data["brkitr/root.res"])[0] if "brkitr/" + p not in data]
        if gone:
            sys.exit("Item brkitr/root.res depends on missing item brkitr/" + gone[0])
        json.dump(data, open(a[-1], "w"))
''' % sys.executable

RULES = ["char", "line", "line_loose", "sent", "title", "word"]
TEXT = ('    Version { "48" }\n    boundaries{\n        grapheme { "char.brk" }\n        line { "line.brk" }\n'
        '        line_loose { "line_loose.brk" }\n        sentence { "sent.brk" }\n        title { "title.brk" }\n'
        '        word { "word.brk" }\n    }\n    dictionaries{\n        Hani { "cjdict.dict" }\n'
        '        Thai { "thaidict.dict" }\n    }\n    lstm{\n        Thai { "Thai_model.res" }\n    }\n')
STAYS = ["root.res", "ja.res", "pt_BR.res", "cnvalias.icu", "nfkc.nrm", "uts46.nrm", "zoneinfo64.res", "supplementalData.res",
         "coll/root.res", "coll/ucadata.icu", "curr/ja.res", "lang/de.res", "region/zh_Hant.res", "zone/fr.res",
         "rbnf/en.res", "brkitr/ja.res", "brkitr/root.res"] + ["brkitr/%s.brk" % r for r in RULES]
GOES = ["ibm-943_P15A-2003.cnv", "brkitr/cjdict.dict", "brkitr/thaidict.dict", "unit/de.res", "translit/el.res",
        "unames.icu", "confusables.cfu", "rfc3491.spp"]


def icu(without=(), text=TEXT):
    d = {n: "x" for n in STAYS + GOES if n not in without}
    d["brkitr/root.res"] = json.dumps([[r + ".brk" for r in RULES] + ["cjdict.dict", "thaidict.dict"], text])
    return d


with tempfile.TemporaryDirectory() as tmp:
    for name in ("icupkg", "derb", "genrb"):
        p = os.path.join(tmp, name)
        open(p, "w").write(TOOL)
        os.chmod(p, 0o755)

    def run(data=None, n=[0]):
        """The script over DATA, or over the last one once more"""
        if data is not None:
            n[0] += 1
            os.mkdir(os.path.join(tmp, str(n[0])))
        f = os.path.join(tmp, str(n[0]), "icudt78l.dat")
        if data is not None:
            json.dump(data, open(f, "w"))
        r = subprocess.run(["sh", SCRIPT] + [os.path.join(tmp, t) for t in ("icupkg", "derb", "genrb")] + [f],
                           capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr, json.load(open(f))

    print("plastron's patches/icu/icu-data.sh over a made-up ICU data file")
    s, out, now = run(icu())
    ck(s == 0 and sorted(now) == sorted(STAYS), "what .NET never reads is out, and nothing else" + ("" if s == 0 else ": " + out))
    parts, text = json.loads(now.get("brkitr/root.res", '[[],""]'))
    ck(parts == [r + ".brk" for r in RULES] and 'word { "word.brk" }' in text and "dict" not in text and "lstm" not in text,
       "brkitr/root.res keeps its rules, each still named as a part, and names no dictionary")
    s, out, again = run()
    ck(s == 0 and again == now, "ICU configured once more: the data stays as it is")
    for gone in GOES:
        if gone == "brkitr/cjdict.dict":
            continue
        lost = [gone, "brkitr/cjdict.dict"] if gone.endswith(".dict") else [gone]
        d = icu(lost)
        s, out, now = run(d)
        ck(s != 0 and now == d, "an ICU that keeps %s some other way: the build stops" % gone)
    d = icu(text=TEXT.replace("        word {", "        words {"))
    s, out, now = run(d)
    ck(s != 0 and now == d, "an ICU whose break rules are written another way: the build stops")

    os.rename(os.path.join(tmp, "derb"), os.path.join(tmp, "no-derb"))
    d = icu()
    s, out, now = run(d)
    ck(s != 0 and now == d and "/derb: a host-icu" in out, "a host's ICU without derb: the build stops, and says what builds it")

    mk = open(os.path.join(BOARD, "external.mk")).read()
    ck("board/zyperos/patches/icu/icu-data.sh" in mk and "ICU_PRE_CONFIGURE_HOOKS += PLASTRON_ICU_DATA" in mk,
       "external.mk runs it before ICU is configured")
    # ICU builds derb only with icuio, and Buildroot's icu.mk says no to that:
    # configure takes the last word
    opts = subprocess.run(["make", "-s", "--no-print-directory", "-f", "-", "opts"], capture_output=True, text=True,
                          input="BR2_PACKAGE_ICU = y\nqstrip = $(strip $(subst \",,$(1)))\n"
                                "HOST_ICU_CONF_OPTS = --disable-tests --disable-icuio --disable-layout\n"
                                "include %s/external.mk\nopts:\n\t@echo $(HOST_ICU_CONF_OPTS)\n" % BOARD,
                          env=dict(os.environ, BR2_EXTERNAL_PX2_PATH=BOARD, MAKEFLAGS="")).stdout.split()
    ck([o for o in opts if "icuio" in o][-1:] == ["--enable-icuio"],
       "the host's ICU is built with icuio, for derb (%s)" % " ".join(opts))

sys.exit(1 if bad else 0)

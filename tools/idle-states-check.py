#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The Allwinner handhelds' cores idle as their firmware can.

A core's deeper idle states (cpu-idle-states in the device tree) are asked of
the firmware with PSCI's CPU_SUSPEND. The boot loaders here carry TF-A with its
native power code for these chips, which turns cores on and off, powers the
handheld off and restarts it, and has no suspend. A state the tree offers all
the same is tried and refused at every longer idle: the core saves its context,
hands its tick to the broadcast timer and takes both back, for nothing. So no
tree of these boards may offer one. A tree that takes a kernel's own base (the
Smart Pro S's) deletes the property from every core that has it there.

  python3 tools/idle-states-check.py

Text only: no compiler, no device.
"""
import glob
import re
import sys

NATIVE = {      # the boards whose loader script builds TF-A for an Allwinner chip
    "brick": "plastron/scripts/build-brick-bootloader.sh",
    "smartpro": "plastron/scripts/build-brick-bootloader.sh",
    "smartpros": "plastron/scripts/build-smartpros-bootloader.sh",
    "rg35xxsp": "plastron/scripts/build-rg35xxsp-bootloader.sh",
}
OFFERS = re.compile(r"^\s*cpu-idle-states\s*=", re.M)
STATE = re.compile(r'compatible\s*=\s*"arm,idle-state"')
DROPS = re.compile(r"^\s*/delete-property/\s+cpu-idle-states\s*;", re.M)


def plain(text):
    """The tree without its comments"""
    return re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", text, flags=re.S))


def faults(text):
    """What a tree's own text offers that the firmware lacks"""
    t = plain(text)
    out = []
    if OFFERS.search(t):
        out.append("%d cores offer an idle state" % len(OFFERS.findall(t)))
    if STATE.search(t):
        out.append("an idle state is described")
    if "sun55iw3p1.dtsi" in t and len(DROPS.findall(t)) != 8:
        out.append("the BSP's tree offers one on 8 cores, %d are taken out" % len(DROPS.findall(t)))
    return out


def main():
    bad = 0

    def ok(cond, what):
        nonlocal bad
        bad += not cond
        print("  %s %s" % ("ok  " if cond else "FAIL", what))

    # the rule itself: what must be seen is seen
    core = "cpu0: cpu@0 {\n\t%s\n};\n"
    ok(faults(core % "cpu-idle-states = <&CPU_SLEEP_0>;"), "a core that offers a state is seen")
    ok(not faults(core % "/* cpu-idle-states = <&CPU_SLEEP_0>; */"), "a comment is no offer")
    ok(faults('#include "sun55iw3p1.dtsi"\n' + "&cpu0 {\n\t/delete-property/ cpu-idle-states;\n};\n" * 7),
       "one core of eight left with the BSP's is seen")

    for board, script in NATIVE.items():
        with open(script, encoding="utf-8") as f:
            ok(re.search(r"PLAT=sun5\w+", f.read()), "%s: its loader's TF-A is Allwinner's (%s)" % (board, script.split("/")[-1]))
        trees = sorted(glob.glob("plastron/buildroot/board/%s/dts/*.dts" % board))
        ok(trees, "%s: its trees are there" % board)
        for path in trees:
            with open(path, encoding="utf-8") as f:
                why = faults(f.read())
            ok(not why, "%s%s" % (path.split("/")[-1], ": " + ", ".join(why) if why else ": the cores idle in WFI alone"))
    print("idle-states-check: %s" % ("%d failed" % bad if bad else "ok"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

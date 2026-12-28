#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""make check-axp2202-usb-current: on a computer's USB port the battery fills.

An AXP2202's USB input has two currents in its device tree node (compatible
x-powers,axp2202-usb-power-supply): pmu_usbpc_cur, a computer's port, and
pmu_usbad_cur, a charger. X-Powers' axp2202_usb_power (the Smart Pro S's
kernel) sets the input to pmu_usbpc_cur as the cable comes in and, 5 s later,
to pmu_usbad_cur, unless a limit below pmu_usbad_cur was asked for in the
meantime (axp2202_usb_set_current_fsm); the USB device controller asks for
pmu_usbpc_cur at a computer's bus reset. With the two the same, a computer
kept the charger's 2500 mA limit and the Smart Pro S's battery stopped near
85% (PR 976). TrimUI's own trees have 500 and 2500.

So in each board tree that has the node, pmu_usbpc_cur is below
pmu_usbad_cur, and both are named (the driver's defaults differ from copy to
copy). A tree's /include/ files are read first and a later &label { } block
overrides, as dtc does.

  axp2202-usb-current-check.py
      Every tree under plastron/buildroot/board/*/dts. Host Python, no
      device.
"""
import glob
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
BOARDS = os.path.join(ROOT, 'plastron', 'buildroot', 'board')
COMPATIBLE = 'x-powers,axp2202-usb-power-supply'

failed = []


def check(ok, what):
    print(('  ok   ' if ok else '  FAIL ') + what)
    if not ok:
        failed.append(what)
    return ok


def uncommented(text):
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def tree(path, seen=()):
    """The tree's text with its /include/ files in their places"""
    if path in seen:
        return ''
    out = []
    for line in uncommented(open(path, encoding='utf-8').read()).split('\n'):
        m = re.match(r'\s*/include/\s+"([^"]+)"', line)
        out.append(tree(os.path.join(os.path.dirname(path), m.group(1)), seen + (path,))
                   if m else line)
    return '\n'.join(out)


def body(text, brace):
    """The text between the brace at `brace` and its match"""
    depth = 0
    for j in range(brace, len(text)):
        if text[j] == '{':
            depth += 1
        elif text[j] == '}':
            depth -= 1
            if depth == 0:
                return text[brace + 1:j]
    return ''


def opening(text, at):
    """The brace that opens the node `at` is in"""
    depth = 0
    for j in range(at, -1, -1):
        if text[j] == '}':
            depth += 1
        elif text[j] == '{':
            if depth == 0:
                return j
            depth -= 1
    return -1


def own(block):
    """The node's own properties, its child nodes left out"""
    out, depth = [], 0
    for c in block:
        depth += c == '{'
        if depth == 0:
            out.append(c)
        depth -= c == '}'
    return ''.join(out)


def props(text):
    """Each node with the compatible: its properties, &label blocks over them"""
    nodes = []
    for m in re.finditer(r'compatible\s*=\s*"%s"' % re.escape(COMPATIBLE), text):
        b = opening(text, m.start())
        if b < 0:
            continue
        head = text[text.rfind('\n', 0, b) + 1:b]
        label = re.match(r'\s*([\w-]+)\s*:', head)
        blocks = [own(body(text, b))]
        if label:
            for r in re.finditer(r'&%s\s*\{' % re.escape(label.group(1)), text[b:]):
                blocks.append(own(body(text, b + r.end() - 1)))
        p = {}
        for blk in blocks:
            for k, v in re.findall(r'\b(pmu_usb(?:pc|ad)_cur)\s*=\s*<\s*(\w+)\s*>', blk):
                p[k] = int(v, 0)
        nodes.append(p)
    return nodes


def main():
    trees = sorted(glob.glob(os.path.join(BOARDS, '*', 'dts', '*.dts')))
    held = 0
    for path in trees:
        name = os.path.relpath(path, BOARDS)
        for p in props(tree(path)):
            held += 1
            pc, ad = p.get('pmu_usbpc_cur'), p.get('pmu_usbad_cur')
            if not check(pc is not None and ad is not None,
                         '%s: its AXP2202 USB node names pmu_usbpc_cur and pmu_usbad_cur' % name):
                continue
            check(pc < ad, '%s: a computer\'s port %d mA, below a charger\'s %d mA' % (name, pc, ad))
    check(held > 0, 'a board tree has an AXP2202 USB node (%d trees read)' % len(trees))
    if failed:
        print('axp2202-usb-current-check: %d failed' % len(failed))
        return 1
    print('axp2202-usb-current-check: all held')
    return 0


if __name__ == '__main__':
    sys.exit(main())

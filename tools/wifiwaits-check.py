#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-wifi-waits: no page waits for wpa_cli, and no hotspot's end waits.

wifi_status is a fork of wpa_cli that is waited for, up to its ten seconds;
wifi_look (src/wifinow.h) has the same answer with nothing waited for. The
files below may still ask it: they wait for Wi-Fi anyhow, behind a panel or
with no screen at all. And src/hotspot.c hands its end to a program beside
the launcher (src/hotend.h), so it has no wait of its own left. The Link
Cable's scan asks whether a turn is at work before it brings Wi-Fi up, which
waits for one.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).parent.parent)
# file: how many calls, and why they wait
MAY = {
    "src/wifi.c": (None, "its own turns and joins"),
    "src/menu_runner.c": (4, "the Wi-Fi page's joins, behind their panel"),
    "src/main.c": (1, "--wifi, a diagnostic with no screen"),
    "src/ingame_screen.c": (1, "an app's Wi-Fi row, once, right after the join it opened"),
}
WAITS = r"\b(waitpid|wait_gone|nanosleep|usleep|spawn_capture|wifi_up|wifi_down)\s*\("


def code(path):
    """The file without its comments and strings, its lines kept."""
    text = path.read_text(encoding="utf-8")
    blank = lambda m: re.sub(r"[^\n]", " ", m.group(0))
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', blank, text, flags=re.S)


def main():
    bad = []
    for path in sorted((ROOT / "src").rglob("*.c")):
        name = path.relative_to(ROOT).as_posix()
        at = [n for n, line in enumerate(code(path).splitlines(), 1) if re.search(r"\bwifi_status\s*\(", line)]
        may = MAY.get(name, (0, ""))[0]
        if may is not None and len(at) > may:
            bad.append(f"{name}:{','.join(map(str, at))}: wifi_status is waited for ({may} may be here): wifi_look")
    lines = code(ROOT / "src/hotspot.c").splitlines()
    # alive() looks at a child without waiting
    for n, line in enumerate(lines, 1):
        if re.search(WAITS, line) and "WNOHANG" not in line:
            bad.append(f"src/hotspot.c:{n}: waits on the launcher's loop: src/hotend.c")
    if not any("hotend_start" in line for line in lines):
        bad.append("src/hotspot.c: its end is not handed over (hotend_start)")
    # The Link Cable's scan, and Send To's, starts after a turn that is at work, not behind it
    scan = code(ROOT / "src/ownnet.c")
    for name in ("ownnet_scan_start", "ownnet_scan_poll"):
        body = re.search(rf"\b{name}\(void\)\s*\{{(.*?)\n\}}", scan, re.S)
        turn, up = (body[1].find(w) for w in ("wifi_turn_pid(", "scan_begin(")) if body else (-1, -1)
        if not 0 <= turn < up:
            bad.append(f"src/ownnet.c: {name}: its scan begins before wifi_turn_pid is asked")
    for b in bad:
        print(f"check-wifi-waits: {b}")
    if not bad:
        print("check-wifi-waits: no page and no hotspot's end waits for Wi-Fi")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())

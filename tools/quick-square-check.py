#!/usr/bin/env python3
"""Corners: Square reaches the two levels of Quick Settings and the keys' bar
(DESIGN.md 3.5, 11.6, 11.99).

    python3 tools/quick-square-check.py       (make check-quick-square)

The host launcher draws the sheet's first page and the keys' bar on the
Pixel 2's canvas with Rounded and with Square corners, headless. With
Rounded the first pixel of a bar's box is what stands behind the bar; with
Square it is the bar's own. The cursor stands on the volume, so one of the
two levels is under the cursor and one is not.
"""
import importlib.util
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def module(name, file):
    spec = importlib.util.spec_from_file_location(name, ROOT / "tools" / file)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


R = module("rs", "readme-shots.py")
Z = module("zees", "charging-zees-check.py")


def shot(card, out, theme, corners, extra):
    cmd = [str(ROOT / "build-native/zyperos"), "--shot", str(out), "--lang", "en", "--screen", "systems",
           "--status", "10:08 24h wifi=off batt=82", "--device", "pixel2", "--theme", theme,
           "--look", "lime,warm,black,%s,on" % corners] + extra
    subprocess.run(cmd, cwd=ROOT, env=R.env_for(card), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   timeout=180, check=True)
    return Z.png_pixels(out)


def corner(got, mid):
    """Whether the first pixel of the box of the bar whose middle row is `mid` is the bar's, and not the ground's"""
    w, h, bpp, rows = got

    def at(x, y):
        return bytes(rows[y][x * bpp:x * bpp + 3])
    # from the left to the bar's end, then up to its top
    ground = at(8, mid)
    left = next(x for x in range(8, w) if at(x, mid) != ground)
    top = mid
    while top > 0 and at(left + 40, top - 1) != ground:
        top -= 1
    if not 20 <= mid - top <= 40:
        raise SystemExit("FAIL no bar at row %d: its top at %d" % (mid, top))
    return at(left, top) != ground


def main():
    if subprocess.call(["pkg-config", "--exists", "sdl2", "SDL2_image", "SDL2_ttf"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) != 0:
        print("skipped: no SDL2 here to build the launcher with")
        return 0
    fails = []
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        card = tmp / "card"
        R.demo_card(card, None, {"artwork": {}})
        (card / "ZyperOS/.last").write_text("PS1\n" + R.FOCUS + ".chd\n")
        for theme in ("light", "dark"):
            for name, extra, mid in (("Brightness", ["--quick", "0", "level=volume:4"], 340),
                                     ("Volume", ["--quick", "0", "level=volume:4"], 428),
                                     ("the keys' bar", ["--osd", "volume", "13"], 44)):
                got = {}
                for corners in ("rounded", "square"):
                    got[corners] = corner(shot(card, tmp / "s.png", theme, corners, extra), mid)
                if got["rounded"]:
                    fails.append("%s, %s: Rounded, the bar has a corner" % (theme, name))
                if not got["square"]:
                    fails.append("%s, %s: Square, the bar's end is round" % (theme, name))
    for f in fails:
        print("FAIL " + f)
    if not fails:
        print("check-quick-square: the two levels and the keys' bar have square ends with Square, stepped with Rounded")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""No image's FFmpeg has a part under the GPL, or one that nobody may hand on:

    make check-ffmpeg-license

ZyperOS's images carry FFmpeg under the LGPL. A port under another license
may load it from the image, and only the LGPL lets it; and FFmpeg built with
its "nonfree" parts may not be given to anybody at all. One option turns
either on, in any of the files an image is configured with, and nothing in a
build says so. So this holds:

  - nothing the images are configured with turns on FFmpeg's GPL or nonfree
    parts: every config and fragment, not the defconfigs alone (the Pixel
    2's FFmpeg is in board/zyperos/zyperos.config), what a package selects,
    and options given to its configure by hand;
  - FFmpeg is not told to use libx264 or libx265, which need them;
  - each released handheld's package list, made from its build's own
    manifest, says LGPL for each FFmpeg in it;
  - libzyvideo, through which an app uses the image's FFmpeg, links no x264
    or x265 of its own: an app keeps the license it has only so.

x264 as a package of its own is no fault: a program may link it for itself.

Then it puts each fault, and x264 as a program's own, into a copy and looks
that the first are found and the last is not."""
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(HERE, "tools"))
from plastron_flavors import released_boards  # noqa: E402

TURNED_ON = re.compile(r"BR2_PACKAGE_FFMPEG_(GPL|NONFREE)\s*=\s*\"?y|(select|imply)\s+BR2_PACKAGE_FFMPEG_(GPL|NONFREE)\b|"
                       r"--enable-(gpl|nonfree|libx26[45])\b")
ROW = re.compile(r"^\| (ffmpeg[^ |]*) \| [^|]* \| ([^|]*) \|", re.M)


def faults(root, boards):
    found, read = [], 0
    br = os.path.join(root, "plastron", "buildroot")
    for top in (br, os.path.join(root, "plastron", "scripts")):
        for folder, _, names in os.walk(top):
            for name in names:
                path = os.path.join(folder, name)
                if name.endswith((".md", ".patch")) or os.path.islink(path):
                    continue
                try:
                    with open(path, encoding="utf-8") as f:
                        lines = f.read().split("\n")
                except UnicodeDecodeError:
                    continue
                read += 1
                for n, line in enumerate(lines, 1):
                    if TURNED_ON.search(line.split("#", 1)[0]):
                        found.append("%s:%d: %s" % (os.path.relpath(path, root), n, line.strip()))
    for board in boards:
        with open(os.path.join(br, "board", board, "third-party-packages.md"), encoding="utf-8") as f:
            rows = ROW.findall(f.read())
        if "ffmpeg" not in [name for name, _ in rows]:
            found.append("board/%s/third-party-packages.md: no row for ffmpeg" % board)
        for name, license in rows:
            if not license.startswith("LGPL-") or re.search(r"(?<!L)GPL", license):
                found.append("board/%s/third-party-packages.md: the license of %s is %s" % (board, name, license))
    with open(os.path.join(root, "mk", "cross.mk"), encoding="utf-8") as f:
        rule = re.search(r"^\$\(BUILD\)/libzyvideo\.so\.1:.*?(?=^$)", f.read(), re.M | re.S)
    if not rule or re.search(r"x26[45]", rule.group(0), re.I):
        found.append("mk/cross.mk: libzyvideo.so.1 has no rule, or links x264 or x265")
    return found, read


def add(path, text):
    with open(path, "a", encoding="utf-8") as f:
        f.write(text)


def swap(path, a, b):
    with open(path, encoding="utf-8") as f:
        s = f.read()
    assert a in s, (path, a)
    with open(path, "w", encoding="utf-8") as f:
        f.write(s.replace(a, b))


def relicense(path, name, more):
    """One more license in the row of `name` alone: another FFmpeg's row may
    have the same words"""
    with open(path, encoding="utf-8") as f:
        s = f.read()
    s, n = re.subn(r"^(\| %s \| [^|]* \| [^|]*?) \|" % re.escape(name), lambda m: "%s, %s |" % (m[1], more), s, flags=re.M)
    assert n == 1, (path, name, n)
    with open(path, "w", encoding="utf-8") as f:
        f.write(s)


def proof(boards):
    """What this says of a copy with one thing changed"""
    br = os.path.join("plastron", "buildroot")
    bad = {
        "the option in a fragment": lambda r: add(os.path.join(r, br, "board/zyperos/zyperos.config"), "\nBR2_PACKAGE_FFMPEG_GPL=y\n"),
        "the option in a defconfig": lambda r: add(os.path.join(r, br, "configs/brick_defconfig"), "\nBR2_PACKAGE_FFMPEG_NONFREE=y\n"),
        "a package that selects it": lambda r: add(os.path.join(r, br, "package/zyperos/Config.in"), "\tselect BR2_PACKAGE_FFMPEG_GPL\n"),
        "configure's own word": lambda r: add(os.path.join(r, br, "external.mk"), "\nFFMPEG_CONF_OPTS += --enable-gpl --enable-libx264\n"),
        "a list that says GPL": lambda r: relicense(os.path.join(r, br, "board/px2/third-party-packages.md"), "ffmpeg", "GPL-2.0+"),
        "a list with a second FFmpeg under the GPL": lambda r: add(os.path.join(r, br, "board/px2/third-party-packages.md"),
                                                                   "| ffmpeg-more | 1 | GPL-2.0+ | https://example.com |\n"),
        "x264 in libzyvideo": lambda r: swap(os.path.join(r, "mk/cross.mk"), "$(SDK_VIDEO_SRC) $(BUILD)/libzyper.so.1 -lavcodec",
                                             "$(SDK_VIDEO_SRC) $(BUILD)/libzyper.so.1 -lx264 -lavcodec"),
        "a list with no FFmpeg": lambda r: swap(os.path.join(r, br, "board/px2/third-party-packages.md"), "| ffmpeg | ", "| other | "),
    }

    def own(r):
        add(os.path.join(r, br, "package/zyperos/Config.in"), "\tselect BR2_PACKAGE_X264 # one program's\n")
        add(os.path.join(r, br, "external.mk"), "\nX264_CONF_OPTS += --bit-depth=8\n# FFmpeg without --enable-gpl\n")
        for b in boards:
            add(os.path.join(r, br, "board", b, "third-party-packages.md"), "| x264 | 1 | GPL-2.0+ | https://example.com |\n")

    wrong = []
    with tempfile.TemporaryDirectory() as tmp:
        base = os.path.join(tmp, "base")
        os.makedirs(os.path.join(base, "mk"))
        shutil.copy(os.path.join(HERE, "mk", "cross.mk"), os.path.join(base, "mk"))
        for part in (br, "plastron/scripts"):
            shutil.copytree(os.path.join(HERE, part), os.path.join(base, part), symlinks=True,
                            ignore=lambda d, names: [n for n in names if os.path.isfile(os.path.join(d, n)) and
                                                     os.path.getsize(os.path.join(d, n)) > 1 << 20])
        for i, (what, change) in enumerate([*bad.items(), ("", own)]):
            root = os.path.join(tmp, str(i))
            shutil.copytree(base, root, symlinks=True)
            change(root)
            n = len(faults(root, boards)[0])
            if what and n != 1:
                wrong.append("%s: %d faults found, not 1" % (what, n))
            if not what and n:
                wrong.append("x264 linked by a program of the system's own is called a fault: %s" % faults(root, boards)[0])
            shutil.rmtree(root)
    return wrong


def main():
    boards = sorted(released_boards())
    found, read = faults(sys.argv[1] if len(sys.argv) > 1 else HERE, boards)
    for line in found:
        print("  FAIL: FFmpeg's license: " + line)
    wrong = [] if found else proof(boards)
    for line in wrong:
        print("  FAIL: this check itself: " + line)
    if found or wrong:
        return 1
    print("ok: no image's FFmpeg has a part under the GPL or a nonfree one (%d files of plastron, %d handhelds' lists)" % (read, len(boards)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""exfat-end-check.py: fsck.exfat finds an entry behind a folder's end mark.

    exfat-end-check.py --target DIR     the mkfs.exfat and fsck.exfat of a built system
    exfat-end-check.py MKFS FSCK        two programs that run here
    exfat-end-check.py --tree           every image has the patches, and its build runs this

A folder ends at its first unused entry, and the card's check looks behind it
too: exfatprogs does from 1.3.0 on, and ours is 1.2.9 with the same change
(board/zyperos/patches/exfatprogs).
Each image's build runs the cases on the programs it made
(board/zyperos/ports-post-build.sh).

The cases are exFAT card files made here: a new file's entries with the first of
them missing, in the same 4 KB, over its end, and in the folder's next cluster;
and a whole file behind the mark, which stays. `fsck.exfat -p` repairs each, its
second run finds nothing, and a sound card is not written at all. Two names on one
place, the second of them behind the mark: the name the check reads first keeps the
bytes and the other is empty, and folders are read from the top down (the makers'
own rule, in 1.3.0 and later too)."""
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MKFS = FSCK = None
fails = 0


def ck(ok, what):
    global fails
    if not ok:
        print("FAIL " + what)
        fails += 1


def run(prog, *args):
    return subprocess.run([*prog, *args], capture_output=True, text=True, timeout=60,
                          env={**os.environ, "LC_ALL": "C.UTF-8"})


class Card:
    """An exFAT card file, its folder Saves on the clusters `at` and one file in it."""

    def __init__(self, path, size, clusters=1, gap=0):
        self.path = path
        with open(path, "wb") as f:
            f.truncate(48 << 20)
        r = run(MKFS, "-c", str(size), path)
        if r.returncode:
            sys.exit("exfat-end-check: no card made: " + r.stdout + r.stderr)
        self.b = bytearray(Path(path).read_bytes())
        sector = 1 << self.b[108]
        self.size = sector << self.b[109]
        fat, heap, root = (self.u32(o) for o in (80, 88, 96))
        self.fat, self.heap = fat * sector, heap * sector
        o = self.offset(root)
        first = [self.b[o + 32 * i:o + 32 * i + 32] for i in range(8)]
        self.bitmap = struct.unpack_from("<I", next(e for e in first if e[0] == 0x81), 20)[0]
        self.free = 1 + max(c for c in range(2, 4000) if self.b[self.bit(c)[0]] & self.bit(c)[1])
        self.at = [self.take(gap if i else 0) for i in range(clusters)]
        for a, z in zip(self.at, self.at[1:] + [0xffffffff]):
            struct.pack_into("<I", self.b, self.fat + 4 * a, z)
        self.put([root], next(i for i in range(8) if not first[i][0]),
                 self.entries("Saves", self.at[0], clusters * self.size, folder=True))
        self.put(self.at, 0, self.file("Moss Knight.srm", SAVE))

    def u32(self, o):
        return struct.unpack_from("<I", self.b, o)[0]

    def offset(self, cluster):
        return self.heap + (cluster - 2) * self.size

    def bit(self, cluster):
        return self.offset(self.bitmap) + (cluster - 2) // 8, 1 << ((cluster - 2) % 8)

    def take(self, gap=0):
        c = self.free + gap
        self.free = c + 1
        o, bit = self.bit(c)
        self.b[o] |= bit
        self.b[self.offset(c):self.offset(c) + self.size] = bytes(self.size)
        return c

    def file(self, name, data):
        first = [self.take() for _ in range(-(-len(data) // self.size))][0]
        self.b[self.offset(first):self.offset(first) + len(data)] = data
        return self.entries(name, first, len(data))

    @staticmethod
    def entries(name, cluster, size, folder=False):
        """The entries of a name: 0x85 the file, 0xc0 its place, 0xc1 its name"""
        names = -(-len(name) // 15)
        sum_name = 0
        for x in name.upper().encode("utf-16le"):
            sum_name = ((sum_name << 15 | sum_name >> 1) + x) & 0xffff
        day = (46 << 25) | (12 << 21) | (27 << 16)
        e = bytearray(struct.pack("<BBHHHIII12x", 0x85, names + 1, 0, 0x10 if folder else 0x20, 0, day, day, day))
        e += struct.pack("<BBBBHHQII", 0xc0, 1 if folder else 3, 0, len(name), sum_name, 0, size, 0, cluster)
        e += struct.pack("<Q", size)
        for i in range(names):
            e += b"\xc1\0" + name.encode("utf-16le")[30 * i:30 * i + 30].ljust(30, b"\0")
        total = 0
        for i, x in enumerate(e):
            if i not in (2, 3):
                total = ((total << 15 | total >> 1) + x) & 0xffff
        struct.pack_into("<H", e, 2, total)
        return bytes(e)

    def entry(self, chain, i):
        return self.offset(chain[i * 32 // self.size]) + i * 32 % self.size

    def put(self, chain, i, entries):
        for k in range(0, len(entries), 32):
            o = self.entry(chain, i + k // 32)
            self.b[o:o + 32] = entries[k:k + 32]

    def look(self):
        """The used entry behind an unused one, if any, and the whole files before it"""
        self.b = bytearray(Path(self.path).read_bytes())
        count = len(self.at) * self.size // 32
        e = [self.b[o:o + 32] for o in (self.entry(self.at, i) for i in range(count))]
        end = next((i for i in range(count) if not e[i][0]), count)
        files, i = {}, 0
        while i < end:
            if e[i][0] == 0x85:
                name = b"".join(bytes(x[2:]) for x in e[i + 2:i + 1 + e[i][1]])[:2 * e[i + 1][3]]
                cluster, size = struct.unpack_from("<IQ", e[i + 1], 20)
                o = self.offset(cluster)
                files[name.decode("utf-16le")] = bytes(self.b[o:o + size])
                i += e[i][1]
            i += 1
        return next((i for i in range(end, count) if e[i][0]), None), files


SAVE, NEWER = b"a save" * 900, b"the newer" * 700


def case(what, size, first=None, missing=1, whole=False, **folder):
    """A second file's entries from `first` on, `missing` of them not on the card"""
    with tempfile.TemporaryDirectory() as tmp:
        card = Card(os.path.join(tmp, "card.img"), size, **folder)
        want = {"Moss Knight.srm": SAVE}
        if first is not None:
            new = card.file("Moss Knight.srm.tmp", NEWER)
            if not whole:               # names deleted before, up to the new one's place
                for i in range(3, first):
                    card.put(card.at, i, b"\x05" + bytes(31))
            card.put(card.at, first + missing, new[32 * missing:])
            if whole:
                want["Moss Knight.srm.tmp"] = NEWER
        Path(card.path).write_bytes(card.b)
        behind, _ = card.look()
        if (behind is None) != (first is None):
            sys.exit("exfat-end-check: the case itself is wrong: " + what)
        r = run(FSCK, "-p", card.path)
        if first is None:
            before = bytes(card.b)
            ck(r.returncode == 0 and Path(card.path).read_bytes() == before, what + ": a sound card was written, or not called clean")
            return
        left, files = card.look()
        ck(r.returncode == 1 and left is None, "%s: status %d, used behind the end mark: %s\n%s" % (what, r.returncode, left, r.stdout + r.stderr))
        ck(files == want, "%s: the files are %s" % (what, sorted(files)))
        r = run(FSCK, "-p", card.path)
        ck(r.returncode == 0 and "clean" in r.stdout, "%s: its second run ended with %d" % (what, r.returncode))


def two_names(what, below):
    """A name behind the mark on the place of a file that has one: in the same folder, or (below) the file's own is in a folder under it"""
    with tempfile.TemporaryDirectory() as tmp:
        card = Card(os.path.join(tmp, "card.img"), 4096)
        real = card.file("Real.srm", NEWER)
        place = struct.unpack_from("<I", real, 32 + 20)[0]
        under = [card.take()]
        if below:
            struct.pack_into("<I", card.b, card.fat + 4 * under[0], 0xffffffff)
            card.put(card.at, 3, card.entries("Under", under[0], card.size, folder=True))
            card.put(under, 0, real)
        else:
            card.put(card.at, 3, real)
        card.put(card.at, 8, card.entries("Second.srm", place, len(NEWER)))
        if not below:                   # a place nothing names is a fault of its own
            o, bit = card.bit(under[0])
            card.b[o] &= ~bit & 0xff
        Path(card.path).write_bytes(card.b)
        r = run(FSCK, "-p", card.path)
        left, files = card.look()
        files.pop("Under", None)
        if below:
            card.at = under
            files.update(card.look()[1])
        first, other = ("Second.srm", "Real.srm") if below else ("Real.srm", "Second.srm")
        ck(r.returncode == 1 and left is None, "%s: status %d, used behind the end mark: %s" % (what, r.returncode, left))
        ck(files == {"Moss Knight.srm": SAVE, first: NEWER, other: b""},
           "%s: the files are %s" % (what, {n: len(d) for n, d in files.items()}))
        r = run(FSCK, "-p", card.path)
        ck(r.returncode == 0 and "clean" in r.stdout, "%s: its second run ended with %d" % (what, r.returncode))


def tree():
    """Every image that has fsck.exfat takes the patches, and its build runs this"""
    base = ROOT / "plastron/buildroot"
    patches = "".join(p.read_text() for p in sorted((base / "board/zyperos/patches/exfatprogs").glob("*.patch")))
    for commit in ("8dc4bafc757f", "9d67b8551766", "dc4e13c212"):
        ck("exfatprogs/commit/" + commit in patches, "exfatprogs' patch %s is gone" % commit)
    ck("exfat-end-check.py" in (base / "board/zyperos/ports-post-build.sh").read_text(), "the images' build does not run this")
    shared = (base / "board/zyperos/zyperos.config").read_text()
    n = 0
    for f in sorted((base / "configs").glob("*_defconfig")):
        text = f.read_text()
        if "BR2_PACKAGE_EXFATPROGS=y" not in text:
            continue
        n += 1
        if "BR2_GLOBAL_PATCH_DIR=" not in text:
            ck("zyperos.config" in text, f.name + ": no patches, and nothing says that zyperos.config goes on top")
            text += shared
        ck("board/zyperos/patches" in text, f.name + ": it does not take board/zyperos/patches")
        post = [w for w in ("board/px2/post-build.sh", "board/brick/post-build.sh", "board/qemu/post-build.sh") if w in text]
        ck(any("ports-post-build.sh" in (base / w).read_text() or "px2/post-build.sh" in (base / w).read_text() for w in post),
           f.name + ": its build does not run ports-post-build.sh")
    ck(n >= 7, "only %d images have exfatprogs" % n)
    return "%d images" % n


def main():
    global MKFS, FSCK
    a = sys.argv[1:]
    if a == ["--tree"]:
        said = tree() + " take the patches, and their build runs the cases"
    else:
        if len(a) == 2 and a[0] == "--target":
            load = [a[1] + "/lib/ld-linux-aarch64.so.1", "--library-path", a[1] + "/lib:" + a[1] + "/usr/lib"]
            MKFS, FSCK = (load + [a[1] + "/usr/sbin/" + p] for p in ("mkfs.exfat", "fsck.exfat"))
        elif len(a) == 2:
            MKFS, FSCK = [a[0]], [a[1]]
        else:
            sys.exit(__doc__)
        case("a sound card", 4096)
        case("a sound card, 128 KB clusters", 131072)
        case("the name alone, in the next sector", 4096, 14, 2)
        case("all but the first, in the next sector", 4096, 15)
        case("in the next 4 KB", 32768, 127)
        case("in the next cluster, apart", 4096, 127, clusters=2, gap=3)
        case("a whole file", 4096, 6, 0, whole=True)
        case("a whole file, 128 KB clusters", 131072, 6, 0, whole=True)
        two_names("two names on one place, one folder", False)
        two_names("two names on one place, one in a folder below", True)
        said = "fsck.exfat finds what lies behind a folder's end mark, and keeps the whole files"
    if fails:
        sys.exit("exfat-end-check: %d failed" % fails)
    print("exfat-end-check: " + said)


if __name__ == "__main__":
    main()

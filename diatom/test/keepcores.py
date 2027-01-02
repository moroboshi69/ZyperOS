#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""`diatom --keep-cores` (src/keepcores.h) on a card of its own: the emulator of
the version before is kept while a clip needs it, and goes when none does.

Two builds of the stub core, that say different versions of themselves, stand
in for an emulator before and after an update.

    python3 test/keepcores.py DIATOM OLD.so NEW.so
"""
import hashlib, os, shutil, struct, subprocess, sys, zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import scratch  # noqa: E402

BIN, OLD, NEW = (str(Path(p).resolve()) for p in sys.argv[1:4])
TMP = Path(scratch.folder("diatom-keep-"))
fails = 0


def check(what, ok, got=None):
    global fails
    print(("  ok   " if ok else "  FAIL ") + what + ("" if ok else f": {got}"))
    fails += not ok


def version(root, core):
    """A ZyperOS folder, whose index names its one core"""
    (root / "cores").mkdir(parents=True)
    so = root / "cores/stub_libretro.so"
    shutil.copy(core, so)
    b = so.read_bytes()
    sum_ = hashlib.sha256(b).hexdigest()
    (root / ".files").write_text(f"{'0' * 64} 5 VERSION\n{sum_} {len(b)} cores/stub_libretro.so\n")
    return sum_[:16]


def clip(path, ver, file="stub", core="diatom-stub"):
    meta = f"v=1\nfile={file}\ncore={core}\nversion={ver}\n".encode()
    path.parent.mkdir(parents=True, exist_ok=True)
    chunk = lambda k, b: struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0)) + chunk(b"zyMt", meta) +
                     chunk(b"IDAT", zlib.compress(b"\0\0\0\0")) + chunk(b"zyRw", b"x") + chunk(b"IEND", b""))


def run(card, root=None):
    p = subprocess.run([BIN, "--keep-cores", str(card), str(root or card / "ZyperOS")], capture_output=True, text=True, timeout=30)
    return p.returncode, p.stdout + p.stderr


def tree(top): return sorted(str(p.relative_to(top)) for p in top.rglob("*")) if top.exists() else []


card = TMP / "card"
new, old = version(card / "ZyperOS", NEW), version(card / "ZyperOS.prev", OLD)
kept, index = card / "userdata/clipcores", card / "userdata/clipcores/index"
shots = card / "Screenshots/NES"
mine = lambda: [t for t in tree(card) if not t.startswith("userdata")]

code, said = run(card)
check("a card with no clips has nothing kept", code == 0 and not kept.exists(), (code, said))
clip(shots / "Now.clip", "new")
code, said = run(card)
check("nor one whose clips the emulator here plays", code == 0 and not kept.exists(), (code, said))

clip(shots / "Before 1.clip", "old")
clip(shots / "Before 2.clip", "old")
was = mine()
code, said = run(card)
check("a clip of the version before keeps its emulator", code == 0 and
      tree(kept) == sorted([old, f"{old}/.files", f"{old}/cores", f"{old}/cores/stub_libretro.so", "index"]), (code, said, tree(kept)))
check("byte for byte", (kept / old / "cores/stub_libretro.so").read_bytes() == Path(OLD).read_bytes())
check("with its line of that version's index", (kept / old / ".files").read_text() in (card / "ZyperOS.prev/.files").read_text())
check("and the index says what it is for", index.read_text() == f"{old}\tstub\tdiatom-stub\told\t2\n", index.read_text())
check("nothing else on the card is changed", mine() == was)

inode = (kept / old / "cores/stub_libretro.so").stat().st_ino
shutil.rmtree(card / "ZyperOS.prev")
code, said = run(card)
check("it stays after the next update", code == 0 and (kept / old / "cores/stub_libretro.so").stat().st_ino == inode and index.exists(), (code, said))

(shots / "Before 1.clip").unlink()
clip(card / ".album/deleted/Screenshots/NES/Before 2.clip", "old")
(shots / "Before 2.clip").unlink()
run(card)
check("and for one in Recently Deleted", index.read_text().endswith("\t1\n") and (kept / old).exists(), tree(kept))

# A start that was cut short, and what is not this program's
(kept / "part/cores").mkdir(parents=True)
(kept / "part/cores/stub_libretro.so").write_bytes(b"half")
(kept / "Notes").mkdir()
(kept / "Notes/mine.txt").write_text("mine")
shutil.rmtree(card / ".album")
code, said = run(card)
check("with no clip left that needs it, it goes", code == 0 and tree(kept) == ["Notes", "Notes/mine.txt"], (code, said, tree(kept)))

clip(shots / "Before 3.clip", "old")
code, said = run(card)
check("one that is on the card nowhere is said, and is no error", code == 0 and "is not on the card" in said and not index.exists(), (code, said))

# A file under a shipped core's name that is not the shipped one
version(card / "ZyperOS.prev", OLD)
with open(card / "ZyperOS.prev/cores/stub_libretro.so", "ab") as f: f.write(b"x")
code, said = run(card)
check("a file that version did not ship is not kept", code == 0 and not (kept / old).exists(), (code, said, tree(kept)))
shutil.rmtree(card / "ZyperOS.prev")
version(card / "ZyperOS.prev", OLD)
clip(shots / "Bad.clip", "old", file="../../ZyperOS.prev/cores/stub")
clip(shots / "Bad 2.clip", "ol\td")
code, said = run(card)
check("a clip that names a path or a tab is passed over", code == 0 and index.read_text() == f"{old}\tstub\tdiatom-stub\told\t1\n", (code, said))

if os.geteuid() != 0:
    os.chmod(shots, 0)
    code, said = run(card)
    os.chmod(shots, 0o755)
    check("with a folder it cannot read, nothing is taken away", code == 1 and (kept / old).exists() and index.exists(), (code, said))
    os.chmod(shots / "Before 3.clip", 0)
    code, said = run(card)
    os.chmod(shots / "Before 3.clip", 0o644)
    check("nor with a clip it cannot read", code == 1 and (kept / old).exists() and index.exists(), (code, said))

for i in range(90): clip(shots / f"Other {i}.clip", f"v{i}")
code, said = run(card)
check("however many versions the clips are of", code == 0 and index.read_text() == f"{old}\tstub\tdiatom-stub\told\t1\n", (code, said[-300:]))

# The kept one does not open, as with no memory for it, and the version before is another by now
shutil.rmtree(card / "ZyperOS.prev")
so = kept / old / "cores/stub_libretro.so"
good = so.read_bytes()
so.write_bytes(bytes(len(good)))
code, said = run(card)
check("one that does not open this time stays", code == 0 and so.exists() and index.read_text() == f"{old}\tstub\tdiatom-stub\told\t1\n", (code, said[-300:]))
so.write_bytes(good)

print(f"keepcores: {'ok' if not fails else f'{fails} failed'}")
sys.exit(1 if fails else 0)

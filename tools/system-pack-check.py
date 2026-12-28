#!/usr/bin/env python3
"""make check-system-pack: a release whose system pack is not its card image's
own system stops (tools/system-pack.py, tools/release.sh).

Small card images and packs made here, one for each handheld in
config/devices, with the partition table and the boot files its board's
genimage.cfg names, packed by tools/update-pack.py as plastron's release.sh
packs them. For each: the right pack passes, one with another kernel does not,
and one whose root is bigger than a slot does not. Then, on one handheld of
each table, the ways a pack can be wrong one by one. Last tools/release.sh
itself, --publish-built in a repository of its own with a gh that only writes
down what it is asked: a right release gets to its draft, and one with another
kernel, or a root too big, never asks for one; a release candidate for one of
two handhelds gets to its draft with that one's files alone. Python's standard library, xz,
and OpenSSL 3 for release.sh's rows (left out where there is none).
"""
import hashlib
import importlib.util
import lzma
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("system_pack", ROOT / "tools/system-pack.py")
sp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sp)
MB = 1 << 20
VERSION = "9.9.9"
fails = 0


def row(ok, what, said=""):
    global fails
    print(("  ok   " if ok else "  FAIL ") + what)
    if not ok:
        print("         " + said.strip().replace("\n", "\n         "))
        fails += 1


def kernel(word):
    """A made-up kernel: words that LZ4 takes as one long match, and an end"""
    head = b"MZ" + b"Linux version %s (check) #1\n" % word.encode()
    return head + (b"%-16s" % word.encode()) * 4096 + b"the end of " + word.encode()


def lz4(data):
    """data as an LZ4 frame, its repeated part as one match (so the reader's
    long runs and overlapping copies are used), the rest as literals"""
    at = max(data.find(data[i:i + 16] * 8) for i in range(0, 64))
    at = at if at > 0 else 0
    end = at + 16
    while end < len(data) - 16 and data[end] == data[end - 16]:
        end += 1

    def run(n):
        return b"" if n < 15 else b"\xff" * ((n - 15) // 255) + bytes([(n - 15) % 255])
    first, match, last = data[:at + 16], end - at - 16, data[end:]
    block = bytes([min(len(first), 15) << 4 | min(match - 4, 15)]) + run(len(first)) + first
    block += struct.pack("<H", 16) + run(match - 4)
    block += bytes([min(len(last), 15) << 4]) + run(len(last)) + last
    # Version 1, blocks on their own, no sums; blocks of up to 4 MiB; the end
    return b"\x04\x22\x4d\x18\x60\x70\x73" + struct.pack("<I", len(block)) + block + struct.pack("<I", 0)


def fat16(folders, size=3 * MB):
    """A FAT16 partition with long names: {folder: {name: bytes}}"""
    sectors, per = size // 512, 1
    fat_len = 48
    boot = bytearray(512)
    struct.pack_into("<3s8sHBHBHHBH", boot, 0, b"\xeb\x3c\x90", b"check   ", 512, per, 1, 2, 512, sectors, 0xF8, fat_len)
    boot[510:512] = b"\x55\xaa"
    fat, data = [0xFFF8, 0xFFFF], bytearray()

    def put(b):
        if not b:
            return 0
        n = (len(b) + 511) // 512
        first = len(fat)
        fat.extend(list(range(first + 1, first + n)) + [0xFFFF])
        data.extend(b.ljust(n * 512, b"\0"))
        return first

    def entry(name, attr, first, n, i):
        short = b"F%07dDTB" % i
        total = 0
        for c in short:
            total = ((total & 1) << 7 | total >> 1) + c & 0xFF
        u = name.encode("utf-16-le")
        u += (b"\0\0" + b"\xff\xff" * 13)[:-len(u) % 26 if len(u) % 26 else 0]
        parts = [u[k:k + 26] for k in range(0, len(u), 26)]
        out = b""
        for k in range(len(parts), 0, -1):
            p = parts[k - 1]
            out += struct.pack("<B10sBBB12sH4s", k | (0x40 if k == len(parts) else 0), p[:10], 15, 0, total, p[10:22], 0, p[22:])
        return out + struct.pack("<11sB8xHHHHI", short, attr, 0, 0, 0, first, n)
    root = b"CHECK      \x08".ljust(32, b"\0")
    # A deleted file's entry, which is no file
    root += b"\xe5LDFILE TXT\x20".ljust(32, b"\0")
    i = 0
    for folder, files in folders.items():
        inside = b""
        for name, b in files.items():
            i += 1
            inside += entry(name, 0x20, put(b), len(b), i)
        i += 1
        root += entry(folder, 0x10, put(inside.ljust(512, b"\0")), 0, i)
    table = struct.pack("<%dH" % len(fat), *fat).ljust(fat_len * 512, b"\0")
    out = bytes(boot) + table * 2 + root.ljust(512 * 32, b"\0") + bytes(data)
    assert len(out) <= size
    return out.ljust(size, b"\0")


def card(gpt, boot, root, slot):
    """A card image: the boot partition at 4 MiB, root A, root B"""
    b_at, a_at = 4 * MB, 4 * MB + len(boot)
    b2_at = a_at + slot + (MB if gpt else 0)
    img = bytearray(b2_at)
    parts = {1: (b_at, len(boot)), 2: (a_at, slot), 4: (b2_at, slot)}
    if gpt:
        parts[3] = (a_at + slot, MB)
        struct.pack_into("<QII", img, 512 + 72, 2, 128, 128)
        img[512:520] = b"EFI PART"
        img[446 + 4] = 0xEE
        struct.pack_into("<II", img, 446 + 8, 1, 0xFFFFFFFF)
        for n, (at, size) in parts.items():
            struct.pack_into("<16s16sQQ", img, 1024 + 128 * (n - 1), b"t" * 16, b"u" * 16, at // 512, (at + size) // 512 - 1)
    else:
        for n, (at, size) in parts.items():
            img[446 + 16 * (n - 1) + 4] = 0x0C if n == 1 else 0x83
            struct.pack_into("<II", img, 446 + 16 * (n - 1) + 8, at // 512, size // 512)
    img[510:512] = b"\x55\xaa"
    img[b_at:b_at + len(boot)] = boot
    img[a_at:a_at + min(len(root), slot)] = root[:slot]
    return bytes(img)


class Board:
    """A handheld's own table and slot files, from its board's genimage.cfg"""

    def __init__(self, device):
        flavors = [f for f in (ROOT / "plastron/buildroot/board").glob("*/*.flavor")
                   if re.search(r"^DEVICE=%s$" % device, f.read_text(encoding="utf-8"), re.M)]
        self.device = device
        self.cfg = (flavors[0].parent / "genimage.cfg").read_text(encoding="utf-8")
        self.gpt = bool(re.search(r'partition-table-type\s*=\s*"gpt"', self.cfg))
        # name in the slot: the file it is made from
        self.slot = dict(re.findall(r'^\s*file a/(\S+) \{ image = "([^"]+)" \}', self.cfg, re.M))
        lz4_words = [re.search(r"^SYSTEM_BOOT_LZ4=(.*)$", f.read_text(encoding="utf-8"), re.M) for f in flavors]
        self.lz4 = any(m and "Image" in m.group(1) for m in lz4_words)

    def built(self, word):
        """The build's images/ files"""
        k = kernel(word)
        out = {"Image": k, "Image.lz4": lz4(k)}
        for n in self.slot.values():
            out.setdefault(n, ("%s of the build" % n).encode() * 50)
        return out

    def pack_files(self, built):
        """What plastron's release.sh puts in the pack from them"""
        out = {"boot/Image": built["Image"]}
        for name, src in self.slot.items():
            if name != "Image":
                out["boot/" + name] = built[src]
        if self.lz4 or self.slot["Image"] == "Image.lz4":
            out["boot/lz4/Image"] = built["Image.lz4"]
        return out


ROOT_A = b"hsqs" + b"the root " * 60000


def make(top, board, built, pack, root_image=ROOT_A, root_pack=None, slot=MB, version=VERSION):
    """A release's image and pack in top; the names release.sh gives them"""
    d = board.device
    img = top / ("ZyperOS-v%s-%s.img.xz" % (version, d))
    boot = fat16({"overlays": {"panel-0.dtbo": b"x" * 700}, "a": {n: built[s] for n, s in board.slot.items()}})
    with open(img, "wb") as f:
        subprocess.run(["xz", "-0", "-c"], input=card(board.gpt, boot, root_image, slot), stdout=f, check=True)
    folder = top / ("payload-" + d)
    shutil.rmtree(folder, ignore_errors=True)
    for name, b in list(pack.items()) + [("root.squashfs", root_image if root_pack is None else root_pack)]:
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_bytes(b)
    subprocess.run([sys.executable, str(ROOT / "tools/update-pack.py"), "--kind", "system", "--payload", str(folder),
                    "--version", version, "--device", d, "--min-system", "1.0.0", "--out", str(top)],
                   check=True, stdout=subprocess.DEVNULL)
    shutil.rmtree(folder)
    return img, top / ("ZyperOS-v%s-%s-system.zpk" % (version, d)), top / ("ZyperOS-%s-system.txt.unsigned" % d)


def ask(device, files, version=VERSION):
    r = subprocess.run([sys.executable, str(ROOT / "tools/system-pack.py"), device, version] + [str(f) for f in files],
                       capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def good(what, device, files):
    rc, said = ask(device, files)
    row(rc == 0 and "the image's own system" in said, what, said)


def bad(what, want, device, files, version=VERSION):
    rc, said = ask(device, files, version)
    row(rc == 1 and want in said and "Traceback" not in said, what, "rc %d, wanted \"%s\":\n%s" % (rc, want, said))


def each_handheld(top, devices):
    for d in devices:
        b = Board(d)
        new, old = b.built("7.1.2-new"), b.built("7.1.2-old")
        table = "GPT" if b.gpt else "MBR"
        good("%s (%s, %s): its image's own system passes" % (d, table, " ".join(sorted(b.slot))), d,
             make(top, b, new, b.pack_files(new)))
        bad("%s: another kernel in the pack stops" % d, "is not the image's", d, make(top, b, new, b.pack_files(old)))
        bad("%s: a root bigger than its slot stops" % d, "more than a system slot holds", d,
            make(top, b, new, b.pack_files(new), root_image=b"r" * (MB + 1)))


def one_by_one(top, b):
    d = b.device
    new, old = b.built("7.1.2-new"), b.built("7.1.2-old")
    right = b.pack_files(new)
    say = lambda what: "%s: %s" % (d, what)
    for n in [n for n in right if "Image" in n]:
        bad(say("only %s is an old kernel" % n), "are not one kernel", d,
            make(top, b, new, dict(right, **{n: old["Image" if n == "boot/Image" else "Image.lz4"]})))
    dtb = next(n for n in right if n.endswith(".dtb"))
    bad(say("another device tree"), "%s is not the image's" % dtb, d, make(top, b, new, dict(right, **{dtb: b"another"})))
    bad(say("a device tree missing"), "it has no %s" % dtb, d,
        make(top, b, new, {n: v for n, v in right.items() if n != dtb}))
    bad(say("no plain kernel"), "it has no boot/Image", d,
        make(top, b, new, {n: v for n, v in right.items() if n != "boot/Image"}))
    bad(say("another root"), "its root is not the image's root A", d, make(top, b, new, right, root_pack=ROOT_A[:-1] + b"!"))
    good(say("a root that fills its slot to the last byte"), d, make(top, b, new, right, root_image=b"r" * MB))
    files = make(top, b, new, right)
    bad(say("another handheld's list"), "not \"device other\"", "other", files)
    bad(say("another version's list"), "not \"version 9.9.8\"", d, files, "9.9.8")
    pack = files[1].read_bytes()
    files[1].write_bytes(pack[:-9] + bytes([pack[-9] ^ 1]) + pack[-8:])
    bad(say("a damaged pack"), "root.squashfs", d, files)
    files[1].write_bytes(pack[:len(pack) // 2])
    bad(say("half a pack"), "ends inside", d, files)
    files[1].write_bytes(pack)
    img = files[0].read_bytes()
    files[0].write_bytes(img[:len(img) // 3])
    bad(say("half an image"), "ends early", d, files)
    # A new layout with bigger slots does not make the cards in use bigger
    files = make(top, b, new, right, root_image=b"r" * (MB + 1), slot=2 * MB)
    keep, sp.SLOT = sp.SLOT, MB
    said = sp.look(d, VERSION, *map(str, files))[0]
    sp.SLOT = keep
    row(keep == 512 * MB and len(said) == 1 and "1 more than a system slot holds" in said[0],
        say("a root that fits only a new layout's bigger slots, not the 512 MiB of the cards in use"), "%s %s" % (keep, said))


GH = """#!/bin/sh
echo "$*" >> "$GH_LOG"
case "$1 $2" in
"release view") exit 1 ;;
"release create") echo "the check's gh makes no release" >&2; exit 9 ;;
esac
"""


def release_sh(top, device, other):
    """tools/release.sh --publish-built on files built here, up to its draft"""
    # macOS's own is LibreSSL, and Homebrew puts its 3 in no PATH
    for openssl in os.environ.get("OPENSSL", "openssl"), "/opt/homebrew/opt/openssl@3/bin/openssl", "/usr/local/opt/openssl@3/bin/openssl":
        try:
            v = subprocess.run([openssl, "version"], capture_output=True, text=True).stdout
        except OSError:
            continue
        if re.match(r"OpenSSL ([3-9]|[1-9]\d)", v):
            break
    else:
        print("  --   release.sh's rows left out: they need OpenSSL 3 (OPENSSL=)")
        return
    repo, bin_, key = top / "repo", top / "bin", top / "key.pem"
    env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
    env.update(PATH="%s:%s" % (bin_, env["PATH"]), GH_LOG=str(top / "gh.log"), ZYPEROS_UPDATE_KEY=str(key),
               ZYPEROS_VENDOR=str(top / "vendor"), HOME=str(top / "home"), GIT_CONFIG_GLOBAL="/dev/null", OPENSSL=openssl)

    def run(*a, **k):
        return subprocess.run(a, cwd=repo, env=env, capture_output=True, text=True, **k)
    for f in ("Makefile", "installer/src-tauri/Cargo.toml", "installer/src-tauri/Cargo.lock",
              "android/app/build.gradle.kts", "tools/release.sh", "src/device/%s_profile.c" % device, "src/device/%s_profile.c" % other, "tools/release-devices.sh", "tools/check-version.sh",
              "tools/set-version.sh", "tools/update-key.sh", "tools/system-pack.py"):
        (repo / f).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(ROOT / f, repo / f)
    for f, text in (("config/devices", "%s\n%s\n" % (device, other)), ("docs/releases/v%s.md" % VERSION, "- A point\n"),
                    (".gitignore", "out/\n"),
                    # What release.sh asks of the cores, and the page's words: not what this looks at
                    ("mk/build-small-cores.sh", "exit 0\n"), ("mk/core-stamp.sh", "exit 0\n"),
                    ("mk/libco-aarch64.sh", "exit 0\n"), ("tools/screenshare-tv-check.py", ""), ("tools/release-labels.py", "import sys\nprint('words for', *sys.argv[3:])\n")):
        (repo / f).parent.mkdir(parents=True, exist_ok=True)
        (repo / f).write_text(text, encoding="utf-8")
    (top / "vendor/cores").mkdir(parents=True)
    (top / "home").mkdir()
    bin_.mkdir()
    (bin_ / "gh").write_text(GH, encoding="utf-8")
    (bin_ / "gh").chmod(0o755)
    run("sh", "tools/update-key.sh", "new", str(key), check=True)
    run("sh", "tools/set-version.sh", VERSION, check=True)
    subprocess.run(["git", "init", "-q", "--bare", str(top / "origin")], env=env, check=True)
    for a in (["init", "-q", "-b", "main", "."], ["config", "user.name", "check"],
              ["config", "user.email", "check@localhost"], ["add", "-A"], ["commit", "-q", "-m", VERSION],
              ["remote", "add", "origin", str(top / "origin")], ["push", "-q", "origin", "main"]):
        run("git", *a, check=True)
    b, b2 = Board(device), Board(other)
    new, old, new2 = b.built("7.1.2-new"), b.built("7.1.2-old"), b2.built("7.1.2-new")

    def publish(what, wants, draft, args=(), boards=(b, b2), version=VERSION, **k):
        """release.sh on the files of boards, the first's as k says, the
        others' right. draft: the files its release create names, or none"""
        head = run("git", "rev-parse", "HEAD", check=True).stdout.strip()
        out = repo / "out/release" / ("v" + version)
        shutil.rmtree(out, ignore_errors=True)
        out.mkdir(parents=True)
        (top / "gh.log").write_text("")
        names = []
        for x in boards:
            d = x.device
            img, pack, unsigned = make(out, x, new, version=version, **k) if x is b else make(
                out, x, new2, x.pack_files(new2), version=version)
            lst = out / ("ZyperOS-%s-system.txt" % d)
            run("sh", "tools/update-key.sh", "sign", str(unsigned), str(lst), str(key), check=True)
            unsigned.unlink()
            names += [img.name, "ZyperOS-v%s-%s-sources.tar" % (version, d), pack.name, lst.name,
                      "ZyperOS-v%s-%s-update.zpk" % (version, d), "ZyperOS-%s-update.txt" % d]
        if "--rc" not in args:   # the compiler for apps, which a release carries and a candidate does not
            names.append("zyperos-sdk-toolchain-%s-linux-arm64.tar.xz" % version)
        for n in names:
            if not (out / n).exists():
                (out / n).write_bytes(lzma.compress(b"x") if n.endswith(".xz") else b"x")
        (out / "SHA256SUMS").write_text("".join(
            "%s  %s\n" % (hashlib.sha256((out / n).read_bytes()).hexdigest(), n) for n in names))
        (out / "BUILT-FROM").write_text("ZyperOS %s (%s), plastron/ included\n" % (version, head))
        r = run("bash", "tools/release.sh", *args, "--no-qemu", "--publish-built", stdin=subprocess.DEVNULL)
        said, asked = r.stdout + r.stderr, (top / "gh.log").read_text()
        create = [l for l in asked.splitlines() if l.startswith("release create")]
        gets = sorted(w for l in create for w in l.split() if w.startswith(("ZyperOS-", "zyperos-sdk-toolchain-")))
        row(r.returncode != 0 and wants in said and gets == (sorted(names) if draft else []) and bool(create) == draft, what,
            "rc %d, gh was asked:\n%s\nit said:\n%s" % (r.returncode, asked, said[-1500:]))
        shutil.rmtree(out)
    publish("release.sh: a right release gets to its draft", "the check's gh makes no release", True, pack=b.pack_files(new))
    publish("release.sh: another kernel in the pack, and GitHub is asked for no draft",
            "%s's system pack is not its image's system" % device, False, pack=b.pack_files(old))
    publish("release.sh: a root too big for the slot, and GitHub is asked for no draft",
            "more than a system slot holds", False, pack=b.pack_files(new), root_image=b"r" * (MB + 1))

    # The build's own look, before the list is signed: that part of the script
    # on the files as they come out of the container
    text = (ROOT / "tools/release.sh").read_text(encoding="utf-8")
    part = lambda a, z: text[text.index(a):text.index(z, text.index(a))]
    out = repo / "out/release" / ("v" + VERSION)
    script = "set -eu\nROOT=%s OUT=. DEVICES=%s VERSION=%s TAG=v%s UPDATES=1 UPDATE_KEY=%s\n" % (
        repo, device, VERSION, VERSION, key)
    script += part("image() {", "\n# System Update (") + "\n" + part("update_files() {", "\n#") + "\n"
    script += 'stop() { echo "release.sh: $*" >&2; exit 1; }\n' + part("system_pack() {", "\n\n") + "\n"
    script += "UPDATE_FILES=\n" + part("sign_list() {", "# QEMU's image: exactly")
    for what, pack, signed in (("a right pack's list is signed", b.pack_files(new), True),
                               ("the list of a pack with another kernel is never signed", b.pack_files(old), False)):
        shutil.rmtree(out, ignore_errors=True)
        out.mkdir(parents=True)
        make(out, b, new, pack)
        (out / ("ZyperOS-v%s-%s-sources.tar" % (VERSION, device))).write_bytes(b"x")
        up = out / ("ZyperOS-v%s-%s-update.zpk" % (VERSION, device))
        up.write_bytes(b"x")
        (out / ("ZyperOS-%s-update.txt.unsigned" % device)).write_text("version %s\npack %s 1 %s\nend 0\n" % (
            VERSION, up.name, hashlib.sha256(b"x").hexdigest()))
        r = subprocess.run(["bash", "-c", script], cwd=out, env=env, capture_output=True, text=True)
        have = (out / ("ZyperOS-%s-system.txt" % device)).exists()
        row(have == signed and (r.returncode == 0) == signed, "release.sh, after the build: " + what, r.stdout + r.stderr)
    shutil.rmtree(out)

    # A release candidate for one of the two: its version and notes on a
    # branch of main, as docs/releases/README.md makes one
    rc = VERSION + "-rc.2"
    run("sh", "tools/set-version.sh", rc, check=True)
    (repo / ("docs/releases/v%s.md" % rc)).write_text("- A point\n", encoding="utf-8")
    for a in (["checkout", "-q", "-b", "rc"], ["add", "-A"], ["commit", "-q", "-m", rc]):
        run("git", *a, check=True)
    one = dict(boards=(b,), version=rc, pack=b.pack_files(new))
    publish("release.sh --rc %s: a candidate for it alone gets to its draft, with its System Update files and no other's" % device,
            "the check's gh makes no release", True, args=("--rc", device), **one)
    publish("release.sh --rc: without a list it is for every handheld, so one's files are not enough",
            "SHA256SUMS has no ZyperOS-v%s-%s.img.xz" % (rc, other), False, args=("--rc",), **one)
    publish("release.sh --rc %s: another kernel in its pack stops it as well" % device,
            "%s's system pack is not its image's system" % device, False, args=("--rc", device), **dict(one, pack=b.pack_files(old)))
    publish("release.sh --rc: a handheld that is not in config/devices", "which has no nosuch", False, args=("--rc", device + " nosuch"), **one)
    publish("release.sh --rc: a handheld twice", "is listed twice", False, args=("--rc", "%s %s" % (device, device)), **one)
    publish("release.sh --rc: an empty list is no list", "usage:", False, args=("--rc", ""), **one)


def main():
    devices = subprocess.run(["sh", str(ROOT / "tools/release-devices.sh"), "list"], check=True,
                             capture_output=True, text=True, cwd=ROOT).stdout.split()
    with tempfile.TemporaryDirectory(prefix="zyperos-system-pack-") as t:
        top = Path(t).resolve()
        each_handheld(top, devices)
        boards = [Board(d) for d in devices]
        for gpt in (False, True):
            one_by_one(top, next(b for b in boards if b.gpt == gpt))
        release_sh(top, devices[0], devices[1])
    print("check-system-pack: " + ("%d failed" % fails if fails else "all passed"))
    sys.exit(1 if fails else 0)


main()

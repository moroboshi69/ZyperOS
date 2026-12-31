#!/usr/bin/env python3
"""Whether a release's system pack is its card image's own system.

    tools/system-pack.py DEVICE VERSION IMAGE.img.xz PACK.zpk LIST

LIST is the pack's list, signed (ZyperOS-<device>-system.txt) or not yet
(.unsigned). System Update writes the pack's root and boot files into the slot
of a card that is in use (docs/updates.md, layer 2), so a pack with another
kernel than the image's, which is the one that was tried, reaches everybody
who updates. tools/release.sh asks this for every device before it signs a
list and before it publishes. It ends 1, and says why, unless:

  - the list is this device's and this version's, a system's;
  - each file unpacks out of the pack to the size and SHA-256 its line says;
  - every file of the image's slot a (its boot partition's a/ folder: the
    kernel, the device trees, the initramfs) is in the pack with the same
    bytes, or for one with an LZ4 form of its own in boot/lz4/, that form;
  - the pack's kernels (boot/Image, boot/Image.lz4, boot/lz4/Image) are one
    kernel in its forms: an old one beside a new one starts on some cards only;
  - its root is the image's root A, byte for byte;
  - the root fits a system slot: 512 MiB on every card laid out so far, which
    keeps the size it has, and the image's own two slots.

The image is read once, from its start to the end of root A, and never
written out. Python's standard library and xz.
"""
import hashlib
import struct
import subprocess
import sys
import zlib

# A card's slots, on every device since the first with slots: a genimage.cfg
# with bigger ones changes new cards only (docs/updates.md, "too-big")
SLOT = 512 << 20
MB = 1 << 20


class Bad(Exception):
    pass


def lz4_frame(data):
    """An LZ4 frame unpacked (lz4 -9's, as U-Boot's booti takes it)."""
    if data[:4] != b"\x04\x22\x4d\x18":
        raise Bad("is no LZ4 frame")
    flags = data[4]
    at = 7 + (8 if flags & 8 else 0) + (4 if flags & 1 else 0)
    out = bytearray()
    while True:
        (n,) = struct.unpack_from("<I", data, at)
        at += 4
        if n == 0:
            return bytes(out)
        end = at + (n & 0x7FFFFFFF)
        if end > len(data):
            raise Bad("ends early")
        if n >> 31:
            out += data[at:end]
            at = end
        while at < end:
            token = data[at]
            at += 1
            run = token >> 4
            if run == 15:
                while True:
                    run += data[at]
                    at += 1
                    if data[at - 1] != 255:
                        break
            out += data[at:at + run]
            at += run
            if at >= end:
                break
            back = data[at] | data[at + 1] << 8
            at += 2
            run = token & 15
            if run == 15:
                while True:
                    run += data[at]
                    at += 1
                    if data[at - 1] != 255:
                        break
            run += 4
            start = len(out) - back
            if back == 0 or start < 0:
                raise Bad("is damaged")
            if back >= run:
                out += out[start:start + run]
            else:
                out += (bytes(out[start:]) * (run // back + 1))[:run]
        if flags & 16:
            at += 4


class Fat:
    """A FAT16 or FAT32 partition in memory: the files of one folder."""

    def __init__(self, data):
        self.d = data
        if len(data) < 512 or data[510:512] != b"\x55\xaa":
            raise Bad("has no FAT boot sector")
        size, self.per, reserved, fats, root, small = struct.unpack_from("<HBHBHH", data, 11)
        if size not in (512, 1024, 2048, 4096) or not self.per or not fats:
            raise Bad("has no FAT boot sector")
        fat = struct.unpack_from("<H", data, 22)[0] or struct.unpack_from("<I", data, 36)[0]
        total = small or struct.unpack_from("<I", data, 32)[0]
        self.fat = reserved * size
        root_at = self.fat + fats * fat * size
        self.data = root_at + (root * 32 + size - 1) // size * size
        self.per *= size
        clusters = (total * size - self.data) // self.per
        if clusters < 4085:
            raise Bad("is FAT12, which no ZyperOS image has")
        self.wide = clusters >= 65525
        self.end = clusters + 2
        self.root = self.chain(struct.unpack_from("<I", data, 44)[0]) if self.wide else data[root_at:self.data]

    def chain(self, c, size=None):
        out, seen = [], 0
        while 2 <= c < self.end:
            at = self.data + (c - 2) * self.per
            out.append(self.d[at:at + self.per])
            seen += 1
            if seen > self.end:
                raise Bad("has a file that goes round in its FAT")
            c = (struct.unpack_from("<I", self.d, self.fat + 4 * c)[0] & 0x0FFFFFFF if self.wide
                 else struct.unpack_from("<H", self.d, self.fat + 2 * c)[0])
        out = b"".join(out)
        if size is None:
            return out
        if len(out) < size:
            raise Bad("has a file shorter than its folder says")
        return out[:size]

    def entries(self, folder):
        """name: (is a folder, first cluster, size)"""
        out, long = {}, ""
        for at in range(0, len(folder) - 31, 32):
            e = folder[at:at + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5:
                long = ""
            elif e[11] == 15:
                part = (e[1:11] + e[14:26] + e[28:32]).decode("utf-16-le", "replace")
                long = part.split("\0")[0] + ("" if e[0] & 0x40 else long)
            else:
                if not e[11] & 8:
                    base, ext = e[:8].decode("latin-1").rstrip(), e[8:11].decode("latin-1").rstrip()
                    # Windows NT's bits for a short name in small letters
                    base = base.lower() if e[12] & 8 else base
                    ext = ext.lower() if e[12] & 16 else ext
                    high, low = struct.unpack_from("<H", e, 20)[0], struct.unpack_from("<H", e, 26)[0]
                    out[long or base + ("." + ext if ext else "")] = (
                        bool(e[11] & 16), high << 16 | low if self.wide else low, struct.unpack_from("<I", e, 28)[0])
                long = ""
        return out

    def folder(self, name):
        """name: bytes, for each file of a folder of the partition's top"""
        top = {n.lower(): e for n, e in self.entries(self.root).items()}
        if name not in top or not top[name][0]:
            raise Bad("has no %s/ folder" % name)
        return {n: self.chain(c, size) if size else b""
                for n, (is_dir, c, size) in self.entries(self.chain(top[name][1])).items() if not is_dir}


def partitions(head):
    """number: (start, size) in bytes, from a card image's first MiB."""
    if head[510:512] != b"\x55\xaa":
        raise Bad("the image has no partition table")
    if head[512:520] == b"EFI PART":
        (at,), (count, each) = struct.unpack_from("<Q", head, 512 + 72), struct.unpack_from("<II", head, 512 + 80)
        out = {}
        for i in range(count):
            e = head[at * 512 + i * each:][:48]
            if any(e[:16]):
                first, last = struct.unpack_from("<QQ", e, 32)
                out[i + 1] = (first * 512, (last - first + 1) * 512)
        return out
    out = {}
    for i in range(4):
        start, size = struct.unpack_from("<II", head, 446 + 16 * i + 8)
        if head[446 + 16 * i + 4] and size:
            out[i + 1] = (start * 512, size * 512)
    return out


def read_image(path, root_size):
    """Slot a's files, the SHA-256 of the root_size bytes root A starts with,
    and the smaller of the image's two slots."""
    xz = subprocess.Popen(["xz", "-dc", path], stdout=subprocess.PIPE)
    at = 0

    def read(n, sink=None):
        nonlocal at
        out = []
        while n:
            b = xz.stdout.read(min(n, 4 * MB))
            if not b:
                raise Bad("the image ends early")
            at += len(b)
            n -= len(b)
            if sink:
                sink(b)
            else:
                out.append(b)
        return b"".join(out)
    try:
        table = partitions(read(MB))
        # 1 the boot partition, 2 root A, 4 root B, on MBR and GPT alike
        # (plastron's post-image-slots.sh)
        for i, what in (1, "boot partition"), (2, "root A"), (4, "root B"):
            if i not in table:
                raise Bad("the image has no partition %d (%s)" % (i, what))
        if not at <= table[1][0] < table[1][0] + table[1][1] <= table[2][0]:
            raise Bad("the image's boot partition is not before root A")
        read(table[1][0] - at, len)
        try:
            files = Fat(read(table[1][1])).folder("a")
        except Bad as e:
            raise Bad(str(e) if str(e).startswith("the image") else "the image's boot partition %s" % e)
        read(table[2][0] - at, len)
        slot = min(table[2][1], table[4][1])
        # A root bigger than its slot is said by its size: root A is not read
        h = hashlib.sha256()
        if root_size <= slot:
            read(root_size, h.update)
        return files, h.hexdigest(), slot
    finally:
        xz.kill()
        xz.stdout.close()
        xz.wait()


def read_pack(pack, listing, device, version):
    """The pack's boot files, and its root's size and SHA-256, each read out
    of the pack and held to its line."""
    with open(listing, encoding="utf-8") as f:
        lines = f.read().splitlines()
    for want in ("kind system", "device " + device, "version " + version):
        word = want.split()[0]
        have = [l for l in lines if l.startswith(word + " ")]
        if have != [want]:
            raise Bad("its list says \"%s\", not \"%s\"" % ("; ".join(have) or "no " + word, want))
    boot, root = {}, None
    with open(pack, "rb") as f:
        for line in lines:
            if not line.startswith("file "):
                continue
            _, sha, size, offset, stored, method, name = line.split(" ", 6)
            size, left = int(size), int(stored)
            keep = name.startswith("boot/")
            h, n, kept = hashlib.sha256(), 0, []
            z = zlib.decompressobj(31) if method == "g" else None
            f.seek(int(offset))
            while left:
                b = f.read(min(left, 4 * MB))
                if not b:
                    raise Bad("the pack ends inside %s" % name)
                left -= len(b)
                try:
                    b = z.decompress(b) if z else b
                except zlib.error as e:
                    raise Bad("%s does not unpack (%s)" % (name, e))
                h.update(b)
                n += len(b)
                if keep:
                    kept.append(b)
            if (n, h.hexdigest()) != (size, sha):
                raise Bad("%s in the pack is not what its list says" % name)
            if keep:
                boot[name[5:]] = b"".join(kept)
            elif name == "root.squashfs":
                root = (size, sha)
    if not root:
        raise Bad("the pack has no root.squashfs")
    return boot, root


def short(b):
    return hashlib.sha256(b).hexdigest()[:16]


def look(device, version, image, pack, listing):
    """What is wrong, a line each, and what the pack holds."""
    boot, (size, sha) = read_pack(pack, listing, device, version)
    files, image_sha, slot = read_image(image, size)
    bad = []
    if size > min(slot, SLOT):
        bad.append("its root is %d bytes, %d more than a system slot holds (%d MiB): no card could install it"
                   % (size, size - min(slot, SLOT), min(slot, SLOT) // MB))
    elif sha != image_sha:
        bad.append("its root is not the image's root A")
    if "Image" not in files:
        bad.append("the image's slot a has no Image")
    for n in sorted(files):
        forms = [boot[k] for k in (n, "lz4/" + n) if k in boot]
        if not forms:
            bad.append("it has no boot/%s, which the image starts from" % n)
        elif files[n] not in forms:
            bad.append("its boot/%s is not the image's (%s, the image's is %s)"
                       % (n, " and ".join(short(b) for b in forms), short(files[n])))
    kernels = {}
    for n in ("Image", "Image.lz4", "lz4/Image"):
        if n not in boot:
            continue
        b = boot[n]
        if b[:4] == b"\x04\x22\x4d\x18":
            try:
                b = lz4_frame(b)
            except (Bad, IndexError, struct.error) as e:
                bad.append("its boot/%s does not unpack (%s)" % (n, e))
                continue
        elif n != "Image":
            bad.append("its boot/%s is not LZ4" % n)
            continue
        kernels[n] = b
    if "Image" not in boot:
        bad.append("it has no boot/Image")
    if len(set(kernels.values())) > 1:
        bad.append("its kernels are not one kernel: " + ", ".join("boot/%s %s" % (n, short(b)) for n, b in kernels.items()))
    kernel = kernels.get("Image", b"")
    at = kernel.find(b"Linux version ")
    linux = kernel[at:at + 200].split(b"\n")[0].split(b" ")[2].decode("latin-1") if at >= 0 else "?"
    return bad, "Linux %s (%s), %d boot files, root %d MiB of %d" % (
        linux, hashlib.sha256(kernel).hexdigest()[:16], len(files), -(-size // MB), min(slot, SLOT) // MB)


def main():
    if len(sys.argv) != 6:
        sys.exit("usage: tools/system-pack.py DEVICE VERSION IMAGE.img.xz PACK.zpk LIST")
    device, version, image, pack, listing = sys.argv[1:]
    try:
        bad, what = look(device, version, image, pack, listing)
    except (Bad, OSError, ValueError, struct.error) as e:
        bad, what = [str(e)], ""
    for b in bad:
        print("system-pack: %s: %s" % (device, b), file=sys.stderr)
    if bad:
        sys.exit(1)
    print("system-pack: %s: the image's own system: %s" % (device, what))


if __name__ == "__main__":
    main()

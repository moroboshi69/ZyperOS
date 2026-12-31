#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Archives for check-unzip: one good one with every kind of file the reader
meets, and the same archive broken in each way a card or a careless tool
breaks one. Written to the folder given, with the list of what each must do
(cases.txt). The same bytes every time: no clock, no random source of the
system's.

    python3 -I zip-fixtures.py OUT_DIR
"""
import os
import struct
import sys
import zipfile
import zlib


def noise(n, seed):
    """n bytes that do not compress, from a small generator of our own"""
    out = bytearray()
    x = seed
    while len(out) < n:
        x = (x * 6364136223846793005 + 1442695040888963407) & 0xFFFFFFFFFFFFFFFF
        out += struct.pack("<Q", x)
    return bytes(out[:n])


def skew(n, seed):
    """n bytes whose values are far from equally common: half of them are 16
    values, a quarter 16 more, and so on, so that their Huffman codes run
    from short to the longest there are (15 bits)"""
    out = bytearray()
    x = seed
    while len(out) < n:
        x = (x * 6364136223846793005 + 1442695040888963407) & 0xFFFFFFFFFFFFFFFF
        v = x >> 20
        k = 0
        while k < 15 and not (v >> k) & 1:
            k += 1
        out.append(k * 16 + ((x >> 40) & 15))
    return bytes(out)


def archive(entries):
    """an archive of (name, data, packed) whose packed bytes are a raw deflate
    stream made here, which zipfile has no way to write"""
    body, listing = b"", b""
    for name, data, packed in entries:
        name = name.encode()
        fields = struct.pack("<HHHHHIIIHH", 20, 0, 8, 0, 0x21, zlib.crc32(data), len(packed), len(data), len(name), 0)
        listing += b"PK\x01\x02" + struct.pack("<H", 20) + fields + struct.pack("<HHHII", 0, 0, 0, 0, len(body)) + name
        body += b"PK\x03\x04" + fields + name + packed
    end = struct.pack("<HHHHIIH", 0, 0, len(entries), len(entries), len(listing), len(body), 0)
    return body + listing + b"PK\x05\x06" + end


def flushed(parts, flush, level=9):
    """a raw deflate stream of the parts with a flush after each but the last:
    an empty stored block, wherever in a byte the block before it ended"""
    co = zlib.compressobj(level, zlib.DEFLATED, -15)
    packed = b"".join(co.compress(p) + co.flush(flush) for p in parts[:-1])
    return packed + co.compress(parts[-1]) + co.flush()


def main(out):
    os.makedirs(os.path.join(out, "expect"), exist_ok=True)
    text = ("Alice was beginning to get very tired of sitting by her sister on the bank, "
            "and of having nothing to do. ").encode() * 9000
    files = [
        ("mimetype", b"application/epub+zip", zipfile.ZIP_STORED, None),
        ("text/a.txt", text, zipfile.ZIP_DEFLATED, 9),
        ("text/fast.txt", text[:70000], zipfile.ZIP_DEFLATED, 1),
        ("bin/noise.bin", noise(300000, 7), zipfile.ZIP_DEFLATED, 6),
        ("bin/stored.bin", noise(70000, 9), zipfile.ZIP_STORED, None),
        ("bin/skew.bin", skew(200000, 11), zipfile.ZIP_DEFLATED, 9),
        ("tiny.txt", b"hello hello hello", zipfile.ZIP_DEFLATED, 9),
        ("one.txt", b"a", zipfile.ZIP_DEFLATED, 9),
        ("empty.txt", b"", zipfile.ZIP_DEFLATED, 9),
        ("Dir/Name.TXT", "caf\u00e9 \u5427\n".encode(), zipfile.ZIP_DEFLATED, 9),
    ]
    good = os.path.join(out, "good.zip")
    with zipfile.ZipFile(good, "w") as z:
        for name, data, method, level in files:
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = method
            z.writestr(info, data, compresslevel=level)
            flat = os.path.join(out, "expect", name.replace("/", "__"))
            with open(flat, "wb") as f:
                f.write(data)
    raw = open(good, "rb").read()
    cases = ["good good.zip %d" % len(files), "find good.zip dir/name.txt Dir/Name.TXT"]

    def write(name, data):
        with open(os.path.join(out, name), "wb") as f:
            f.write(data)

    def central(data, name):
        """where the central header of `name` starts"""
        at = data.rfind(b"PK\x01\x02")
        while at >= 0:
            n = struct.unpack_from("<H", data, at + 28)[0]
            if data[at + 46:at + 46 + n] == name.encode():
                return at
            at = data.rfind(b"PK\x01\x02", 0, at)
        raise SystemExit("no entry " + name)

    def local_data(data, name):
        c = central(data, name)
        lho = struct.unpack_from("<I", data, c + 42)[0]
        n, x = struct.unpack_from("<HH", data, lho + 26)
        return lho + 30 + n + x

    # A copy that stopped part way
    write("cut.zip", raw[:len(raw) * 6 // 10])
    cases.append("fail cut.zip - DAMAGED")
    # One bit wrong in a deflated file's data, and in a stored one's
    b = bytearray(raw)
    b[local_data(raw, "text/a.txt") + 400] ^= 0x10
    write("bit.zip", bytes(b))
    cases.append("fail bit.zip text/a.txt DAMAGED")
    b = bytearray(raw)
    b[local_data(raw, "bin/stored.bin") + 400] ^= 0x10
    write("bitstored.zip", bytes(b))
    cases.append("fail bitstored.zip bin/stored.bin DAMAGED")
    # The list says a file is smaller than its data makes, and larger
    for tag, delta in (("less", -1000), ("more", 1000)):
        b = bytearray(raw)
        c = central(raw, "text/a.txt")
        size = struct.unpack_from("<I", raw, c + 24)[0]
        struct.pack_into("<I", b, c + 24, size + delta)
        write("size%s.zip" % tag, bytes(b))
        cases.append("fail size%s.zip text/a.txt DAMAGED" % tag)
    # A file that says it is 3 GB
    b = bytearray(raw)
    struct.pack_into("<I", b, central(raw, "text/a.txt") + 24, 3 << 30)
    write("huge.zip", bytes(b))
    cases.append("fail huge.zip text/a.txt TOO_LARGE")
    # Its data past the end of the file
    b = bytearray(raw)
    struct.pack_into("<I", b, central(raw, "tiny.txt") + 42, len(raw) - 8)
    write("past.zip", bytes(b))
    cases.append("fail past.zip tiny.txt DAMAGED")
    # A store's lock
    b = bytearray(raw)
    c = central(raw, "text/a.txt")
    struct.pack_into("<H", b, c + 8, struct.unpack_from("<H", raw, c + 8)[0] | 1)
    write("locked.zip", bytes(b))
    cases.append("fail locked.zip text/a.txt LOCKED")
    # A method the reader has not
    b = bytearray(raw)
    struct.pack_into("<H", b, central(raw, "text/a.txt") + 10, 14)
    write("method.zip", bytes(b))
    cases.append("fail method.zip text/a.txt NOT_A_BOOK")
    # zip64's mark in the end record
    b = bytearray(raw)
    end = raw.rfind(b"PK\x05\x06")
    struct.pack_into("<HH", b, end + 8, 0xFFFF, 0xFFFF)
    write("zip64.zip", bytes(b))
    cases.append("fail zip64.zip - TOO_LARGE")
    # More files than the list has room for
    b = bytearray(raw)
    struct.pack_into("<HH", b, end + 8, 4000, 4000)
    write("count.zip", bytes(b))
    cases.append("fail count.zip - DAMAGED")
    # Not an archive at all, and nothing at all
    write("noise.bin", noise(5000, 3))
    cases.append("fail noise.bin - NOT_A_BOOK")
    write("empty.bin", b"")
    cases.append("fail empty.bin - NOT_A_BOOK")
    cases.append("fail nothere.zip - NO_FILE")
    # An archive with no files is an archive
    with zipfile.ZipFile(os.path.join(out, "none.zip"), "w"):
        pass
    cases.append("good none.zip 0")
    # Raw deflate streams, for the inflater alone: each level's blocks
    for level in (0, 1, 6, 9):
        co = zlib.compressobj(level, zlib.DEFLATED, -15)
        write("raw%d.deflate" % level, co.compress(text[:200000]) + co.flush())
        cases.append("inflate raw%d.deflate 200000" % level)
    write("raw.bin", text[:200000])
    # A stored block after a block whose end is a short code (3 bits here):
    # the inflater then holds a whole byte past the one the block ended in.
    # 2327 times "=", a flush, "end".
    run = b"=" * 2327 + b"end"
    write("flush.deflate", bytes.fromhex("ecc18100000000c320b2f96bfd2055010070030000ffff4bcd4b0100"))
    write("flush.bin", run)
    cases.append("inflate flush.deflate %d flush.bin" % len(run))
    # The same as files of an archive. Each 258 more of a run is one more
    # copy, a few bits, so the stored block comes at other places in a byte.
    entries = []
    for tag, flush in (("sync", zlib.Z_SYNC_FLUSH), ("full", zlib.Z_FULL_FLUSH)):
        for n in [base + 258 * k for base in (2327, 2334) for k in range(8)]:
            parts = [b"=" * n, b"end"]
            entries.append(("flush/%s-%d.txt" % (tag, n), b"".join(parts), flushed(parts, flush)))
        # Many flushes in one file, of runs, of text, and of what is stored
        parts = [b"-" * (900 + 131 * k) for k in range(24)] + [text[:5000], noise(3000, 13), b"=" * 4000, b"end"]
        entries.append(("flush/%s-many.bin" % tag, b"".join(parts), flushed(parts, flush)))
    for name, data, packed in entries:
        write(os.path.join("expect", name.replace("/", "__")), data)
    write("flush.zip", archive(entries))
    cases.append("good flush.zip %d" % len(entries))
    # Far more packed bytes than five letters need: a good stream, with
    # 100000 bytes of empty stored blocks before them. Beside it, a file
    # that is larger packed than not, which its own size as the limit takes.
    hard = noise(150000, 17)
    write("padded.zip", archive([
        ("padded.txt", b"hello", b"\x00\x00\x00\xff\xff" * 20000 + flushed([b"hello"], zlib.Z_SYNC_FLUSH)),
        ("hard.bin", hard, flushed([hard], zlib.Z_SYNC_FLUSH)),
    ]))
    cases.append("over padded.zip padded.txt 1000")
    cases.append("fits padded.zip hard.bin %d" % len(hard))
    cases.append("fits good.zip tiny.txt 17")
    cases.append("mutate good.zip 1500 1")
    cases.append("inflate-mutate raw9.deflate 4000 5")
    cases.append("inflate-mutate raw1.deflate 4000 6")
    with open(os.path.join(out, "cases.txt"), "w") as f:
        f.write("\n".join(cases) + "\n")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: zip-fixtures.py OUT_DIR")
    main(sys.argv[1])

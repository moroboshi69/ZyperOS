#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A made-up Saturn disc for the Saturn core's Beehive check
(mk/yabasanshiro-hive-check.c), and its pack, tools/fixtures/saturn-hive/.

    python3 tools/saturn-hive-fixtures.py disc DIR
        writes the disc into DIR: Saturn Test.cue and its three .bin files,
        byte for byte the same on every run, and checks them against
        manifest.json (mk/build-yabasanshiro-beehive.sh, before the check)
    python3 tools/saturn-hive-fixtures.py make --beehive PATH
        writes the disc, packs it with Beehive's `beehive pack` into
        tools/fixtures/saturn-hive/saturn-test.hive, and writes manifest.json
        (test-only, once: the build has no Beehive)

The disc is laid out as a Redump Saturn dump is, a file a track: a data
track (Mode 1, sector 0 the Saturn's "SEGA SEGASATURN " header, the rest
counters and hashed noise), then two audio tracks, each with a stored INDEX 00
pregap: the first's silent, as most discs have, and the second's music, as
some do. The music is a tone whose loudness changes every sector, so the
check can tell a track read in place from one read a sector off. No game
data: everything is generated. Only the pack and the manifest are committed.
"""
import argparse
import hashlib
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import discfix  # noqa: E402

FIX = os.path.join(HERE, "fixtures", "saturn-hive")
NAME = "Saturn Test"
DATA_SECTORS = 24
TRACKS = [  # (stored pregap sectors, music in the pregap, sectors from INDEX 01)
    (150, False, 60),
    (40, True, 60),
]


def _data_track():
    out = bytearray()
    for lba in range(DATA_SECTORS):
        user = bytearray(discfix.noise(f"saturn{lba}", 2048))
        user[0:4] = lba.to_bytes(4, "little")
        if lba == 0:
            user[0:16] = b"SEGA SEGASATURN "
            user[16:32] = b"SEGA TP T-999   "
        out += discfix.mode1(lba, bytes(user))
    return bytes(out)


def _music(sectors, seed):
    """16-bit stereo, little-endian like a .bin: a tone, its loudness a new
    step every sector"""
    out = bytearray()
    for s in range(sectors):
        amp = 1500 + hashlib.md5(f"{seed}{s}".encode()).digest()[0] * 70
        for i in range(588):
            k = s * 588 + i
            v = int(amp * math.sin(k / 17.0))
            out += struct.pack("<hh", v, -v)
    return bytes(out)


def disc(d):
    """Writes the disc into d; returns {file name: md5}"""
    files = {f"{NAME} (Track 01).bin": _data_track()}
    cue = [f'FILE "{NAME} (Track 01).bin" BINARY', "  TRACK 01 MODE1/2352", "    INDEX 01 00:00:00"]
    for n, (pregap, loud, length) in enumerate(TRACKS, start=2):
        name = f"{NAME} (Track {n:02d}).bin"
        gap = _music(pregap, f"gap{n}") if loud else bytes(pregap * 2352)
        files[name] = gap + _music(length, f"track{n}")
        cue += [f'FILE "{name}" BINARY', f"  TRACK {n:02d} AUDIO", "    INDEX 00 00:00:00",
                f"    INDEX 01 00:{pregap // 75:02d}:{pregap % 75:02d}"]
    files[f"{NAME}.cue"] = ("\r\n".join(cue) + "\r\n").encode()
    os.makedirs(d, exist_ok=True)
    for name, data in files.items():
        with open(os.path.join(d, name), "wb") as f:
            f.write(data)
    return {name: hashlib.md5(data).hexdigest() for name, data in files.items()}


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("disc").add_argument("dir")
    mk = sub.add_parser("make")
    mk.add_argument("--beehive", required=True)
    a = ap.parse_args()

    if a.cmd == "disc":
        got = disc(a.dir)
        with open(os.path.join(FIX, "manifest.json")) as f:
            want = json.load(f)["disc"]
        if got != want:
            for name in sorted(set(got) | set(want)):
                if got.get(name) != want.get(name):
                    print(f"!! {name}: md5 {got.get(name)}, manifest.json says {want.get(name)}", file=sys.stderr)
            sys.exit(1)
        return

    tmp = tempfile.mkdtemp()
    try:
        hashes = disc(tmp)
        version = subprocess.run([a.beehive, "--version"], capture_output=True, text=True, check=True).stdout.strip()
        subprocess.run([a.beehive, "pack", os.path.join(tmp, f"{NAME}.cue"), "-o", tmp], check=True)
        os.makedirs(FIX, exist_ok=True)
        hive = os.path.join(FIX, "saturn-test.hive")
        shutil.copyfile(os.path.join(tmp, f"{NAME}.hive"), hive)
        with open(hive, "rb") as f:
            hive_md5 = hashlib.md5(f.read()).hexdigest()
        with open(os.path.join(FIX, "manifest.json"), "w") as f:
            json.dump({"made_with": version, "disc": hashes, "saturn-test.hive": hive_md5}, f, indent=1, sort_keys=True)
            f.write("\n")
    finally:
        shutil.rmtree(tmp)


if __name__ == "__main__":
    main()

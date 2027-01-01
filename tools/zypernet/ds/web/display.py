#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A two-screen DS test cartridge, assembled from display.s."""
from pathlib import Path
import struct
import sys

ARM9 = [
    0xe3a00301, 0xe3a01405, 0xe2802a01, 0xe2813b01, 0xe3a04801, 0xe5804000,
    0xe5824000, 0xe3a08621, 0xe1d050b6, 0xe3550060, 0x33a0601f, 0x23a06e3e,
    0xe3a07b1f, 0x2387701f, 0xe5989000, 0xe3190040, 0x03877e3e, 0xe1c160b0,
    0xe1c370b0, 0xeafffff3,
]
ARM7 = [0xe3a00301, 0xe2800c01, 0xe3a01621, 0xe1d023b6, 0xe5812000, 0xeafffffc]


def cartridge():
    rom = bytearray(0xa000)
    rom[:18] = b"ZYPER LCD TEST0001"
    struct.pack_into("<8I", rom, 0x20, 0x8000, 0x02000000, 0x02000000, len(ARM9)*4,
                     0x9000, 0x037f8000, 0x037f8000, len(ARM7)*4)
    struct.pack_into("<2I", rom, 0x80, len(rom), 0x4000)
    struct.pack_into(f"<{len(ARM9)}I", rom, 0x8000, *ARM9)
    struct.pack_into(f"<{len(ARM7)}I", rom, 0x9000, *ARM7)
    return rom


if __name__ == "__main__":
    Path(sys.argv[1]).write_bytes(cartridge())

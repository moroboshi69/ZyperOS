#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Write the serial cable probe for the supplied .gb, .gbc or .gba path."""
from pathlib import Path
import runpy
import struct
import sys


def cartridge():
    # ARM7TDMI, ARM mode. Two copies of this program run on the link.
    words = [
        # r0 = IO, r1 = EWRAM, r2 = IO + 0x100, r3 = backdrop palette.
        0xe3a00301, 0xe3a01402, 0xe2802c01, 0xe3a03405,
        # Enable the display, RCNT = 0, SIOCNT = 0x2003 (multiplayer).
        0xe3a04000, 0xe1c040b0, 0xe1c243b4, 0xe3a04a02, 0xe3844003, 0xe1c242b8,
        # Wait for visible lines and then VBlank (VCOUNT >= 160).
        0xe1d040b6, 0xe35400a0, 0x2afffffc, 0xe1d040b6, 0xe35400a0, 0x3afffffc,
        # Previous replies SIOMULTI0, SIOMULTI1 at EWRAM +2 and +4.
        0xe1d242b0, 0xe1c140b2, 0xe1d242b2, 0xe1c140b4,
        # SIOCNT bits 4..5 give this board's ID. Store it at +6.
        0xe1d252b8, 0xe2056030, 0xe1a06226, 0xe1c160b6,
        # ~KEYINPUT & 1023 to +0 and SIOMLT_SEND.
        0xe1d273b0, 0xe1e07007, 0xe1a07b07, 0xe1a07b27, 0xe1c170b0, 0xe1c272ba,
        # Backdrop = keys | ID << 14. Increment the counter at +8.
        0xe1877706, 0xe1c370b0, 0xe1d180b8, 0xe2888001, 0xe1c180b8,
        # Only the primary (SIOCNT bit 2 clear) starts a transfer. Repeat.
        0xe3150004, 0x03855080, 0x01c252b8, 0xeaffffe2,
    ]
    out = bytearray(0x4000)
    struct.pack_into("<I", out, 0, 0xea00002e)  # branch to 0xc0
    out[0xa0:0xb0] = b"ZYPERNET SIOZLPE"
    out[0xb2] = 0x96
    out[0xbd] = (-sum(out[0xa0:0xbd]) - 0x19) & 255
    struct.pack_into(f"<{len(words)}I", out, 0xc0, *words)
    return out


def gb_probe(color, fast):
    """Reuse the existing link test. Both boards take turns as clock owner."""
    source = Path(__file__).resolve().parents[2] / "gblink-rom.py"
    rom = bytearray(runpy.run_path(str(source))["rom"]())
    if color:
        # Initialize the CGB background palette during VBlank, then
        # enter the same code. Color zero is white, color three black.
        rom[0x143] = 0xc0
        rom[0x101:0x104] = bytes.fromhex("c3 00 30")
        code = bytes.fromhex("f0 44 fe 90 38 fa 3e 80 e0 68")
        for b in (255, 127, 0, 0, 0, 0, 0, 0):
            code += bytes([0x3e, b, 0xe0, 0x69])
        code += bytes.fromhex("c3 50 01")
        rom[0x3000:0x3000 + len(code)] = code
        if fast:
            # SC bit 1 selects the CGB fast serial clock.
            for sc in (0x80, 0x81):
                at = rom.index(bytes([0x3e, sc, 0xe0, 2]))
                rom[at + 1] |= 2
        rom[0x14d] = (-sum(rom[0x134:0x14d]) - 25) & 255
        rom[0x14e:0x150] = bytes(2)
        rom[0x14e:0x150] = (sum(rom) & 0xffff).to_bytes(2, "big")
    return rom


if __name__ == "__main__":
    path = Path(sys.argv[1])
    path.write_bytes(gb_probe(path.suffix == ".gbc", "--fast" in sys.argv[2:]) if path.suffix in (".gb", ".gbc") else cartridge())

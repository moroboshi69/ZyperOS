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
    return gba(words)


def heavy():
    """A match with the work of a real game, for the two threads: layers,
    sprites, sound and nine transfers a picture by interrupt. Each board
    sends its own numbers and its keys, and sums both words of each transfer."""
    return gba([
        # Handler, video memory, palette, sprites and a table that all look random.
        0xe3a00301, 0xe3a01402, 0xe2802c01, 0xe28f3f4a, 0xe3a04403, 0xe2844c7f,
        0xe58430fc, 0xe3a0709d, 0xe3a05406, 0xe3a06906, 0xeb00003c, 0xe3a05405,
        0xe3a06b01, 0xeb000039, 0xe3a05407, 0xe3a06b01, 0xeb000036, 0xe2815902,
        0xe3a06902, 0xeb000033, 0xe5817010,
        # Four layers and the sprites, one over the other with alpha.
        0xe59f31c8, 0xe5803008, 0xe59f31c4, 0xe580300c, 0xe59f31c0, 0xe5803050,
        0xe3a03d7d, 0xe1c030b0,
        # Sound A from the table, 32768 samples a second.
        0xe3a03080, 0xe1c038b4, 0xe59f31ac, 0xe5803080, 0xe59f31a8, 0xe5823000,
        # Multiplayer serial at 115200 with its interrupt, and those of the screen.
        0xe3a03000, 0xe1c233b4, 0xe59f319c, 0xe1c232b8, 0xe3a03018, 0xe1c030b4,
        0xe3a03083, 0xe5803200, 0xe3a03001, 0xe5803208,
        # The game: each picture, 1024 steps over the table in ARM and THUMB code.
        0xe1d130b8, 0xe1c130ba, 0xef020000, 0xe1d130b8, 0xe1d140ba, 0xe1530004,
        0x0afffffa, 0xe1d180b0, 0xe2815902, 0xe3a06b01, 0xe8951e00, 0xe0299008,
        0xe02aba99, 0xe08bb3ec, 0xe09cc00a, 0x41a081ac, 0xe8a51e00, 0xe28f4011,
        0xe1a0e00f, 0xe12fff14, 0xe2566001, 0x1afffff3, 0xeaffffe8,
        # The THUMB part of a step.
        0x00fc886f, 0x2c40407c, 0x1d64d300, 0x477080ec,
        # Fill r6 bytes at r5 from the xorshift in r7.
        0xe0277687, 0xe02778a7, 0xe0277287, 0xe4857004, 0xe2566004, 0x1afffff9,
        0xe12fff1e,
        # The BIOS comes here with r0 = IO. r12 = EWRAM, r1 = what happened.
        0xe2802c02, 0xe5921000, 0xe0011821, 0xe1c210b2, 0xe3a0c402, 0xe2422c01,
        # Each line moves two layers.
        0xe3110002, 0x11d030b6, 0x11c031b0, 0x11c031be,
        # Each picture: count it, read the keys (they also move a layer), sound from the start, nine words.
        0xe3110001, 0x0a000012, 0xe1dc30b8, 0xe2833001, 0xe1cc30b8, 0xe1d233b0,
        0xe1e03b03, 0xe1a03b23, 0xe1cc30b0, 0xe1c031b4, 0xe3a03000, 0xe58030c4,
        0xe28c3902, 0xe58030bc, 0xe28030a0, 0xe58030c0, 0xe59f3090, 0xe58030c4,
        0xe3a03009, 0xe58c3014, 0xea000009,
        # Each transfer: both words into the sum at +24, one more at +28.
        0xe3110080, 0x012fff1e, 0xe5923020, 0xe59c1018, 0xe0211003, 0xe0811281,
        0xe58c1018, 0xe59c101c, 0xe2811001, 0xe58c101c,
        # The next word: this board's own numbers and its keys. Board one starts it.
        0xe59c3014, 0xe2533001, 0x412fff1e, 0xe58c3014, 0xe59c3010, 0xe0233683,
        0xe02338a3, 0xe0233283, 0xe58c3010, 0xe1dc10b0, 0xe0233001, 0xe1c232ba,
        0xe1d232b8, 0xe3130004, 0x03833080, 0x01c232b8, 0xe12fff1e,
        # Constants.
        0x09850880, 0x0b070a02, 0x08083f41, 0x0b041177, 0x0080fe00, 0x00006003,
        0xb6400004,
    ])


def gba(words):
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
    if path.suffix in (".gb", ".gbc"):
        path.write_bytes(gb_probe(path.suffix == ".gbc", "--fast" in sys.argv[2:]))
    else:
        path.write_bytes(heavy() if "--heavy" in sys.argv[2:] else cartridge())

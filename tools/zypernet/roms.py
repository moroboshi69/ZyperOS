#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Build original controller probes. Run with an output directory.

NES and SNES read both pads once per frame into RETRO_MEMORY_SYSTEM_RAM.
Little-endian words at 0x10 and 0x12 hold P1 and P2. Byte 0x14 counts reads.
SNES bits follow libretro IDs. NES bits 0..7 are A B Select Start U D L R.
Hold P1 Select and P2 Start for several frames and expect 04 00 08 00.
"""
from pathlib import Path
import runpy
import struct
import sys


def probe(snes):
    # Both CPUs start in 8-bit mode. Disable interrupts and clear the results.
    code = bytes.fromhex("78 D8 A9 00 85 10 85 11 85 12 85 13 85 14 85 15 85 16")
    loop = (0x8000 if snes else 0xC000) + len(code)
    # SNES HVBJOY: wait for visible lines, then vblank. Reading PPUSTATUS
    # clears the NES vblank latch, so its next wait needs only the rising edge.
    code += bytes.fromhex("AD 12 42 30 FB AD 12 42 10 FB" if snes else "2C 02 20 10 FB")
    code += bytes.fromhex("A9 01 8D 16 40 A9 00 8D 16 40")  # latch both pads
    for addr in range(0x10, 0x12 if snes else 0x11):
        # Read D0 of $4016 and $4017 into carry, then rotate into each result.
        code += bytes.fromhex(f"A2 08 AD 16 40 4A 66 {addr:02X} AD 17 40 4A 66 {addr+2:02X} CA D0 F1")
    if snes:  # only twelve buttons
        code += bytes.fromhex("A5 11 29 0F 85 11 A5 13 29 0F 85 13")
    # Accumulate every input. A missed frame stays visible after release.
    code += bytes.fromhex("18 A5 10 65 15 85 15 18 A5 12 65 16 85 16")
    return code + bytes.fromhex("E6 14 4C") + struct.pack("<H", loop)


def nes():
    prg = bytearray(0x4000)  # NROM-128
    code = probe(False)
    prg[:len(code)] = code
    struct.pack_into("<3H", prg, 0x3FFA, *([0xC000] * 3))
    return b"NES\x1a\x01\x01" + bytes(10) + prg + bytes(0x2000)


def snes():
    rom = bytearray(0x40000)  # 256 KiB LoROM for Snes9x 2010
    code = probe(True)
    rom[:len(code)] = code
    rom[0x7FC0:0x7FD5] = b"ZYPERNET PADS".ljust(21)
    rom[0x7FD5:0x7FDC] = bytes.fromhex("20 00 08 00 01 00 00")
    struct.pack_into("<H", rom, 0x7FFC, 0x8000)
    checksum = (sum(rom) + 510) & 0xFFFF  # checksum and complement sum to 510 in bytes
    struct.pack_into("<HH", rom, 0x7FDC, checksum ^ 0xFFFF, checksum)
    return rom


def n64():
    # Two 32-bit PIF replies in native word order at 0x10 and 0x14.
    return runpy.run_path(str(Path(__file__).parent / "n64/rom.py"))["cartridge"]()


if __name__ == "__main__":
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    (out / "pads.nes").write_bytes(nes())
    (out / "pads.sfc").write_bytes(snes())
    (out / "pads.z64").write_bytes(n64())

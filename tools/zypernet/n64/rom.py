#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Original N64 controller probe. Direct VI framebuffer, no game or firmware."""
from pathlib import Path
import runpy
import struct


def cartridge():
    # Reuse the project's MIPS assembler, reset stub and 320x240 VI setup.
    g = runpy.run_path(str(Path(__file__).resolve().parents[2] / 'n64-drawtest.py'))
    setup = g['MAIN'].split('    li s2,')[0]
    wait = g['MAIN'][g['MAIN'].index('low:'):]
    loop = """
    li s2, 0xa4800000           # SI registers
    li s3, 0x1fc007c0           # PIF RAM
    li s4, 0xa0007000           # two aligned controller read commands
    li s5, 0xa0000000           # probe results
    li s7, 0xa0100000           # first framebuffer
    addiu s0, zero, 0
frame:
    li t0, 1
    sw t0, 60(s4)
    li t0, 0x7000
    sw t0, 0(s2)
    sw s3, 16(s2)              # DRAM to PIF
sending:
    lw t1, 24(s2)
    andi t1, t1, 3
    bne t1, zero, sending
    nop
    sw t0, 0(s2)
    sw s3, 4(s2)               # PIF to DRAM
reading:
    lw t1, 24(s2)
    andi t1, t1, 3
    bne t1, zero, reading
    nop
    lw t0, 4(s4)
    lw t1, 12(s4)
    sw t0, 16(s5)              # P1: buttons, signed x/y
    sw t1, 20(s5)              # P2
    lw t2, 24(s5)
    addu t2, t2, t0
    addu t2, t2, t1
    sw t2, 24(s5)              # running sum detects a missing sample
    andi s6, s0, 1
    sw t0, 0x5000(s7)
    sw t1, 0x5004(s7)
"""
    boot = g['assemble'](g['BOOT'], 0xa4000040)
    code = g['assemble'](setup + loop + wait.replace('sw s0, 0(s5)', 'sw s0, 28(s5)'), 0x80000400)
    rom = bytearray(1 << 20)
    struct.pack_into('>4I', rom, 0, 0x80371240, 15, 0x80000400, 0x1444)
    rom[0x20:0x34] = b'ZYPER PAD TEST'.ljust(20)
    rom[0x3b:0x40] = b'NZPE\0'
    rom[0x40:0x40+len(boot)] = boot
    rom[0x1000:0x1000+len(code)] = code
    struct.pack_into('>5I', rom, 0x7c00, 0xff010401, 0, 0xff010401, 0, 0xfe000000)
    return rom

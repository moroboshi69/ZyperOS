#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The programs make check-state-picture plays (tools/state-picture.c): one
small picture that scrolls, written for each console here, so the check needs
no game. scene.* turn the display off for 128 frames of each 256.

    python3 tools/state-picture-roms.py DIR
"""
import importlib.util
import struct
import sys
from pathlib import Path


# The header's logo, which mGBA and Gambatte look for, from the Link Cable's
# test cartridge
_at = importlib.util.spec_from_file_location("gblink_rom", Path(__file__).with_name("gblink-rom.py"))
_link = importlib.util.module_from_spec(_at)
_at.loader.exec_module(_link)
LOGO = _link.LOGO


def h(s):
    return bytes.fromhex(s.replace(" ", ""))


class Z80:
    """Enough of an assembler for a program with labels"""

    def __init__(self):
        self.b, self.labels, self.uses = bytearray(), {}, []

    def x(self, s):
        self.b += h(s)

    def label(self, n):
        self.labels[n] = len(self.b)

    def jp(self, op, n):
        self.x(op)
        self.uses.append((len(self.b), n))
        self.x("0000")

    def reg(self, r, v):
        self.x("3E%02X D3BF 3E%02X D3BF" % (v, 0x80 | r))

    def addr(self, w):
        self.x("3E%02X D3BF 3E%02X D3BF" % (w & 255, w >> 8))

    def rom(self, region):
        for p, n in self.uses:
            self.b[p:p + 2] = struct.pack("<H", self.labels[n])
        r = bytearray(0x8000)
        assert len(self.b) < 0x7FF0
        r[:len(self.b)] = self.b
        r[0x7FF0:0x7FF8] = b"TMR SEGA"
        r[0x7FFA:0x7FFC] = struct.pack("<H", sum(r[:0x7FF0]) & 0xffff)
        r[0x7FFF] = region << 4 | 0xC
        return bytes(r)


def mode4(region, tall=False):
    """Game Gear, Master System and Mark III: Mode 4, 192 lines or 224"""
    a = Z80()
    m0, m1 = (6, 0x90) if tall else (4, 0x80)
    a.x("F3 ED56 31F0DF 2100C0 1101C0 01FF1E 3600 EDB0")
    for r, v in ((0, m0), (1, m1), (2, 0xFF), (5, 0xFF), (6, 0xFB), (7, 3), (8, 0), (9, 0), (10, 0xFF)):
        a.reg(r, v)
    a.addr(0xC000)                       # the colours, for both chips
    for i in range(32):
        a.x("3E%02X D3BE 3E%02X D3BE" % ((i * 5 & 15) | ((i * 3 + 4 & 15) << 4), i * 7 + 2 & 15))
    a.addr(0x4000)                       # 16 tiles
    for n, mix in (("t", "79 07 A9"), ("u", "79 0F 0F A9")):
        a.x("0E00")
        a.label(n)
        a.x(mix + "D3BE 0C 79 FE00")
        a.jp("C2", n)
    a.addr(0x7700 if tall else 0x7800)   # the name table
    a.x("118003" if tall else "110003")
    a.label("n")
    a.x("7B 0F 0F AB E60F D3BE AF D3BE 1B 7A B3")
    a.jp("C2", "n")
    a.addr(0x7F00)                       # no sprites
    a.x("3ED0 D3BE")
    a.reg(1, m1 | 0x40)
    a.label("loop")
    a.x("DBBF E680")
    a.jp("CA", "loop")
    a.x("2100C0 34 3A00C0 D3BF 3E88 D3BF")   # a frame: scroll
    if tall:                             # Mode 4 left and entered, one frame in 64: the core takes
        a.x("3A00C0 E63F")               # 224 lines only when they are set after the first frame
        a.jp("C2", "s")
        a.reg(0, 0)
        a.reg(0, m0)
        a.label("s")
    else:                                # the display off in frames 128 to 255
        a.x("3A00C0 07 E601 0F 0F EE40 F680 D3BF 3E81 D3BF")
    a.jp("C3", "loop")
    return a.rom(region)


def graphics2():
    """SG-1000, and a Master System in the older chip's mode"""
    a = Z80()
    a.x("F3 ED56 31F0C3 2100C0 1101C0 01FF02 3600 EDB0")
    for r, v in ((0, 2), (1, 0x80), (2, 0x0E), (3, 0xFF), (4, 3), (5, 0x36), (6, 7), (7, 1)):
        a.reg(r, v)
    for n, at in (("p", 0x4000), ("c", 0x6000)):
        a.addr(at)
        a.x("110018")
        a.label(n)
        a.x("7B 07 AA AB D3BE 1B 7A B3")
        a.jp("C2", n)
    a.addr(0x7800)
    a.x("110003")
    a.label("n")
    a.x("7B D3BE 1B 7A B3")
    a.jp("C2", "n")
    a.addr(0x5B00)
    a.x("3ED0 D3BE")
    a.reg(1, 0xC0)
    a.label("loop")
    a.x("DBBF E680")
    a.jp("CA", "loop")
    a.x("2100C0 34")
    a.addr(0x7884)
    a.x("3A00C0 D3BE")
    a.addr(0x4010)
    a.x("3A00C0 D3BE")
    a.jp("C3", "loop")
    return a.rom(4)


class M68k:
    """The 68000's: words with labels, its branches a byte or a word"""

    def __init__(self):
        self.b, self.labels, self.uses = bytearray(), {}, []

    def x(self, s):
        self.b += h(s)

    def label(self, n):
        self.labels[n] = len(self.b)

    def branch(self, op, n, wide=False):
        self.x(op + ("0000" if wide else "00"))
        self.uses.append((len(self.b) - (2 if wide else 1), n, wide))

    def done(self):
        for p, n, wide in self.uses:
            w = 2 if wide else 1
            self.b[p:p + w] = (self.labels[n] - (p if wide else p + 1)).to_bytes(w, "big", signed=True)
        return bytes(self.b)


def cart(name, code):
    r = bytearray(0x20000)
    r[0:8] = struct.pack(">II", 0x00FFFE00, 0x200)
    for v in range(8, 0x100, 4):
        r[v:v + 4] = struct.pack(">I", 0x1F0)
    r[0x100:0x1F0] = b" " * 0xF0
    r[0x100:0x110] = name
    r[0x120:0x12D] = b"STATE PICTURE"
    r[0x180:0x18E] = b"GM 00000000-00"
    r[0x1A0:0x1B0] = struct.pack(">IIII", 0, len(r) - 1, 0xFF0000, 0xFFFFFF)
    r[0x1F0:0x1F3] = b"JUE"
    r[0x200:0x200 + len(code)] = code
    r[0x18E:0x190] = struct.pack(">H", sum(struct.unpack(">%dH" % ((len(r) - 0x200) // 2), r[0x200:])) & 0xffff)
    return bytes(r)


def mars():
    """32X: its bitmap, drawn by the 68000 from its own memory (the cartridge
    moves as the 32X is turned on), the SH-2s held in reset. A frame writes
    the hidden buffer's line table one line on and shows it"""
    a = M68k()
    a.x("1039 00A10001 0200 000F 670A 23FC 53454741 00A14000 49F9 00C00004")
    a.x("38BC 8004 38BC 8144 38BC 8230 38BC 8407 38BC 8700 38BC 8B00 38BC 8C81 38BC 8D3F 38BC 8F02 38BC 9001")
    a.x("4BF9 00A15100 3ABC 0001 7E00")
    a.x("47F9 00A15200 7000")            # the colours
    a.label("c")
    a.x("3200 C2FC 0427 36C1 5240 0C40 0100")
    a.branch("66", "c")
    a.x("7A01")                          # both buffers: 256 lines and their table
    a.label("buffer")
    a.x("45F9 00840200 303C 9FFF")
    a.label("p")
    a.x("3400 C4FC 0153 34C2")
    a.branch("51C8", "p", True)
    a.branch("6100", "table", True)
    a.x("3B45 008A")
    a.branch("51CD", "buffer", True)
    a.x("3B7C 0001 0080 7C00")
    a.label("loop")
    a.x("3214 0801 0003")
    a.branch("67", "loop")
    a.x("5247")
    a.branch("6100", "table", True)
    a.x("0A46 0001 3B46 008A")
    a.label("w")
    a.x("3214 0801 0003")
    a.branch("66", "w")
    a.branch("60", "loop")
    a.label("table")
    a.x("45F9 00840000 7000")
    a.label("t")
    a.x("3400 D447 C47C 00FF C4FC 00A0 0642 0100 34C2 5240 0C40 0100")
    a.branch("66", "t")
    a.x("4E75")
    # What runs from the cartridge: 1 KB copied to $FF0000, and there
    return cart(b"SEGA 32X        ", h("46FC2700 41FA 0018 43F9 00FF0000 303C 00FF 22D8 51C8 FFFC"
                                       "4EF9 00FF0000") + a.done())


PICO8 = b"""pico-8 cartridge // http://www.pico-8.com
version 41
__lua__
t=0
function _update60() t+=1 end
function _draw()
 for y=0,127 do line(0,y,127,y,(y*5+t)%16) end
 for x=0,127 do pset(x,(x*3+t)%128,x%16) end
end
"""


def genesis():
    code = h("46FC2700 7E00 1039 00A10001 0200 000F 670A 23FC 53454741 00A14000"
             "49F9 00C00004 47F9 00C00000"
             "38BC 8004 38BC 8144 38BC 8230 38BC 8407 38BC 8700 38BC 8B00 38BC 8C81 38BC 8D3F 38BC 8F02 38BC 9001"
             "28BC C0000000 703F 3200 C2FC 0235 C27C 0EEE 3681 51C8 FFF2"
             "28BC 40000000 303C 0FFF 3200 C2FC 4E6D 3681 51C8 FFF6"
             "28BC 40000003 303C 07FF 3200 C27C 00FF 3681 51C8 FFF6"
             "3214 0801 0003 67F8 5247 28BC 7C000003 3687 3214 0801 0003 66F8 60E4")
    return cart(b"SEGA MEGA DRIVE ", code)


def gameboy():
    code = h("F3 F044 FE90 20FA AF E040"
             "210080 7D 07 AC 22 7C FE88 20F7"
             "210098 7D AC 22 7C FE9C 20F8"
             "3EE4 E047 3E91 E040"
             "F044 FE90 20FA F043 3C E043 F044 FE90 28FA 18ED")
    r = bytearray(0x8000)
    r[0x100:0x104] = h("00 C35001")
    r[0x104:0x134] = LOGO
    r[0x134:0x13D] = b"STATE PIC"
    r[0x150:0x150 + len(code)] = code
    r[0x14D] = -sum(r[0x134:0x14D]) - 25 & 255
    r[0x14E:0x150] = struct.pack(">H", sum(r) & 0xffff)
    return bytes(r)


def nes():
    code = h("78 D8 A2FF 9A A900 8D0020 8D0120 8510 2C0220 10FB 2C0220 10FB"
             "A93F 8D0620 A900 8D0620 A200 8A 0A 0A 6911 293F 8D0720 E8 E020 D0F1"
             "A920 8D0620 A900 8D0620 A008 A200 8A 8D0720 E8 D0F9 88 D0F6 A90A 8D0120")
    loop = 0xC000 + len(code)
    code += h("2C0220 10FB E610 A510 8D0520 A900 8D0520 8D0020 4C") + struct.pack("<H", loop)
    prg = bytearray(0x4000)
    prg[:len(code)] = code
    prg[0x3FFA:0x4000] = struct.pack("<3H", 0xC000, 0xC000, 0xC000)
    chars = bytes((i * 37 ^ i >> 3) & 255 for i in range(0x2000))
    return b"NES\x1a\x01\x01\x01" + bytes(9) + bytes(prg) + chars


def snes():
    code = h("78 D8 6410 A98F 8D0021 9C0521 A904 8D0721 9C0B21 A980 8D1521"
             "9C2121 A200 8A 495A 8D2221 E8 D0F7"
             "9C1621 9C1721 A004 A200 8A 8D1821 4A 8D1921 E8 D0F5 88 D0F2"
             "A004 A200 8A 8D1821 9C1921 E8 D0F6 88 D0F3"
             "A901 8D2C21 A90F 8D0021")
    loop = 0x8000 + len(code)
    code += h("AD1242 10FB E610 A510 8D0D21 9C0D21 9C0E21 9C0E21 AD1242 30FB 4C") + struct.pack("<H", loop)
    r = bytearray(0x40000)               # Snes9x 2010 refuses a smaller one
    r[:len(code)] = code
    r[0x7FC0:0x7FD5] = b"STATE PICTURE".ljust(21)
    r[0x7FD5:0x7FDC] = h("20 00 08 00 01 00 00")
    r[0x7FFC:0x7FFE] = struct.pack("<H", 0x8000)
    r[0x7FDC:0x7FE0] = h("FFFF0000")
    s = sum(r) & 0xffff
    r[0x7FDC:0x7FE0] = struct.pack("<HH", s ^ 0xffff, s)
    return bytes(r)


def pcengine():
    code = h("78 D4 D8 A2FF 9A A9FF 5301 A9F8 5302 A905 8D0214 6410"
             "9C0004 9C0204 9C0304 A200 8A 8D0404 9C0504 E8 D0F6"
             "0309 1300 2300 0307 1300 2300 0308 1300 2300 030A 1302 2302 030B 131F 2304"
             "030C 1302 230F 030D 13EF 2300 030E 1303 2300"
             "0300 1300 2300 0302 A004 A200 8A 293F 8D0200 A901 8D0300 E8 D0F2 88 D0EF"
             "0300 1300 2310 0302 A004 A200 8A 8D0200 4A 8D0300 E8 D0F5 88 D0F2"
             "0305 1388 2300")
    loop = 0xE000 + len(code)
    code += h("AD0000 2920 F0F9 E610 0307 A510 8D0200 2300 4C") + struct.pack("<H", loop)
    r = bytearray(b"\xff" * 0x20000)
    r[:len(code)] = code
    r[0x1FF6:0x2000] = struct.pack("<5H", 0xE000, 0xE000, 0xE000, 0xE000, 0xE000)
    return bytes(r)


def gba():
    """512 pixels a frame, all inside VBlank. With 1024 the program writes the
    line mGBA is drawing, and 55 of the 300 pictures after a load were not the
    same: the one looked at by a single pixel, on that line"""
    code = [0xE3A00301, 0xE3A01B01, 0xE3811003, 0xE1C010B0, 0xE3A02406, 0xE3A03000,
            0xE1D040B6, 0xE35400A0, 0x1AFFFFFC, 0xE2833001, 0xE3A05000,
            0xE0856003, 0xE1A07085, 0xE18260B7, 0xE2855001, 0xE3550C02, 0x1AFFFFF9,
            0xE1D040B6, 0xE35400A0, 0x0AFFFFFC]
    code.append(0xEA000000 | (6 - len(code) - 2 & 0xFFFFFF))
    r = bytearray(0x4000)
    r[0:4] = struct.pack("<I", 0xEA00002E)
    r[0xA0:0xA9] = b"STATE PIC"
    r[0xAC:0xB0] = b"ZSPE"
    r[0xB2] = 0x96
    r[0xBD] = -sum(r[0xA0:0xBD]) - 0x19 & 255
    r[0xC0:0xC0 + 4 * len(code)] = struct.pack("<%dI" % len(code), *code)
    return bytes(r)


out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
for name, data in (("scene.gg", mode4(6)), ("scene.sms", mode4(4)), ("tall.sms", mode4(4, True)),
                   ("old.sms", graphics2()), ("old.sg", graphics2()), ("scroll.md", genesis()),
                   ("scroll.gb", gameboy()), ("scroll.nes", nes()), ("scroll.sfc", snes()),
                   ("scroll.pce", pcengine()), ("scroll.gba", gba()),
                   ("scroll.32x", mars()), ("scroll.p8", PICO8)):
    (out / name).write_bytes(data)

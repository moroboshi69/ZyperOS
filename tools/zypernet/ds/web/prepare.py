#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""DSperate for a radio that stands still, and as a portable core for one Web
Worker. Apply only to the pinned source: prepare.py SRC, or --radio SRC for
the handheld's core, which needs no more than the first part."""
from pathlib import Path
import re
import sys


def replace(s, old, new):
    if s.count(old) != 1:
        raise RuntimeError('Unexpected DSperate source near ' + old[:48])
    return s.replace(old, new)


def section(s, start, end, value):
    left = s.index(start)
    return s[:left] + value + s[s.index(end, left):]


def radio(src):
    """The DS can stop in the middle of a slice, right after the event of its
    Wi-Fi timer that needs the other console, and says where its radio is.
    No new lines in a header and nothing in the loop that the ARM64 JIT runs:
    GCC finds the handheld's committed profile by both."""
    core = src / 'src/core'
    f = core / 'sched/scheduler.h'
    decl = '  u64 run_until_or_frame(u64 until);'
    f.write_text(replace(f.read_text(), decl, decl +
                         ' bool yield_for_radio = false; void stop_for_radio() { yield_for_radio = true; sl_.until = 0; }'))
    f = core / 'sched/scheduler.cpp'
    f.write_text(replace(f.read_text(), 'while (!done(until, until_frame)) {',
                         'while (!done(until, until_frame) && !yield_for_radio) {'))
    f = core / 'io/wifi.h'
    decl = '  bool mp_active() const { return is_mp_ || is_mp_client_; }'
    # listens() is the test of check_rx() before it looks for a frame
    f.write_text(replace(f.read_text(), decl, decl +
                         ' u64 clock() const { return us_timestamp_; } bool is_client() const { return is_mp_client_; }'
                         ' bool listens() const { return !(reg(W_PowerState) & 0x0200) && (reg(W_RXCnt) & 0x8000) &&'
                         ' reg(W_RXBufBegin) != reg(W_RXBufEnd); }'))
    # Linked consoles bring their frames together by writing VCOUNT: the next
    # line gets that number. GBATEK allows 202 to 212, in those lines only; no
    # other event is at one of them. Without it the other console's frame stays
    # where it was, and it may arm its answer too late for every command.
    f = core / 'gpu/gpu.h'
    decl = '  u16 line() const { return line_; }'
    f.write_text(replace(f.read_text(), decl, decl +
                         ' void write_line(u16 to) { if (to >= 202 && to <= 212 && line_ >= 202 && line_ <= 212)'
                         ' step_ = static_cast<u16>(SCANLINES_PER_FRAME + to - line_); } u16 step_ = 1;'))
    f = core / 'gpu/gpu.cpp'
    s = replace(f.read_text(), 'line_ = static_cast<u16>((line_ + 1) % SCANLINES_PER_FRAME);',
                'line_ = static_cast<u16>((line_ + step_) % SCANLINES_PER_FRAME); step_ = 1;')
    f.write_text(replace(s, '  line_ = 0; hblank_done_ = false;\n', '  line_ = 0; step_ = 1; hblank_done_ = false;\n'))
    f = core / 'io/io.cpp'
    decl = '  case 0x2: dispstat[ci(cpu)] = '
    f.write_text(replace(f.read_text(), decl, '  case 0x3: nds_.gpu.write_line(value); return; ' + decl.lstrip()))


def browser(src):
    core = src / 'src/core'
    # Emscripten's <limits.h> has a PAGE_SIZE macro. Rename the internal
    # DS page size, never the host's system header or its value.
    for path in ('mem/page_table.h', 'mem/page_table.cpp', 'mem/bus.cpp', 'mem/bus.h',
                 'mem/fastmem.h', 'mem/fastmem.cpp', 'dma/dma.cpp'):
        f = core / path
        f.write_text(re.sub(r'\bPAGE_SIZE\b', 'DS_PAGE_SIZE', f.read_text()))
    # No DSi or cheat database. These two Linux assembler blobs are not
    # used by the virtual DS and should never be part of the browser build.
    f = core / 'CMakeLists.txt'
    f.write_text(replace(replace(f.read_text(), '  cheat/analog_db.cpp\n', ''), '  io/dsi_font.cpp\n', ''))
    f = core / 'cart/rom_source.h'
    f.write_text(replace(f.read_text(), '  static std::unique_ptr<RomSource> from_memory', '''  // The browser host holds these bytes through destruction of the console.
  static std::unique_ptr<RomSource> from_browser(const u8* bytes, u32 n) {
    std::unique_ptr<RomSource> s(new RomSource);
    s->data_ = bytes;
    s->size_ = n;
    s->finish();
    return s;
  }
  static std::unique_ptr<RomSource> from_memory'''))
    f = core / 'gpu/line_worker.h'
    # Existing calls still perform every job in the original order.
    s = replace(f.read_text(), '    thread_ = std::thread([this] { loop(); });', '')
    s = section(s, '  void dispatch() {', 'private:', '''  void dispatch() { fn_(arg_); }
  void wait(int = 7) {}

''')
    f.write_text(s)


if __name__ == '__main__':
    source = Path(sys.argv[-1])
    radio(source)
    if sys.argv[1] != '--radio':
        browser(source)

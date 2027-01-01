#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Portable DS core for one Web Worker. Apply only to the pinned source."""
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


def prepare(src):
    core = src / 'src/core'
    # The Wi-Fi timer sends the CMD after the preamble. Yield in the
    # interpreter loop immediately after the event, before the DS timer
    # can enter the reply window. Browsers cannot block on a socket.
    f = core / 'sched/scheduler.h'
    decl = '  u64 run_until_or_frame(u64 until);'
    f.write_text(replace(f.read_text(), decl, decl + '\n  bool yield_for_reply = false;'))
    f = core / 'sched/scheduler.cpp'
    f.write_text(replace(f.read_text(), 'while (!done(until, until_frame)) {',
                         'while (!done(until, until_frame) && !yield_for_reply) {'))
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
    prepare(Path(sys.argv[1]))

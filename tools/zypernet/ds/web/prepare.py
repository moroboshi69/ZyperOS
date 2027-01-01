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


def radio(path, dst):
    # Keep the native adapter's packet validation, queues and DS slot
    # semantics. A JS callback replaces sendmsg. No browser thread waits
    # for a packet that only the JavaScript event loop can deliver.
    s = path.read_text()
    s = section(s, '// The DS sees', '#pragma once', '// Web Worker radio adapter.\n')
    s = section(s, '#include <fcntl.h>', 'namespace ds::net', '')
    s = section(s, '  int fd_', '  int send(', '''  u8 player_ = 1, commander_ = Room;
  u16 peers_ = 0;
  bool powered_ = false;

''')
    s = replace(s, 'fd_ < 0 || failed_ || ', '')
    s = section(s, '    iovec iov', '  void accept(', '''    u8 packet[2064];
    std::memcpy(packet, header, sizeof header);
    if (len) std::memcpy(packet + 16, data, len);
    browser_send(packet, len + 16);
    return len;
  }

public:
''')
    i = s.index('  void accept(')
    j = s.index('  // Only synchronous', i)
    receive = s[i:j].replace('void accept(', 'bool accept(').replace('return;', 'return false;')
    receive = replace(receive, 'from >= 16', 'from >= 2')
    receive = replace(receive, 'else peers_ &= ~(1u << from);\n      return false;', 'else peers_ &= ~(1u << from);\n      return true;')
    receive = replace(receive, '    peers_ |= 1u << from;\n  }', '    peers_ |= 1u << from;\n    return true;\n  }')
    s = s[:i] + receive + '  bool wait() { return false; }\n\n' + s[s.index('  int host(', j):]
    s = replace(s, 'failed_ || (commander_', '(commander_')
    s = section(s, 'public:\n  bool attach(', '  void begin()', '')
    s = section(s, '  void pump() {', '  bool powered()', '  void pump() {}\n')
    dst.write_text(s)


if __name__ == '__main__':
    prepare(Path(sys.argv[1]))
    radio(Path(sys.argv[2]), Path(sys.argv[3]))

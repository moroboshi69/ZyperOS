#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check N64 local multiplayer at the cartridge using the ARM64 Diatom probe.
Run with the probe executable and the directory of pinned cores as arguments.
Both paths use a synthetic cartridge and a private resident. No LAN or display.
"""
import mmap
import os
from pathlib import Path
import re
import runpy
import socket
import struct
import subprocess
import sys
import tempfile
import time

root = Path(__file__).resolve().parents[2]
probe, cores = (Path(arg).resolve() for arg in sys.argv[1:])
core = cores / 'parallel_n64_libretro.so'
options = re.findall(r'X\("([^"]+)", "([^"]+)"\)', (root / 'src/zypernet/n64.h').read_text())
pads = runpy.run_path(str(root / 'tools/zypernet/roms.py'))['n64']()


def play(tmp, usb, temporary=False):
    game, share, desk = tmp / 'pads.z64', tmp / 'guest', tmp / 'display'
    game.write_bytes(pads)
    address = str(tmp / 'resident')
    # P1 holds A, Z and stick up. USB P2 has independent B, Z, C-up and stick right.
    script = '8:b+l2+ly=-32767' + ('+u.b+u.l2+u.lx=32767+u.ry=-32767' if usb else '')
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', SDL_RENDER_DRIVER='software',
               DIATOM_GUEST_SHARE=str(share), DIATOM_DESKFB=str(desk), DIATOM_INPUT_SCRIPT=script)
    log = tmp / 'log'
    with log.open('w') as output:
        p = subprocess.Popen([probe, '--socket', address, '--save', tmp, '--system', tmp],
                             stdout=output, stderr=output, env=env)
    try:
        with socket.socket(socket.AF_UNIX) as client:
            end = time.monotonic() + 15
            while not os.path.exists(address):
                assert p.poll() is None and time.monotonic() < end
                time.sleep(0.02)
            client.settimeout(10)
            client.connect(address)
            lines = client.makefile()

            def send(message):
                client.sendall((message + '\n').encode())

            def expect(prefix):
                deadline = time.monotonic() + 15
                while time.monotonic() < deadline:
                    line = lines.readline()
                    if line.startswith(prefix):
                        return
                    assert line and not line.startswith('EXIT'), (prefix, line)
                raise TimeoutError(prefix)

            expect('READY')
            if not temporary:
                for key, value in options:
                    send(f'SETOPT\tkey={key}\tvalue={value}')
            # The launcher also starts a fresh N64 game from Details.
            # Diatom must provide the software image without any SETOPT.
            flags = f'\ttemporary=1\tsaves={tmp}' if temporary else ''
            send(f'RUN\tcore={core}\trom={game}\tusbpad={2 if usb else 1}{flags}')
            expect('RUNNING')
            if usb:
                send('USB2')
                expect('USB2\ton=1')
            else:
                send('SETGUEST\tid=0123456789abcdef\ton=1\tbuttons=0xFDFB\tplayers=2')
                expect('GUEST\tid=0123456789abcdef\ton=1\tbuttons=0xFDFB\tplayers=2')
            # Wait for actual pictures, independent of host scheduling.
            path = desk if usb else share
            with path.open('r+b') as f, mmap.mmap(f.fileno(), 0) as m:
                # The panel's frame count, or the share's (gameshare.h)
                offset = 28
                start = struct.unpack_from('<I', m, offset)[0]
                if not usb:
                    assert not struct.unpack_from('<I', m, 132)[0] & 1, 'software picture unavailable'
                    # The browser holds A+B+Z, C up/right and stick left.
                    struct.pack_into('<II', m, 104, 4, 0x9103)
                    struct.pack_into('<hh', m, 120, -32767, 0)
                end = time.monotonic() + 20
                while struct.unpack_from('<I', m, offset)[0] < start + 80:
                    assert p.poll() is None and time.monotonic() < end
                    if not usb:
                        beat = struct.unpack_from('<I', m, 40)[0]
                        struct.pack_into('<I', m, 40, beat + 1)
                    time.sleep(0.03)
            send('STOP')
            expect('EXIT\treason=user')
            send('QUIT')
            assert p.wait(timeout=10) == 0
        ram = next([int(n) for n in line.split()[1:]] for line in log.read_text().splitlines()
                   if line.startswith('PROBE '))
        assert ram == [0x0050, 0xa000] + ([0x5000, 0x6008] if usb else [0xb000, 0xe009]), ram
        print('N64 local', 'temporary' if temporary else 'live', 'USB' if usb else 'browser share', 'ok', ram)
    except BaseException:
        print(log.read_text(errors='replace')[-1200:], file=sys.stderr)
        raise
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()


for mode in (True, False):
    with tempfile.TemporaryDirectory(prefix='n64-local-') as scratch:
        play(Path(scratch), mode)
with tempfile.TemporaryDirectory(prefix='n64-fresh-') as scratch:
    play(Path(scratch), False, temporary=True)

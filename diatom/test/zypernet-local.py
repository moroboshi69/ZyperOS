#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the local two-console core via the real resident protocol, without a device."""
import mmap
import os
from pathlib import Path
import runpy
import socket
import struct
import subprocess as sp
import sys
import tempfile
import time
import zipfile

binary, cores = (Path(arg).resolve() for arg in sys.argv[1:])
library = cores / 'mgba_zypernet_libretro.so'
fixtures = Path(__file__).resolve().parents[2] / 'tools' / 'zypernet'
games = runpy.run_path(str(fixtures / 'gba/rom.py'))


def number(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def wait_for(test):
    end = time.monotonic() + 5
    while not test():
        if time.monotonic() >= end:
            raise AssertionError('timeout waiting for local session')
        time.sleep(.01)


def run(tmp, system, usb):
    home = Path(tmp)
    save, scratch, sock, fb, share = (home / p for p in ('saves', 'scratch', 'sock', 'panel', 'guest'))
    save.mkdir()
    scratch.mkdir(mode=0o700)
    (save / 'local.srm').write_bytes(b'original')
    gba = system == 'gba'
    cart = games['cartridge']() if gba else games['gb_probe'](system == 'gbc', False)
    rom = home / 'local.zip'
    with zipfile.ZipFile(rom, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('folder/test.' + system, cart)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', SDL_RENDER_DRIVER='software',
               DIATOM_GUEST_SHARE=str(share), DIATOM_DESKFB=str(fb), DIATOM_SURFACE='640x480',
               DIATOM_INPUT_SCRIPT='8:a+u.b' if usb else '8:a')
    with (home / 'log').open('w') as log:
        p = sp.Popen([binary, '--socket', sock, '--save', save, '--system', save],
                     env=env, stdout=log, stderr=sp.STDOUT, stdin=sp.DEVNULL)
        try:
            with socket.socket(socket.AF_UNIX) as client:
                wait_for(sock.exists)
                client.settimeout(6)
                client.connect(str(sock))
                with client.makefile('rb') as pipe:
                    def ask(line, expected):
                        if line:
                            client.sendall((line + '\n').encode())
                        while True:
                            reply = pipe.readline().decode().strip()
                            assert reply, (line, expected)
                            if reply.startswith(expected):
                                return reply
                            assert not reply.startswith('ERROR'), (line, reply)

                    assert 'temporary=1' in ask('', 'READY')
                    launch = f'RUN\tcore={library}\trom={rom}\ttemporary=1\tpaused=1'
                    ask(launch, 'ERROR\tcode=temporary')
                    # The picture under the launcher's menu goes in the game's own folder or nowhere
                    for elsewhere in (save / 'pause.bmp', scratch / '../pause.bmp', f'{scratch}-not/pause.bmp'):
                        ask(launch + f'\tsaves={scratch}\tpreview={elsewhere}', 'ERROR\tcode=temporary')
                    ask(launch + f'\tsaves={scratch}\tpreview={scratch}/pause.bmp', 'RUNNING')
                    ask('PAUSE', f'PREVIEW\tpath={scratch}/pause.bmp')
                    ask('', 'PAUSED')
                    ask(f'SAVE\tpath={save}/manual', 'ERROR\tcode=temporary')
                    if usb:
                        ask('SETUSB2\ton=1', 'USB2\ton=1')
                    else:
                        mask = '0x0DFD' if gba else '0x01FD'
                        ask('SETGUEST\tid=0123456789abcdef\ton=1\tbuttons=' + mask + '\tplayers=2',
                            'GUEST\tid=0123456789abcdef\ton=1\tbuttons=' + mask)
                        # A guest that looks and listens, and holds B from the first frame
                        with share.open('r+b') as f, mmap.mmap(f.fileno(), 0) as m:
                            struct.pack_into('<II', m, 104, 6, 1)
                    before = number(fb.read_bytes(), 28)
                    ask('RESUME', 'RUNNING')
                    with fb.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as panel:
                        if usb:
                            wait_for(lambda: number(panel, 28) - before >= 18)
                            if gba:
                                # The local A button and second controller B set the red channel.
                                # Only the second board lights blue (serial ID one).
                                left, right = (number(panel, 64 + (240 * 640 + x) * 4) for x in (160, 480))
                                assert left & 255 < 16 and right & 255 > 90, (hex(left), hex(right))
                                assert 0 < left >> 16 & 255 < right >> 16 & 255, (hex(left), hex(right))
                        else:
                            with share.open('r+b') as f, mmap.mmap(f.fileno(), 0) as m:
                                def pictures():
                                    struct.pack_into('<I', m, 40, number(m, 40) + 1)
                                    return number(m, 28) >= 20
                                wait_for(pictures)
                                ask('PAUSE', 'PAUSED')
                                frame = number(m, 28)
                                slot = number(m, 24)
                                size = struct.unpack_from('<II', m, 52 + slot * 16)
                                assert size == ((240, 160) if gba else (160, 144)), size
                                assert number(m, 96) == 32768
                                assert 450 * frame < number(m, 100) < 620 * frame
                                if gba:
                                    right = number(m, 4096 + slot * 640 * 480 * 4)
                                    left = number(panel, 64 + (240 * 640 + 320) * 4)
                                    assert left & 255 < 16 and right & 255 > 90, (hex(left), hex(right))
                                    assert 0 < left >> 16 & 255 < right >> 16 & 255, (hex(left), hex(right))
                    ask('STOP', 'EXIT')
                    client.sendall(b'QUIT\n')
            assert p.wait(timeout=8) == 0
            assert list(save.iterdir()) == [save / 'local.srm'] and list(scratch.iterdir()) == [scratch / 'pause.bmp']
            assert (save / 'local.srm').read_bytes() == b'original' and not share.exists()
            print('Diatom local', system, 'USB pad' if usb else 'browser share', 'passed')
        except Exception:
            print((home / 'log').read_text()[-2000:], file=sys.stderr)
            raise
        finally:
            if p.poll() is None:
                p.kill()
            p.wait()


for system in ('gba', 'gb', 'gbc'):
    for usb in (False, True):
        with tempfile.TemporaryDirectory(prefix='dnet-') as tmp:
            run(tmp, system, usb)

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Resident MULTIPLAYER event. Optionally supply a folder of ordinary cores as argument four."""
import os
from pathlib import Path
import runpy
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

binary, plain, detector = (Path(arg).resolve() for arg in sys.argv[1:4])
sources = Path(__file__).resolve().parents[2] / 'tools/zypernet'


def test(home):
    sock, fb, private = (home / name for name in ('run.sock', 'panel', 'scratch'))
    private.mkdir(mode=0o700)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_RENDER_DRIVER='software',
               SDL_AUDIODRIVER='dummy', DIATOM_DESKFB=str(fb))
    env.pop('DIATOM_SOCKET', None)
    proc = subprocess.Popen([binary, '--socket', sock, '--system', home, '--save', home],
                            env=env, stdout=subprocess.DEVNULL)
    try:
        with socket.socket(socket.AF_UNIX) as client:
            end = time.monotonic() + 15
            while not sock.exists():
                assert proc.poll() is None and time.monotonic() < end
                time.sleep(.01)
            client.settimeout(15)
            client.connect(str(sock))
            with client.makefile('rb') as pipe:
                notices = []

                def ask(command, target):
                    if command:
                        client.sendall((command + '\n').encode())
                    while True:
                        word = pipe.readline().decode().rstrip('\n')
                        assert word, (command, target)
                        if word.split('\t', 1)[0] == target:
                            return
                        if word.startswith('MULTIPLAYER'):
                            assert word == 'MULTIPLAYER' and target in ('PAUSED', 'EXIT'), (command, word)
                            notices.append(word)
                        assert not word.startswith(('EXIT', 'ERROR')), (command, word)

                def frames():
                    with fb.open('rb') as panel:
                        return struct.unpack_from('<I', panel.read(64), 28)[0]

                def play(core, data, count, suffix='gba', temporary=False, reset=False):
                    rom = home / ('signal.' + suffix)
                    rom.write_bytes(data)
                    notices.clear()
                    extra = f'\ttemporary=1\tsaves={private}' if temporary else ''
                    ask(f'RUN\tcore={core}\trom={rom}\tpaused=1' + extra, 'RUNNING')
                    ask('PAUSE', 'PAUSED')
                    assert not notices, 'no notice while the launcher still owns the screen'
                    if data == b'R':
                        ask('RESET', 'RESETDONE')
                    for turn in range(2 if reset else 1):
                        if turn:
                            state = home / 'state'
                            ask(f'SAVE\tpath={state}', 'SAVED')
                            ask('RESET', 'RESETDONE')
                            ask(f'LOAD\tpath={state}', 'LOADED')
                        start = frames()
                        ask('RESUME', 'RUNNING')
                        end = time.monotonic() + 15
                        while frames() - start < 12:
                            assert proc.poll() is None and time.monotonic() < end
                            time.sleep(.01)
                        ask('PAUSE', 'PAUSED')
                        assert len(notices) == count, (core, data[:10], turn, notices)
                    ask('STOP', 'EXIT')
                    assert len(notices) == count

                ask('', 'READY')

                def install(src, folder, name):
                    path = home / folder / 'cores' / (name + '_libretro.so')
                    path.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(src, path)
                    return path

                mgba = install(detector, 'desktop', 'mgba')
                ds = install(detector, 'desktop', 'dsperate')
                play(mgba, b'P', 1, reset=True)  # sticky
                play(mgba, b'S', 0, reset=True)  # stale load, reset or restore
                play(mgba, b'W', 1)              # only in the first warmup frame
                play(ds, b'P', 1, 'nds')
                play(ds, b'R', 0, 'nds')  # sticky warmup event, reset before resume
                play(mgba, b'X', 0, temporary=True)
                # Standalone play has no launcher. Any poll aborts the stub.
                standalone = env.copy()
                standalone.pop('DIATOM_DESKFB')
                subprocess.run([binary, '--core', mgba, '--rom', home / 'signal.gba', '--frames', '8',
                                '--system', home, '--save', home], env=standalone, check=True, timeout=15,
                               stdout=subprocess.DEVNULL)
                play(install(detector, 'desktop', 'other'), b'X', 0)
                play(install(plain, 'plain', 'mgba'), b'P', 0)
                # An installed core at another size is a user replacement.
                replacement = install(detector, 'card', 'mgba')
                (home / 'card/.files').write_text('0' * 64 + ' 1 cores/mgba_libretro.so\n')
                play(replacement, b'X', 0)
                print('MULTIPLAYER: one notice per ordinary RUN, silent paused, stale and excluded games')
                if len(sys.argv) == 5:
                    folder = Path(sys.argv[4])
                    gba = runpy.run_path(str(sources / 'gba/rom.py'))
                    # The link fixture waits for a cable by default. Set
                    # SIOCNT's busy bit at boot without a physical cable.
                    cart = gba['cartridge']()
                    arm = cart.index(struct.pack('<I', 0xe3844003))
                    struct.pack_into('<I', cart, arm, 0xe3844083)
                    play(install(folder / mgba.name, 'real', 'mgba'), cart, 1)
                    nds = runpy.run_path(str(sources / 'ds/rom.py'))
                    # The stock probe reads A before live input. Boot its
                    # host branch directly so it issues local commands.
                    host = nds['ASSOCIATION'].copy()
                    host[host.index(0xe1d470b0)] = 0xe3a07000  # mov r7,#0
                    ordinary = install(folder / ds.name, 'real', 'dsperate')
                    play(ordinary, nds['cartridge'](host), 1, 'nds')
                    play(ordinary, nds['cartridge'](), 0, 'nds')
                    print('MULTIPLAYER: actual ordinary mGBA and DSperate signals, generic DS traffic ignored')
                client.sendall(b'QUIT\n')
        assert proc.wait(timeout=10) == 0
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()


with tempfile.TemporaryDirectory(prefix='dmp-') as root:
    test(Path(root))

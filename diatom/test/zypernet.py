#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Two headless Diatom processes and a local stand-in for the authenticated broker.
Usage: zypernet.py DIATOM STUB"""
from pathlib import Path
import os
import socket
import subprocess as sp
import sys
import tempfile
import threading

binary, stub = (Path(p).resolve() for p in sys.argv[1:3])
names = {'nes': 'FCEUmm', 'snes': 'Snes9x 2010', 'gba': 'mGBA ZyperNet', 'n64': 'ParaLLEl N64'}


def pump(src, dst):
    try:
        while chunk := src.recv(4096):
            dst.sendall(chunk)
    except ConnectionError:
        pass
    try:
        dst.shutdown(socket.SHUT_WR)
    except OSError:
        pass  # both directions ended


def run(system, mode, kind='match'):
    with tempfile.TemporaryDirectory(prefix='diatom-net-') as tmp:
        home = Path(tmp)
        logs = [home / 'p1.log', home / 'p2.log']
        original = (bytes.fromhex('80 37 12 40') + bytes(4092)) if system == 'n64' else b'netplay fixture'
        procs, clients, pumps = [], [], []
        save = home / 'host.srm'
        save.write_bytes(b'local battery')
        try:
            for i, role in enumerate(('host', 'join')):
                link = home / f'{role}.sock'
                data = home / (role + ('.z64' if system == 'n64' else '.nes'))
                data.write_bytes(original + (b'!' if i and kind == 'different' else b''))
                command = [binary, '--core', stub, '--rom', data, '--zypernet', role, system,
                           mode, link, '--frames', '120' if kind == 'home' else '65']
                script = ('6:a+x+l2', '6:b+y+r2')[i]
                if system == 'n64':
                    script = ('6:a+l2+right', '6:select;10:select+left;14:select+x+left+lx=-18300')[i]
                if kind == 'home' and not i:
                    script = '6:menu;10:menu+start'
                env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_RENDER_DRIVER='software',
                           SDL_AUDIODRIVER='dummy', DIATOM_INPUT_SCRIPT=script,
                           DIATOM_SOCKET=str(home / 'resident.sock'), DIATOM_P2_SHARE=str(home / 'p2'),
                           STUBCORE_NAME=names[system], STUBCORE_INPUT_LOG=str(logs[i]),
                           STUBCORE_SAVE='128', STUBCORE_SAVE_WRITE='8:42', STUBCORE_PORTS='2')
                if system == 'n64':
                    env['STUBCORE_INPUT_ANALOG'] = '1'
                with socket.socket(socket.AF_UNIX) as listener:
                    listener.settimeout(6)
                    listener.bind(str(link))
                    listener.listen(1)
                    procs.append(sp.Popen(command, cwd=tmp, env=env, stdin=sp.DEVNULL,
                                          # The stub prints four raw ROM bytes, including the N64's 0x80.
                                          stdout=sp.PIPE, stderr=sp.STDOUT, text=True, errors='backslashreplace'))
                    clients.append(listener.accept()[0])
                if kind in ('disconnect', 'terminate'):
                    if kind == 'disconnect':
                        clients[0].close()
                    else:
                        procs[0].terminate()
                    break
            if len(clients) == 2:
                for i in (0, 1):
                    t = threading.Thread(target=pump, args=(clients[i], clients[1-i]))
                    t.start()
                    pumps.append(t)
            output = [p.communicate(timeout=10)[0] for p in procs]
            expected = {'different': [6, 6], 'disconnect': [5], 'terminate': [0], 'home': [0, 5]}
            assert [p.returncode for p in procs] == expected.get(kind, [0, 0]), output
            assert save.read_bytes() == b'local battery' and not (home / 'p2').exists()
            assert not (home / 'resident.sock').exists()
            if kind == 'match':
                assert all('ZyperNet ticks=68' in out for out in output), output
                def seen(p):
                    rows = (list(map(int, line.split())) for line in p.read_text().splitlines())
                    return {tick: mask for tick, *mask in rows}
                a, b = map(seen, logs)
                assert a == b and len(a) == 68, (a, b)
                assert not any(any(row) for row in list(a.values())[:3])
                end = [0x300, 3, 0, 0] if system == 'snes' else [0x100, 1, 0, 0]
                if system == 'n64':
                    # P1 A+Z and d-pad as stick. P2 C-Up with real D-left
                    # and a partially deflected left stick.
                    end = [0x1001, 0x2240, 0, 0, 32767, -18300]
                assert list(a.values())[-1] == end, a
            if kind == 'home':
                rows = logs[0].read_text().splitlines()
                assert len(rows) > 10 and not any(int(line.split()[1]) for line in rows), rows
            print('diatom ZyperNet', system, mode, kind, 'passed')
        finally:
            for p in procs:
                if p.poll() is None:
                    p.kill()
                p.wait()
            for t in pumps:
                t.join(timeout=3)
            for c in clients:
                c.close()


run('nes', 'delay')
run('snes', 'rollback')
run('gba', 'delay')
run('n64', 'delay')
for kind in ('different', 'disconnect', 'terminate', 'home'):
    run('nes', 'delay', kind)

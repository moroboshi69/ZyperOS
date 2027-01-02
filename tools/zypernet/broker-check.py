#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Two native brokers on loopback. No device, emulator, or external network."""
import contextlib
from pathlib import Path
import secrets
import select
import socket
import stat
import subprocess
import sys
import tempfile
import zipfile

BIN = Path(sys.argv[1] if len(sys.argv) > 1 else 'build-native/zypernet').resolve()
SYSTEMS = {
    'N64': ('parallel_n64_libretro.so', 'game.z64', b'\x80\x37\x12\x40' + bytes(range(256)) * 128),
    'NES': ('fceumm_libretro.so', 'game.nes', b'NES\x1a' + bytes(range(256)) * 96),
    'SFC': ('snes9x2010_libretro.so', 'game.sfc', bytes(range(256)) * 512),
    'GBA': ('mgba_zypernet_libretro.so', 'game.gba', bytes(range(256)) * 4096),
    'GB': ('mgba_zypernet_libretro.so', 'game.gb', bytes(range(256)) * 128),
    'GBC': ('mgba_zypernet_libretro.so', 'game.gbc', bytes(range(256)) * 256),
}
ALIASES = {'N64': 'game.n64', 'SFC': 'game.smc', 'GBA': 'game.agb', 'GB': 'game.dmg', 'GBC': 'game.cgb'}

def line(p, prefix):
    assert select.select([p.stdout], [], [], 10)[0], f'timeout waiting for {prefix}'
    text = p.stdout.readline().decode().rstrip('\n')
    assert text.startswith(prefix), (prefix, text)
    return text

def answer(p, yes=True):
    p.stdin.write(b'YES\n' if yes else b'NO\n')

@contextlib.contextmanager
def pair(system='NES', guest='same', direct=False, different_core=False, short=False, library=None):
    with tempfile.TemporaryDirectory(prefix='zn-') as tmp:
        root = Path(tmp).resolve()
        a, b = root / 'host', root / 'guest'
        a.mkdir(mode=0o700)
        b.mkdir(mode=0o700)
        so, game, raw = SYSTEMS[system]
        (root / so).write_bytes(b'core')
        host_core = root / 'host.so'
        host_core.write_bytes(b'other' if different_core else b'core')
        archive = root / 'São 星 星\nTITLE forged.zip'
        source = raw
        if system == 'N64':
            source = b''.join(raw[i:i+4][::-1] for i in range(0, len(raw), 4))
        with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as f:
            f.writestr('other.txt', b'not a game')
            f.writestr('folder/' + ALIASES.get(system, game), source[:0x14f] if short else source)
        rom = root / game
        rom.write_bytes(raw if guest == 'same' else raw[:-1] + b'X')
        # The host needs both sockets. A free ephemeral TCP port can
        # already belong to another UDP service on a busy builder.
        for _ in range(64):
            number = 20000 + secrets.randbelow(20000)
            with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
                try:
                    tcp.bind(('127.0.0.1', number))
                    udp.bind(('', number))
                except OSError:
                    continue
                break
        else:
            raise RuntimeError('no free TCP and UDP test port')
        common = ['--bind', '127.0.0.1', '--port', str(number)]
        if direct:
            common += ['--peer', '127.0.0.1']
        procs = []

        def launch(args):
            p = subprocess.Popen([BIN, *args, *common], stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
            procs.append(p)
            line(p, 'WAIT')
            return p

        try:
            host = launch(['--host', '--dir', a, '--system', system, '--rom', archive, '--core', host_core])
            local = [] if guest == 'none' else ['--system', 'SFC' if guest == 'other' else system, '--rom', rom]
            if library:
                library(root, b, system)
                local += ['--library', b / 'library']
            join = launch(['--join', '--dir', b, '--cores', root, *local])
            code = line(host, 'PAIR ')[5:]
            assert code == line(join, 'PAIR ')[5:] and len(code) == 8 and code.isdigit()
            assert not list(a.iterdir()) and not [p for p in b.iterdir() if p.name != 'library']
            yield host, join, a, b
            assert rom.read_bytes() == (raw if guest == 'same' else raw[:-1] + b'X')
        finally:
            for p in procs:
                p.stdin.close()
                if p.poll() is None:
                    p.terminate()
                p.wait(timeout=5)
                p.stdout.close()

def paired(a, b, system='NES'):
    answer(a)
    answer(b)
    assert line(b, 'TITLE ') == f'TITLE {system}\tSão 星 星_TITLE forged'

def success(system, guest):
    with pair(system, guest, direct=guest == 'none') as (a, b, host, join):
        _, game, raw = SYSTEMS[system]
        paired(a, b, system)
        if guest != 'same':
            assert line(a, 'SEND ') == f'SEND {len(raw)}'
            assert not (join / game).exists()
            answer(a)
            assert line(b, 'TAKE ') == f'TAKE {len(raw)}'
            assert not (join / game).exists()
            answer(b)
        for p, d in ((a, host), (b, join)):
            assert line(p, 'READY ') == 'READY ' + system
            assert (d / game).read_bytes() == raw
            assert stat.S_IMODE((d / game).stat().st_mode) == 0o600
            assert stat.S_IMODE((d / 'play.sock').stat().st_mode) == 0o600
        with socket.socket(socket.AF_UNIX) as x, socket.socket(socket.AF_UNIX) as y:
            for s, d in ((x, host), (y, join)):
                s.settimeout(5)
                s.connect(str(d / 'play.sock'))
            for s, other, data in ((x, y, b'first'), (y, x, b'second'), (x, y, bytes(range(256)) * 256)):
                s.sendall(data)
                got = bytearray()
                while len(got) < len(data):
                    block = other.recv(1000)
                    assert block
                    got.extend(block)
                assert got == data
            x.shutdown(socket.SHUT_WR)
            assert y.recv(1) == b''
        assert a.wait(timeout=5) == 0 and b.wait(timeout=5) == 0
        assert not list(host.iterdir()) and not list(join.iterdir())

def decline(when):
    with pair(guest='none') as (a, b, host, join):
        if when == 'pair':
            answer(b, False)  # host is still deciding, with no local input
        else:
            paired(a, b)
            line(a, 'SEND ')
            answer(a, when != 'send')
            if when == 'take':
                line(b, 'TAKE ')
                answer(b, False)
        for p in (a, b):
            line(p, 'ERROR ')
            assert p.wait(timeout=5) != 0
        assert not list(host.iterdir()) and not list(join.iterdir())

def cancel_prompt(phase):
    """The player who leaves wakes the partner's unanswered prompt."""
    with pair(guest='none') as (a, b, host, join):
        leaving, waiting = a, b
        if phase == 'early':
            answer(a)
            # One yes must neither pair both sides nor hide a later EOF.
            assert not select.select([b.stdout], [], [], 0.1)[0]
        elif phase in ('send', 'take'):
            paired(a, b)
            line(a, 'SEND ')
            if phase == 'send':
                leaving, waiting = b, a
            else:
                answer(a)
                line(b, 'TAKE ')
        leaving.terminate()
        assert waiting.wait(timeout=3) != 0, phase
        line(waiting, 'ERROR ')
        leaving.wait(timeout=3)
        assert not list(host.iterdir()) and not list(join.iterdir())


def accept_first(guest_first):
    """Both orders work when the first answer has already reached TLS."""
    with pair() as (a, b, host, join):
        first, last = (b, a) if guest_first else (a, b)
        answer(first)
        assert not select.select([a.stdout, b.stdout], [], [], 0.1)[0]
        answer(last)
        line(b, 'TITLE ')
        line(a, 'READY NES')
        line(b, 'READY NES')


def library_lookup(system, kind):
    """Only files from the local launcher's private list can match."""
    _, game, raw = SYSTEMS[system]
    originals = {}

    def prepare(root, join, tag):
        candidate = root / ('Renamed ' + game)
        candidate.write_bytes(raw)
        link = root / ('Alias ' + game)
        link.symlink_to(candidate)
        wrong_tag = 'GB' if tag != 'GB' else 'GBA'
        # Each entry except the last optional one is unusable. Include
        # a correct ROM via another system, a symlink and traversal.
        rows = [f'{wrong_tag}\t{candidate}', f'{tag}\t{link}', f'{tag}\t{join}/../{candidate.name}',
                f'{tag}\t{candidate.name}', f'{tag}\t{root / game}', 'not a row']
        wrong = root / 'irrelevant.zip'
        with zipfile.ZipFile(wrong, 'w', zipfile.ZIP_DEFLATED) as archive:
            archive.writestr(game, raw[:-1] + b'X')
        rows += [f'{tag}\t{wrong}'] * (2000 if kind == 'zip' else 1)
        corrupt = root / 'corrupt.zip'
        corrupt.write_bytes(b'broken')
        rows.append(f'{tag}\t{corrupt}')
        if kind == 'zip':
            candidate = root / 'Renamed.zip'
            with zipfile.ZipFile(candidate, 'w', zipfile.ZIP_DEFLATED) as archive:
                archive.comment = b'nonempty archive comment'
                archive.writestr('readme.txt', b'small')
                archive.writestr('dir/' + ALIASES.get(tag, game), raw)
        if kind == 'swap':
            candidate = root / 'Swapped.zip'
            with zipfile.ZipFile(candidate, 'w', zipfile.ZIP_DEFLATED) as archive:
                archive.writestr('dir/Other.V64', b''.join(raw[i:i+2][::-1] for i in range(0, len(raw), 2)))
        if kind == 'title':
            candidate = root / ('São 星 星_TITLE forged.' + game.rsplit('.', 1)[1])
            candidate.write_bytes(raw)
        if kind != 'absent':
            rows.append(f'{tag}\t{candidate}')
        manifest = join / 'library'
        manifest.write_text('\n'.join(rows) + '\n', encoding='utf-8')
        manifest.chmod(0o644 if kind == 'public' else 0o600)
        for path in (candidate, wrong, corrupt, manifest):
            originals[path] = path.read_bytes()

    with pair(system, guest='none', library=prepare) as (a, b, host, join):
        paired(a, b, system)
        if kind in ('public', 'absent'):
            line(a, 'SEND ')
            answer(a, False)
            for p in (a, b): line(p, 'ERROR declined')
        else:
            for p in (a, b): line(p, 'READY ' + system)
            assert (join / game).read_bytes() == raw
        assert all(path.read_bytes() == data for path, data in originals.items())


@contextlib.contextmanager
def searching(directory, port, *args):
    p = subprocess.Popen([BIN, *args, '--bind', '127.0.0.1', '--port', str(port), '--dir', directory],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
    try:
        line(p, 'WAIT')
        yield p
    finally:
        p.terminate()
        p.wait(timeout=5)
        p.stdin.close()
        p.stdout.close()


def nearby_titles():
    """Only the Nearby reply carries a label. It cannot act as a command."""
    with tempfile.TemporaryDirectory(prefix='zn-label-') as tmp, socket.socket(type=socket.SOCK_DGRAM) as sock:
        root = Path(tmp).resolve()
        sock.settimeout(3)
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
        with searching(root, port, '--join', '--nearby', '1', '--cores', root) as guest:
            request, addr = sock.recvfrom(256)
            assert len(request) == 16 and request[:4] == b'ZND3'
            prefix = b'ZNH3' + request[4:] + (4321).to_bytes(2, 'big') + b'\x01'
            for bad in (b'', b'\xf0\x9f', b'\xc0\x80', b'\xed\xa0\x80', b'\xf4\x90\x80\x80',
                        b'../bad', b'folder\\name', b'x\0y', b'name\tspoof', b'\nREADY NES', b'\r',
                        b'\x7f', '\u202e'.encode(), '\u2028'.encode(), b'x' * 64, b'x' * 512):
                sock.sendto(prefix + bad, addr)
            label = 'READY NES 星'
            for _ in range(3): sock.sendto(prefix + label.encode(), addr)
            assert line(guest, 'FOUND ') == 'FOUND 001 4321 NES\t' + label
            # Duplicate announcements refresh the same token. A title
            # change, even at the same address and number, invalidates it.
            sock.sendto(prefix + b'New choice', addr)
            assert line(guest, 'GONE ') == 'GONE 001'
            assert line(guest, 'FOUND ') == 'FOUND 002 4321 NES\tNew choice'
            assert not list(root.iterdir()) and not select.select([guest.stdout], [], [], 0.1)[0]

        # No ROM or core file exists. Discovery must not open either one.
        probe = secrets.token_bytes(12)
        for nearby, stem, label, expected in (
            (True, 'hidden\\São 星\nTITLE forged', '', 'São 星_TITLE forged'),
            (True, 'x' * 61 + '星', '', 'x' * 61),
            (True, 'file', 'My Game v1.2 星', 'My Game v1.2 星'),
            (True, 'file', 'bad\nREADY NES', 'file'),
            (True, 'file', '/private/path/name', 'file'),
            (False, 'private', 'Do not announce this', ''),
        ):
            for _ in range(64):
                number = 20000 + secrets.randbelow(20000)
                with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
                    try:
                        tcp.bind(('127.0.0.1', number))
                        udp.bind(('', number))
                    except OSError:
                        continue
                    break
            else:
                raise RuntimeError('no free test port')
            args = ['--host', '--label', label, '--system', 'NES', '--rom', root / 'private' / (stem + '.zip'),
                    '--core', root / 'not-a-core']
            if nearby: args += ['--nearby', '1']
            with searching(root, number, *args) as host:
                room = int(line(host, 'NEAR ')[5:]) if nearby else 0
                version = b'3' if nearby else b'1'
                sock.sendto(b'ZND' + version + probe, ('127.0.0.1', number))
                body = room.to_bytes(2, 'big') + b'\x01' + expected.encode() if nearby else b''
                assert sock.recv(256) == b'ZNH' + version + probe + body
                assert not list(root.iterdir()) and not select.select([host.stdout], [], [], 0.1)[0]


def main():
    nearby_titles()
    library_lookup('N64', 'swap')
    for system in SYSTEMS:
        library_lookup(system, 'raw')
    for kind in ('title', 'zip', 'absent', 'public'):
        library_lookup('SFC', kind)
    for phase in ('pair', 'early', 'send', 'take'):
        cancel_prompt(phase)
    for guest_first in (False, True):
        accept_first(guest_first)
    success('NES', 'same')
    success('SFC', 'different')
    success('NES', 'other')
    success('GBA', 'none')
    for system in ('GB', 'GBC', 'N64'):
        for local in ('same', 'different', 'none'):
            success(system, local)
        with pair(system, short=True) as (a, b, host, join):
            paired(a, b, system)
            line(a, 'ERROR rom')
            line(b, 'ERROR connection')
            assert not list(host.iterdir()) and not list(join.iterdir())
    for choice in ('pair', 'send', 'take'):
        decline(choice)
    with pair(different_core=True) as (a, b, host, join):
        paired(a, b)
        for p in (a, b):
            line(p, 'ERROR incompatible')
            assert p.wait(timeout=5) != 0
        assert not list(host.iterdir()) and not list(join.iterdir())
    with pair() as (a, b, host, join):
        paired(a, b)
        line(a, 'READY ')
        line(b, 'READY ')
        for p in (a, b):
            p.stdin.close()
            p.wait(timeout=5)
        assert not list(host.iterdir()) and not list(join.iterdir())
    # The peer may leave between READY and the local Diatom attaching.
    # Missing this close would keep an abandoned listener for two minutes.
    with pair() as (a, b, host, join):
        paired(a, b)
        for p in (a, b): line(p, 'READY ')
        b.terminate()
        b.wait(timeout=3)
        assert a.wait(timeout=3) != 0
        assert not list(host.iterdir()) and not list(join.iterdir())

    # A local cancel must never wait for a phone, peer or game.
    for phase in ('pair', 'transfer', 'ready'):
        with pair(guest='none') as (a, b, host, join):
            if phase != 'pair':
                paired(a, b)
                line(a, 'SEND ')
            if phase == 'ready':
                answer(a)
                line(b, 'TAKE ')
                answer(b)
                for p in (a, b): line(p, 'READY ')
            for p in (a, b): p.terminate()
            for p in (a, b): p.wait(timeout=3)
            assert not list(host.iterdir()) and not list(join.iterdir())
    print('zypernet broker: ok')

if __name__ == '__main__':
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A real DS phone broker over loopback, with a synthetic DS cartridge."""
import base64
import contextlib
import hashlib
import hmac
import http.client
import os
from pathlib import Path
import re
import select
import socket
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
import zlib

BIN = Path(sys.argv[1]).resolve()
DATA = bytes(range(256)) * 1024 + b'cartridge end'
DIGEST = hashlib.sha256(DATA).hexdigest()
GAME = f'GAME {len(DATA)} {DIGEST} Sky Racers & Friends'


def line(p, prefix):
    assert select.select([p.stdout], [], [], 10)[0], prefix
    got = p.stdout.readline().decode().rstrip('\n')
    assert got.startswith(prefix), prefix
    return got


@contextlib.contextmanager
def server(zipped=False, default=False, hotspot=False, program=None):
    with tempfile.TemporaryDirectory(prefix='zn-web-') as tmp:
        root = Path(tmp).resolve()
        d = root / 's'
        d.mkdir(mode=0o700)
        for sub in ('play', 'ds', 'i18n'):
            (root / sub).mkdir()
        for path in ('play/index.html', 'play/play.css', 'play/ds-view.js', 'play/menu.ttf', 'play/title.ttf', 'play/guest.js', 'play/ds-worker.js',
                     'play/pixel-icons.js', 'play/pixel-icons.css', 'play/ds-loading.js', 'play/ds-loading.css',
                     'ds/ds.js', 'ds/ds.wasm', 'i18n/en.js', 'i18n/fr.js', 'zyper.svg'):
            (root / path).write_text(path)
        game = root / 'test.nds'
        if zipped:
            game = root / 'test.zip'
            with zipfile.ZipFile(game, 'w', zipfile.ZIP_DEFLATED) as archive:
                archive.writestr('dir/game.nds', DATA)
                archive.writestr('readme.txt', 'not shared')
        else:
            game.write_bytes(DATA)
        (root / 'play/frame.js').symlink_to(game)
        before = game.read_bytes()
        ports = [] if default else ['--port', '0']
        p = subprocess.Popen([program or BIN, '--phone', '--bind', '127.0.0.1', *ports, *(['--hotspot', '1'] if hotspot else []), '--dir', d,
                              '--web', root, '--rom', game, '--label', 'Sky Racers & Friends', '--lang', 'fr'], stdin=subprocess.PIPE,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, bufsize=0)
        try:
            port = int(line(p, 'PORT ').split()[1])
            word = line(p, '')
            p.direct = None     # a broker built without usrsctp
            if word.startswith('DIRECT '):
                p.direct = re.fullmatch('DIRECT ([0-9]+) ([0-9a-f]{64})', word).groups()
                word = line(p, '')
            _, token, pin = re.fullmatch('(WEB) ([0-9a-f]{32}) ([0-9]+)', word).groups()
            assert re.fullmatch('[a-f0-9]{32}', token) and re.fullmatch('[0-9]{8}', pin)
            if default: assert port in (80, 56396)
            yield p, ('127.0.0.1' if port == 80 else f'127.0.0.1:{port}'), token, pin, d
        finally:
            if p.poll() is None: p.terminate()
            p.wait(timeout=5)
            p.stdin.close()
            p.stdout.close()
            log = p.stderr.read()
            p.stderr.close()
        assert token.encode() not in log and pin.encode() not in log
        assert not list(d.iterdir()) and game.read_bytes() == before


def get(address, path, host=None, source=None):
    c = http.client.HTTPConnection(address, timeout=5, source_address=source)
    try:
        c.request('GET', path, headers={'Host': host or address})
        reply = c.getresponse()
        return reply.status, reply.headers, reply.read()
    finally:
        c.close()


def ws(address, origin=None, host=None, status=101):
    sock = socket.create_connection(('127.0.0.1', int(address.split(':')[1]) if ':' in address else 80), timeout=5)
    nonce = base64.b64encode(os.urandom(16)).decode()
    sock.sendall((f'GET /dsws HTTP/1.1\r\nHost: {host or address}\r\n'
                  f'Origin: http://{origin or address}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                  f'Sec-WebSocket-Key: {nonce}\r\nSec-WebSocket-Version: 13\r\n\r\n').encode())
    head = bytearray()
    while not head.endswith(b'\r\n\r\n'):
        b = sock.recv(1)
        assert b and len(head) < 1024
        head.extend(b)
    assert int(head.split()[1]) == status, head
    return sock


def record(data, op=1):
    if isinstance(data, str): data = data.encode()
    key = os.urandom(4)
    size = len(data)
    length = bytes([128 | size]) if size < 126 else b'\xfe' + struct.pack('!H', size)
    return bytes([128 | op]) + length + key + bytes(b ^ key[i % 4] for i, b in enumerate(data))


def send(s, data, op=1):
    s.sendall(record(data, op))


def exact(s, n):
    b = bytearray()
    while len(b) < n:
        part = s.recv(n - len(b))
        assert part
        b.extend(part)
    return bytes(b)


def recv(s):
    while True:
        flags, n = exact(s, 2)
        assert flags in (129, 130, 137, 138) and n < 128
        if n == 126: n = int.from_bytes(exact(s, 2), 'big')
        elif n == 127: n = int.from_bytes(exact(s, 8), 'big')
        assert n <= 65536
        data = exact(s, n)
        if flags == 137: send(s, data, 10)
        else: return data.decode() if flags == 129 else data


def join(p, s, secret):
    send(s, 'JOIN ' + secret)
    assert line(p, 'JOINED') == 'JOINED'
    assert recv(s) == GAME


def no_game_url():
    with server() as (p, addr, token, pin, d):
        status, headers, data = get(addr, '/ds/')
        assert status == 200 and data == b'play/index.html'
        assert 'wasm-unsafe-eval' in headers['Content-Security-Policy']
        assert headers['Cache-Control'] == 'no-store'
        for url in ('/ds/game.nds', '/game.nds', '/ds/../test.nds', '/ds/%2e%2e/test.nds',
                    '/ds/test.zip', '/ds/frame.js', '/ds/other', '/ds/guest.js/..'):
            assert get(addr, url)[0] == 404, url
        assert get(addr, '/i18n.js')[2] == b'i18n/fr.js'
        assert get(addr, '/ds/', '127.0.0.1:1234')[0] == 403
        ws(addr, origin='127.0.0.1:1234', status=403).close()
        ws(addr, host='example.invalid', status=403).close()
        with ws(addr) as s:
            send(s, 'WANT')
            assert recv(s) == 'ERROR auth'
        for _ in range(5):
            with ws(addr) as s:
                send(s, 'JOIN ' + ('00000000' if pin != '00000000' else '11111111'))
                assert recv(s) == 'ERROR auth'
        assert line(p, 'PINOFF') == 'PINOFF'
        with ws(addr) as s:
            send(s, 'JOIN ' + pin)
            assert recv(s) == 'ERROR auth'
        with ws(addr) as s:
            join(p, s, token)
            ws(addr, status=409).close()
            for name in ('guest.js', 'ds-worker.js', 'ds-view.js', 'pixel-icons.js', 'pixel-icons.css',
                         'ds-loading.js', 'ds-loading.css', 'menu.ttf', 'title.ttf', 'ds.js', 'ds.wasm', 'zyper.svg'):
                status, headers, _ = get(addr, '/ds/' + name)
                assert status == 200, name
                if name.endswith('.ttf'): assert headers['Content-Type'] == 'font/ttf'
                if name == 'ds.wasm': assert headers['Content-Type'] == 'application/wasm'
            # A correct digest by itself cannot bypass transfer consent.
            send(s, 'HAVE ' + DIGEST)
            assert recv(s) == 'ERROR protocol'
            line(p, 'ERROR protocol')


def slow_phone():
    # A phone that needs the secure page asks before it joins. The launcher
    # hears of it once, and the invitation is still good.
    with server() as (p, addr, token, pin, d):
        for _ in range(2):
            with ws(addr) as s:
                send(s, 'SLOW')
                assert recv(s) == ('ERROR scan' if p.direct else 'ERROR slow')
        if p.direct: assert line(p, 'SECURE') == 'SECURE'
        with ws(addr) as s:
            join(p, s, token)


def binding(user, key):
    """A browser's connectivity check (RFC 8445), signed with the key"""
    def attr(kind, body): return struct.pack('!HH', kind, len(body)) + body + bytes(-len(body) % 4)
    def head(n): return struct.pack('!HHI', 1, n, 0x2112a442) + tx
    tx = os.urandom(12)
    body = attr(6, user.encode()) + attr(0x24, bytes(4)) + attr(0x802a, bytes(8)) + attr(0x25, b'')
    body += attr(8, hmac.new(key.encode(), head(len(body) + 24) + body, hashlib.sha1).digest())
    crc = zlib.crc32(head(len(body) + 8) + body) ^ 0x5354554e
    return head(len(body) + 8) + body + attr(0x8028, struct.pack('!I', crc))


def data_channel():
    with server() as (p, addr, token, pin, d):
        if not p.direct:
            print('skipped: the DS data channel, usrsctp required')
            return
        port, mark = p.direct
        def answer(packet):
            s.sendto(packet, ('127.0.0.1', int(port)))
            return s.recv(2048) if select.select([s], [], [], 0.3)[0] else None
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            wrong = ('0' if token[0] != '0' else '1') + token[1:]
            hello = bytes([22, 254, 255]) + bytes(8) + b'\0\1' + b'\1'
            for packet in (b'', b'x', os.urandom(300), hello, binding(mark[:8] + ':x', wrong),
                           binding(mark[:8] + ':x', pin), binding('0' * 8 + ':x', token)):
                assert answer(packet) is None, 'an answer to a stranger'
            back = answer(binding(mark[:8] + ':x', token))
            assert back and back[:2] == b'\1\1'
            # A path alone is no guest: the page's own way in is still free.
            with ws(addr) as page:
                join(p, page, token)
            assert answer(binding(mark[:8] + ':x', token)) is None


def kept():
    # On our hotspot every name is ours. An iPhone's check for the internet
    # gets a yes only once its page asked for it, and nobody else's does.
    def check(addr, source=None): return get(addr, '/hotspot-detect.html', 'captive.apple.com', source)
    def others(addr):
        for host, path in (('captive.apple.com', '/'), ('www.apple.com', '/hotspot-detect.html'), ('zyperos.com', '/play/'),
                           ('connectivitycheck.gstatic.com', '/generate_204'), ('www.msftconnecttest.com', '/connecttest.txt')):
            assert get(addr, path, host)[0] == 403, host
    # On any other network that check is not ours to answer, whoever asks.
    with server() as (p, addr, token, pin, d):
        if p.direct:
            assert get(addr, '/ds/kept/' + p.direct[1][:8])[0] == 204
            assert check(addr)[0] == 403, 'a yes on somebody else\'s network'
            with ws(addr) as s: join(p, s, token)       # and no KEPT before it
    with server(hotspot=True) as (p, addr, token, pin, d):
        mark = p.direct[1][:8] if p.direct else '0' * 8
        others(addr)
        for path in ('', '0' * 8, mark[:7], mark + '0', token[:8]):
            status, headers, body = get(addr, '/ds/kept/' + path)
            assert status == 204 and not body and 'Location' not in headers, 'the page is left'
            assert check(addr)[0] == 403, 'a yes for a stranger'
        if not p.direct: return
        for _ in range(2):
            assert get(addr, '/ds/kept/' + mark)[0] == 204
            status, headers, body = check(addr)
            assert status == 200 and b'<BODY>Success</BODY>' in body and headers['Cache-Control'] == 'no-store'
        assert line(p, 'KEPT') == 'KEPT 127.0.0.1'
        others(addr)
        if sys.platform == 'linux': assert check(addr, ('127.0.0.2', 0))[0] == 403, 'a yes for another phone'
        with ws(addr) as s:
            join(p, s, token)       # the broker's next line is JOINED: one KEPT for two requests
            assert check(addr)[0] == 200, 'a phone in the game loses its network'
            # Nobody else joins the hotspot again for a game that began.
            assert get(addr, '/ds/kept/' + mark)[0] == 204
            send(s, 'WANT')
            line(p, 'SEND ')
    if sys.platform != 'linux':
        print('skipped: two phones on the hotspot, needs Linux loopback')
        return
    with server(hotspot=True) as (p, addr, token, pin, d):
        assert get(addr, '/ds/kept/' + p.direct[1][:8], source=('127.0.0.2', 0))[0] == 204
        assert line(p, 'KEPT') == 'KEPT 127.0.0.2' and check(addr, ('127.0.0.2', 0))[0] == 200
        with ws(addr) as s:
            join(p, s, token)
            assert check(addr, ('127.0.0.2', 0))[0] == 403, 'a yes for a phone that does not play'


def brief(program):
    # Built with two seconds for a guest to come. A phone that joins again gets
    # them once more, and a crowd that takes turns does not hold the room open.
    if sys.platform != 'linux':
        print('skipped: the time for a guest, needs Linux loopback')
        return
    with server(hotspot=True, program=program) as (p, addr, token, pin, d):
        if not p.direct: return
        began = time.monotonic()
        for i in range(40):
            with contextlib.suppress(ConnectionError):
                get(addr, '/ds/kept/' + p.direct[1][:8], source=(f'127.0.0.{2 + i}', 0))
            time.sleep(0.25)
            if p.poll() is not None: break
        assert 2 < time.monotonic() - began < 7, 'the room stays open'


def elsewhere():
    # A public address of the handheld's own, as some schools give, or one of
    # a provider's: no session, so no code that the page would have to refuse.
    with tempfile.TemporaryDirectory() as d:
        for ip in ('203.0.113.5', '100.64.0.5', '172.32.0.1'):
            p = subprocess.run([BIN, '--phone', '--bind', ip, '--port', '0', '--dir', d, '--web', d, '--rom', d + '/x.nds'],
                               stdin=subprocess.DEVNULL, capture_output=True, timeout=5)
            assert p.stdout == b'ERROR network\n', (ip, p.stdout)


def room(zipped=False, decline=False, corrupt=False):
    with server(zipped=zipped) as (p, addr, token, pin, d), ws(addr) as s:
        join(p, s, token if zipped else pin)
        send(s, 'WANT')
        assert line(p, 'SEND ') == f'SEND {len(DATA)}'
        assert not select.select([s], [], [], 0.1)[0] and not (d/'play.sock').exists()
        p.stdin.write(b'NO\n' if decline and zipped else b'YES\n')
        if decline and zipped:
            assert recv(s) == 'ERROR declined'
            line(p, 'ERROR declined')
            return
        got = bytearray()
        while len(got) < len(DATA):
            piece = recv(s)
            assert isinstance(piece, bytes) and 0 < len(piece) <= 65536
            got.extend(piece)
        assert got == DATA
        if corrupt:
            send(s, 'HAVE ' + '0'*64)
            assert recv(s) == 'ERROR checksum'
            line(p, 'ERROR checksum')
            return
        send(s, 'HAVE ' + DIGEST)
        assert recv(s) == 'OK' and line(p, 'LOBBY ') == 'LOBBY NDS'
        assert not (d/'play.sock').exists()
        if decline:
            p.stdin.write(b'NO\n')
            assert recv(s) == 'ERROR declined'
            return
        if sys.platform != 'linux':
            send(s, b'DS', 2)
            assert recv(s) == 'ERROR protocol'
            if not zipped:
                print('skipped: DS browser radio exchange, needs Linux AF_UNIX SOCK_SEQPACKET')
            return
        p.stdin.write(b'YES\n')
        assert line(p, 'READY ') == 'READY NDS'
        assert not select.select([s], [], [], 0.1)[0]
        with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as local:
            local.settimeout(5)
            local.connect(str(d/'play.sock'))
            assert recv(s) == 'GO'
            for length in (0, 1, 109, 110, 1024, 2048):
                packet = struct.pack('!2sBBBBHQ', b'DS', 2, 0 if length else 4, 1, 255, 0, 9001) + bytes(length)
                send(s, packet, 2)
                assert local.recv(4096) == packet
                back = packet[:4] + b'\0' + packet[5:]
                local.sendall(back)
                assert recv(s) == back
            # A partially received WebSocket packet and an ordinary
            # HTTP visitor must not block the other radio direction.
            cmd = bytes([68, 83, 2, 1, 0, 255, 9, 0]) + bytes(48)
            reply = bytes([68, 83, 2, 2, 1, 0, 9, 1]) + bytes(48)
            ack = bytes([68, 83, 2, 3, 0, 255, 9, 0]) + bytes(48)
            chunk = record(reply, 2)
            s.sendall(chunk[:5])
            local.sendall(cmd)
            assert recv(s) == cmd
            assert get(addr, '/ds/ds-view.js')[0] == 200
            s.sendall(chunk[5:] + record(b'test', 9) + record(packet, 2))
            assert local.recv(4096) == reply
            assert recv(s) == b'test'
            assert local.recv(4096) == packet
            local.sendall(ack)
            assert recv(s) == ack
            if zipped:
                send(s, back, 2)  # A web player may not claim the handheld's seat.
                assert recv(s) == 'ERROR protocol'
                assert not local.recv(4096)
            else:
                local.close()
                assert recv(s) == 'ERROR ended'


def addresses(default):
    with server(default=default) as (p, addr, token, pin, d):
        suffix = addr[len('127.0.0.1'):]
        status, headers, _ = get(addr, '/')
        assert status == 302 and headers['Location'] == '/ds/'
        for name in ('zyperos.local', 'zyperos-2.local', 'zyperos-3.local', 'zyperos-4.local'):
            alias = name + suffix
            status, headers, _ = get(addr, '/', alias)
            assert status == 302 and headers['Location'] == f'http://{addr}/ds/'
            assert get(addr, '/ds/', alias)[0] == 403
            ws(addr, host=alias, origin=alias, status=403).close()
        for name in ('zyperos-5.local', 'zyperos.local.example', 'xzyperos.local', 'zyperos-1.local'):
            assert get(addr, '/', name + suffix)[0] == 403
        assert get(addr, '/', 'zyperos.local:1234')[0] == 403
        with ws(addr) as s:
            join(p, s, token)


def expiry():
    # A separate binary compiled with a short ZN_PHONE_PIN_MS.
    with server() as (p, addr, token, pin, d):
        assert line(p, 'PINOFF') == 'PINOFF'
        with ws(addr) as s:
            send(s, 'JOIN ' + pin)
            assert recv(s) == 'ERROR auth'
        with ws(addr) as s:
            join(p, s, token)


if __name__ == '__main__':
    if '--expiry' in sys.argv:
        expiry()
        print('zypernet PIN expiry: ok')
        sys.exit(0)
    addresses(False)
    if '--default' in sys.argv: addresses(True)
    if '--brief' in sys.argv: brief(sys.argv[sys.argv.index('--brief') + 1])
    no_game_url()
    slow_phone()
    data_channel()
    kept()
    elsewhere()
    room(corrupt=True)
    for zipped in (False, True):
        for decline in (False, True):
            room(zipped, decline)
    print('zypernet phone: ok')

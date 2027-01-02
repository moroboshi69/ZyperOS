#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A Nintendo DS in a browser (src/zypernet/ds.c) over loopback, with a synthetic
cartridge: make check-zypernet-web. The page, its address and the door are the
same for every system, and web-check.py holds them. What holds here: the files
that the browser's DS needs and no way to the game but the socket, the game only
after the host's YES and to the one who asked, its checksum, the radio both ways
after GO, a guest that goes before the YES and the next one in its place, and the
page shut from the YES on."""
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
# As the launcher names a Wi-Fi network, the USB cable and its own hotspot
WAYS = {'new': [], 'open': ['--open', '1'], 'hotspot': ['--open', '1', '--hotspot', '1']}
PIN_ASK, TAKEN = 'S{"state":"pin"}', 'S{"state":"taken"}'
GAME = f'GAME {len(DATA)} {DIGEST} Sky Racers & Friends'


def line(p, prefix):
    assert select.select([p.stdout], [], [], 10)[0], prefix
    got = p.stdout.readline().decode().rstrip('\n')
    assert got.startswith(prefix), prefix
    return got


@contextlib.contextmanager
def server(zipped=False, default=False, door='new'):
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
        p = subprocess.Popen([BIN, '--browser', '--bind', '127.0.0.1', *ports, *WAYS[door], '--dir', d,
                              '--web', root, '--rom', game, '--label', 'Sky Racers & Friends', '--lang', 'fr'], stdin=subprocess.PIPE,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, bufsize=0)
        try:
            port = int(line(p, 'PORT ').split()[1])
            word = line(p, '')
            p.direct = None     # a broker built without usrsctp
            if word.startswith('DIRECT '):
                p.direct = re.fullmatch('DIRECT ([0-9]+) ([0-9a-f]{64}) ([0-9a-f]{32})', word).groups()
                word = line(p, '')
            token = pin = ''
            if door != 'new': assert word == 'OPEN'
            else:
                _, token, pin, wrong = re.fullmatch('(DOOR) ([0-9a-f]{32}) ([0-9]{4}) ([0-9])', word).groups()
                assert wrong == '0' and (not p.direct or p.direct[2] == token)
            if default: assert port in (80, 56396)
            yield p, ('127.0.0.1' if port == 80 else f'127.0.0.1:{port}'), token, pin, d
        finally:
            if p.poll() is None: p.terminate()
            p.wait(timeout=5)
            p.stdin.close()
            p.stdout.close()
            log = p.stderr.read()
            p.stderr.close()
        assert not token or token.encode() not in log and pin.encode() not in log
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
    sock.sendall((f'GET /play/ws HTTP/1.1\r\nHost: {host or address}\r\n'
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
        elif flags == 130 and not data: continue        # a sign that the handheld is there
        else: return data.decode() if flags == 129 else data


def still(s):
    """A link with nothing to say: the browser answers a ping, of which its
    page hears nothing, and the page gets an empty record"""
    start, seen = time.monotonic(), []
    s.settimeout(8)
    while len(seen) < 4:
        flags, n = exact(s, 2)
        assert flags in (130, 137) and not n
        if flags == 137: send(s, b'', 10)
        seen.append(flags)
    took = time.monotonic() - start
    assert sorted(seen) == [130, 130, 137, 137] and 9 < took < 12, (seen, took)
    s.settimeout(5)


def enter(s, secret, key=None):
    """through the door, where there is one: a right PIN is told the key for
    the next time, and the key is told nothing"""
    if not secret: return
    assert recv(s) == PIN_ASK
    send(s, b'N' + secret.encode(), 2)
    if len(secret) == 4:
        said = re.fullmatch('S{"state":"in","key":"([0-9a-f]{32})"}', recv(s))
        assert said and key in (None, said[1])


def join(p, s, secret):
    """through the door, where there is one, and told the game's name"""
    enter(s, secret)
    assert line(p, 'JOINED') == 'JOINED'
    assert recv(s) == GAME


def taken(s):
    """told that the place is another's, and closed"""
    assert recv(s) == TAKEN
    assert exact(s, 2)[0] == 0x88


def no_game_url():
    with server() as (p, addr, token, pin, d):
        status, headers, data = get(addr, '/play/')
        assert status == 200 and data == b'play/index.html'
        assert 'wasm-unsafe-eval' in headers['Content-Security-Policy']
        assert headers['Cache-Control'] == 'no-cache'
        assert get(addr, '/play/host.js')[2] == b'window.ZYPERNET = { ds: true };\n'
        for url in ('/play/game.nds', '/game.nds', '/play/../test.nds', '/play/%2e%2e/test.nds',
                    '/play/test.zip', '/play/frame.js', '/play/other', '/play/guest.js/..', '/ds/', '/ds/ds.wasm'):
            assert get(addr, url)[0] == 404, url
        assert get(addr, '/i18n.js')[2] == b'i18n/fr.js'
        ws(addr, origin='127.0.0.1:1234', status=403).close()
        with ws(addr) as s:
            assert recv(s) == PIN_ASK
            send(s, 'WANT')             # nothing before the door
            send(s, b'N' + token.encode(), 2)
            assert line(p, 'JOINED') == 'JOINED' and recv(s) == GAME
            with ws(addr) as other:
                enter(other, pin, token)
                taken(other)
            for name in ('guest.js', 'ds-worker.js', 'ds-view.js', 'pixel-icons.js', 'pixel-icons.css',
                         'ds-loading.js', 'ds-loading.css', 'menu.ttf', 'title.ttf', 'ds.js', 'ds.wasm', 'zyper.svg'):
                status, headers, _ = get(addr, '/play/' + name)
                assert status == 200, name
                if name.endswith('.ttf'): assert headers['Content-Type'] == 'font/ttf'
                if name == 'ds.wasm': assert headers['Content-Type'] == 'application/wasm'
            # A correct digest by itself cannot bypass transfer consent. Nobody
            # has said YES, so the guest goes and the session waits for the next.
            send(s, 'HAVE ' + DIGEST)
            assert recv(s) == 'ERROR protocol'
            assert line(p, 'LEFT') == 'LEFT'


def come(p, addr, secret):
    """a guest after AGAIN. One that is in before the line is read is told that
    the place is taken, and tries again as the page does."""
    for _ in range(200):
        s = ws(addr)
        enter(s, secret)
        told = recv(s)
        if told == GAME:
            assert line(p, 'JOINED') == 'JOINED'
            return s
        assert told == TAKEN
        s.close()
        time.sleep(0.02)
    raise AssertionError('nobody comes in after AGAIN')


def the_next_guest():
    """One that goes before the host's YES took nothing with it. What the host
    said to it is for nobody else, and nobody comes in before AGAIN."""
    for door in ('new', 'open'):
        with server(door=door) as (p, addr, token, pin, d):
            for stage in ('joined', 'asked', 'late yes'):
                with come(p, addr, pin) as s:
                    if stage != 'joined':
                        send(s, 'WANT')
                        line(p, 'SEND ')
                assert line(p, 'LEFT') == 'LEFT'
                with ws(addr) as early:
                    enter(early, pin, token)
                    taken(early)
                if stage == 'late yes': p.stdin.write(b'YES\n')   # said as the guest went
                p.stdin.write(b'AGAIN\n')
                come(p, addr, token).close()
                assert line(p, 'LEFT') == 'LEFT'
                p.stdin.write(b'AGAIN\n')
            # The next one still has to be told YES
            with come(p, addr, token) as s:
                send(s, 'WANT')
                line(p, 'SEND ')
                assert not select.select([s], [], [], 0.2)[0], 'a YES for the one before was taken for this one'
                p.stdin.write(b'YES\n')
                assert isinstance(recv(s), bytes)
                # Shut from here on, for the key too
                with ws(addr) as other:
                    taken(other)
            line(p, 'ERROR connection')


def slow_phone():
    """A browser that is too slow asks before it joins. The launcher hears of it
    once, only the page may ask, and the invitation is still good."""
    def ask(addr, origin):
        c = http.client.HTTPConnection(addr, timeout=5)
        try:
            c.request('POST', '/play/slow', headers={'Host': addr, **({'Origin': origin} if origin else {})})
            reply = c.getresponse()
            return reply.status, reply.read()
        finally:
            c.close()
    for door in ('new', 'open'):
        with server(door=door) as (p, addr, token, pin, d):
            for other in ('', 'http://zyperos.com', 'http://' + addr + '0'): assert ask(addr, other)[0] == 403
            assert get(addr, '/play/slow')[0] == 404
            for _ in range(2): assert ask(addr, 'http://' + addr) == (200, b'scan' if p.direct else b'slow')
            if p.direct: assert line(p, '') == 'SECURE'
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
    """The direct link answers only a check that the key signed, and it is shut
    from the host's YES to another guest on. A browser joins over it in
    tools/site-guest-check.py."""
    for door in ('new', 'open'):
        with server(door=door) as (p, addr, token, pin, d):
            if not p.direct:
                print('skipped: the DS data channel, usrsctp required')
                return
            port, mark, key = p.direct
            def answer(packet):
                s.sendto(packet, ('127.0.0.1', int(port)))
                return s.recv(2048) if select.select([s], [], [], 0.3)[0] else None
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
                wrong = ('0' if key[0] != '0' else '1') + key[1:]
                hello = bytes([22, 254, 255]) + bytes(8) + b'\0\1' + b'\1'
                for packet in (b'', b'x', os.urandom(300), hello, binding(mark[:8] + ':x', wrong),
                               binding(mark[:8] + ':x', pin or '0000'), binding('0' * 8 + ':x', key)):
                    assert answer(packet) is None, 'an answer to a stranger'
                back = answer(binding(mark[:8] + ':x', key))
                assert back and back[:2] == b'\1\1'
                # A path alone is no guest: the page's own way in is still free.
                with ws(addr) as page:
                    join(p, page, token)
                    send(page, 'WANT')
                    line(p, 'SEND ')
                    assert answer(binding(mark[:8] + ':x', key)), 'the host has not said YES'
                    p.stdin.write(b'YES\n')
                    recv(page)
                    assert answer(binding(mark[:8] + ':x', key)) is None


def kept():
    # On our hotspot every name is ours. An iPhone's check for the internet
    # gets a yes only once its page asked for it, and nobody else's does.
    def check(addr, source=None): return get(addr, '/hotspot-detect.html', 'captive.apple.com', source)
    def others(addr):
        for host, path in (('captive.apple.com', '/'), ('www.apple.com', '/hotspot-detect.html'), ('zyperos.com', '/play/'),
                           ('connectivitycheck.gstatic.com', '/generate_204'), ('www.msftconnecttest.com', '/connecttest.txt')):
            status, headers, _ = get(addr, path, host)
            assert status == 302 and headers['Location'] == f'http://{addr}/play/', host
    # On any other network that check is not ours to answer, whoever asks.
    for door in ('new', 'open'):
        with server(door=door) as (p, addr, token, pin, d):
            if not p.direct: continue
            assert get(addr, '/play/kept/' + p.direct[1][:8])[0] == 204
            assert check(addr)[0] == 302, 'a yes on a network that is not the hotspot'
            with ws(addr) as s: join(p, s, token)       # and no KEPT before it
    with server(door='hotspot') as (p, addr, token, pin, d):
        mark = p.direct[1][:8] if p.direct else '0' * 8
        others(addr)
        for path in ('', '0' * 8, mark[:7], mark + '0', token[:8]):
            status, headers, body = get(addr, '/play/kept/' + path)
            assert status == 204 and not body and 'Location' not in headers, 'the page is left'
            assert check(addr)[0] == 302, 'a yes for a stranger'
        if not p.direct: return
        for _ in range(2):
            assert get(addr, '/play/kept/' + mark)[0] == 204
            status, headers, body = check(addr)
            assert status == 200 and b'<BODY>Success</BODY>' in body and headers['Cache-Control'] == 'no-store'
        assert line(p, 'KEPT') == 'KEPT 127.0.0.1'
        others(addr)
        if sys.platform == 'linux': assert check(addr, ('127.0.0.2', 0))[0] == 302, 'a yes for another phone'
        with ws(addr) as s:
            join(p, s, token)       # the broker's next line is JOINED: one KEPT for two requests
            assert check(addr)[0] == 200, 'a phone in the game loses its network'
            # Nobody else joins the hotspot again for a game that began.
            assert get(addr, '/play/kept/' + mark)[0] == 204
            send(s, 'WANT')
            line(p, 'SEND ')
        line(p, 'LEFT')
    if sys.platform != 'linux':
        print('skipped: two phones on the hotspot, needs Linux loopback')
        return
    with server(door='hotspot') as (p, addr, token, pin, d):
        second = ('127.0.0.2', 0)
        def ask(): assert get(addr, '/play/kept/' + p.direct[1][:8], source=second)[0] == 204
        ask()
        assert line(p, 'KEPT') == 'KEPT 127.0.0.2' and check(addr, second)[0] == 200
        with ws(addr) as s:
            join(p, s, token)
            assert check(addr, second)[0] == 302, 'a yes for a phone that does not play'
            ask()
            assert check(addr, second)[0] == 302, 'a yes while another phone is in'
        # That one went before the host's YES, and a phone is waited for again
        assert line(p, '') == 'LEFT'
        p.stdin.write(b'AGAIN\n')
        come(p, addr, token).close()
        assert line(p, '') == 'LEFT'
        p.stdin.write(b'AGAIN\n')
        for _ in range(200):
            ask()
            if check(addr, second)[0] == 200: break
            time.sleep(0.02)
        assert line(p, '') == 'KEPT 127.0.0.2'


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
                packet = struct.pack('!2sBBBBHQ', b'DS', 3, 0 if length else 4, 1, 255, 0, 9001) + bytes(length)
                send(s, packet, 2)
                assert local.recv(4096) == packet
                back = packet[:4] + b'\0' + packet[5:]
                local.sendall(back)
                assert recv(s) == back
            # A partially received WebSocket packet and an ordinary
            # HTTP visitor must not block the other radio direction.
            cmd = bytes([68, 83, 3, 1, 0, 255, 9, 0]) + bytes(48)
            reply = bytes([68, 83, 3, 2, 1, 0, 9, 1]) + bytes(48)
            ack = bytes([68, 83, 3, 3, 0, 255, 9, 0]) + bytes(48)
            chunk = record(reply, 2)
            s.sendall(chunk[:5])
            local.sendall(cmd)
            assert recv(s) == cmd
            assert get(addr, '/play/ds-view.js')[0] == 200
            s.sendall(chunk[5:] + record(b'test', 9) + record(packet, 2))
            assert local.recv(4096) == reply
            assert recv(s) == b'test'
            assert local.recv(4096) == packet
            local.sendall(ack)
            assert recv(s) == ack
            if zipped:
                still(s)
                send(s, back, 2)  # A web player may not claim the handheld's seat.
                assert recv(s) == 'ERROR protocol'
                assert not local.recv(4096)
            else:
                local.close()
                assert recv(s) == 'ERROR ended'


def default_port():
    with server(default=True) as (p, addr, token, pin, d):
        status, headers, _ = get(addr, '/')
        assert status == 302 and headers['Location'] == '/play/'
        with ws(addr) as s:
            join(p, s, token)


if __name__ == '__main__':
    if '--default' in sys.argv: default_port()
    no_game_url()
    slow_phone()
    data_channel()
    kept()
    the_next_guest()
    room(corrupt=True)
    for zipped in (False, True):
        for decline in (False, True):
            room(zipped, decline)
    print('zypernet ds guest: ok')

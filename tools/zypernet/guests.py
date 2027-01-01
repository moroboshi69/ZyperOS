# SPDX-License-Identifier: GPL-3.0-only
"""A browser guest and what it meets, for web-check.py and stream-check.py:
build-native/zn-feed writes frames into a share file as Diatom does in a game,
and build-native/zypernet serves them on 127.0.0.1, on a port the kernel picks.
The root is the check's own, a stub play page and two i18n files, so nothing
waits on the real page, and the WebSocket client is a few lines over a socket
that mask what they send as a browser does. Each test starts its own two and
kills them when it ends."""
import base64
import contextlib
import hashlib
import http.client
import itertools
import math
import json
import mmap
import os
from pathlib import Path
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import scratch

scratch.programs()             # those it starts end with it

ROOT = Path(__file__).resolve().parents[2]
ZYPERNET = ROOT / 'build-native' / 'zypernet'
FEED = ROOT / 'build-native' / 'zn-feed'
GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11'
EOF = 'eof'

# src/zypernet/gameshare.h
MAGIC = 0x5A4E4753
VERSION = 4
HEAD = 4096
SLOT_BYTES = 640 * 480 * 4
SIZE = HEAD + 3 * SLOT_BYTES
PAD_MASK = 0x01FD
# tools/zypernet/share-check.c holds them
ID_AT, LATEST_AT, FRAME_AT, PLAYERS_AT, BUTTONS_AT, BEAT_AT, GUESTS_AT, SLOT_AT = 8, 24, 28, 32, 36, 40, 44, 48
DEMAND_AT, INPUT_AT, STICK_AT, FLAGS_AT, INTERVAL_AT = 104, 108, 120, 132, 136
AUDIO, VIDEO = 2, 4                       # the demand word's
SESSION = '0123456789abcdef'              # a session's ID, which the launcher makes up

# What the first guest of an NES game is told
FIRST = 'S{"state":"playing","player":2,"buttons":509,"sound":1}'
TAKEN = 'S{"state":"taken"}'
# ...and where it is asked for the key or the PIN first (src/zypernet/web.c)
PIN_ASK = 'S{"state":"pin"}'
CLOSED = 'S{"state":"closed"}'
# A right PIN has the key before its answer: WS.pass_key
IN = b'S{"state":"in","key":"'


def wrong(left):
    return 'S{"state":"wrong","left":%d}' % left


class Fail(Exception):
    pass


def check(cond, what):
    if not cond:
        raise Fail(what)


# The ceiling of a wait for something that is to come: each wait ends as
# soon as it does, so this is only how long a loaded machine may take
# (2026-11-24: on a loaded Mac under make check's parallel run, it once had not
# exited 9 s after its start, for its 5 s rule).
# A wait for something that must not come keeps its own short window.
WAIT = 30


def wait_for(pred, timeout, step=0.01):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        v = pred()
        if v:
            return v
        time.sleep(step)
    return pred()


# ---- the share, as ZyperNet and Diatom see it ----------------------------

class Share:
    def __init__(self, path, write=False):
        with open(path, 'r+b' if write else 'rb') as f:
            self.m = mmap.mmap(f.fileno(), SIZE,
                               access=mmap.ACCESS_WRITE if write else mmap.ACCESS_READ)

    def word(self, off):
        return struct.unpack_from('<I', self.m, off)[0]

    magic = property(lambda s: s.word(0))
    frame = property(lambda s: s.word(FRAME_AT))
    pad = property(lambda s: s.pad_of(0))              # port 1's: player 2's
    beat = property(lambda s: s.word(BEAT_AT))
    guests = property(lambda s: s.word(GUESTS_AT))

    def pad_of(self, k):
        """input[k]'s held buttons, port k + 1's: player k + 2's"""
        return self.word(INPUT_AT + 4 * k) & 0xFFFF

    def slot(self, s):
        seq, w, h, frame = struct.unpack_from('<4I', self.m, SLOT_AT + 16 * s)
        return seq, w, h, frame

    def pixel(self, s, x, y, w):
        at = HEAD + s * SLOT_BYTES + (y * w + x) * 4
        return self.m[at:at + 4]

    def close(self):
        self.m.close()


# ---- the processes -------------------------------------------------------

class Rig:
    """a feed writing the share, and ZyperNet serving it. `door`: who it asks
    for, "open" as on the hotspot and the cable, "new" as on Wi-Fi, or the DOOR
    line of the session before. `session`: its ID, which it says first"""
    count = itertools.count(1)        # next() is one step for the slow tests' threads

    def __init__(self, tmp, args=(), feed=True, share=None, feed_args=(), door='open', bind='127.0.0.1',
                 session=None):
        n = next(Rig.count)
        self.tmp = tmp
        self.share = share or tmp / f'share-{n}'
        self.log = tmp / f'zypernet-{n}.log'
        self.feed = None
        self.p = None
        self.args = list(args)
        self.want_feed = feed
        self.feed_args = list(feed_args)
        self.door, self.bind, self.session = door, bind, session
        self.port = self.key = self.pin = None

    def __enter__(self):
        try:
            if self.want_feed:
                self.feed = subprocess.Popen([str(FEED), '--share', str(self.share), '--fps', '60']
                                             + self.feed_args,
                                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            way = {'open': ['--open', '1'], 'new': []}.get(self.door, ['--again', '1'])
            with open(self.log, 'wb') as log, open(self.said_path, 'wb') as said:
                self.started = time.monotonic()
                self.p = subprocess.Popen([str(ZYPERNET), '--browser', '--bind', self.bind,
                                           '--web', str(self.tmp / 'web'), '--share', str(self.share),
                                           '--port', '0'] + way + self.args +
                                          (['--session', self.session] if self.session else []),
                                          stdin=subprocess.PIPE, stdout=said, stderr=log)
            if self.door not in ('open', 'new'):
                self.p.stdin.write(f'DOOR {self.door}\n'.encode())
                self.p.stdin.flush()
            if self.want_feed:
                self.listening()
        except BaseException:
            self.__exit__()
            raise
        return self

    def __exit__(self, *exc):
        for p in (self.p, self.feed):
            if p and p.poll() is None:
                p.kill()
            if p:
                p.wait()
                if p.stdin:
                    p.stdin.close()
        return False

    @property
    def said_path(self):
        return self.log.with_suffix('.out')

    def said(self):
        """its words to the launcher so far, a line each"""
        return self.said_path.read_text().split('\n')[:-1]

    def listening(self):
        """its port and its door, which are its first two lines, after its session"""
        said = (f'SESSION {self.session}',) if self.session else ()
        lines = wait_for(lambda: (v := self.said())[len(said) + 1:] and v, WAIT)
        check(lines, f'it never said its port and its door: {self.said()}; its log: {self.log.read_text()!r}')
        check(tuple(lines[:len(said)]) == said, f'its first line is {lines[0]!r}, wanted {said}')
        lines = lines[len(said):]
        m = re.fullmatch(r'PORT (\d+)', lines[0])
        check(m, f'its first line is {lines[0]!r}, wanted PORT n')
        self.port = int(m.group(1))
        if self.door == 'open':
            check(lines[1] == 'OPEN', f'with no door its second line is {lines[1]!r}')
        else:
            m = re.fullmatch(r'DOOR ([0-9a-f]{32}) ([0-9]{4}) ([0-5])', lines[1])
            check(m, 'its second line is not DOOR, a key, a PIN and the wrong ones')
            self.key, self.pin, self.wrong = m.group(1), m.group(2), int(m.group(3))
        return self.port

    def door_line(self, wrong=0):
        """what the launcher keeps for the next session of this game"""
        return f'{self.key} {self.pin} {wrong}'

    def end(self):
        """a SIGTERM and its end"""
        self.p.send_signal(signal.SIGTERM)
        return self.p.wait(timeout=WAIT)

    def logged(self, pattern, timeout):
        def find():
            m = re.search(pattern, self.log.read_text(errors='replace'))
            return m.group(1) if m else None
        got = wait_for(find, timeout)
        check(got, f'it never logged /{pattern}/; its log: {self.log.read_text(errors="replace")!r}')
        return got

    def stamps(self, pattern):
        """Every match of `pattern` in the log, each a tuple of its groups:
        its own times (ms since it started), as its lines say them. One
        look: for one that has exited, or lines it wrote before what the
        test waited for"""
        return re.findall(pattern, self.log.read_text(errors='replace'))

    def stamped(self, pattern):
        """stamps(), once the log has `pattern`: a step goes to the share first
        and its line after (src/zypernet/stream.c), so a test that saw the step
        in the share waits for the line too, as it waited for the share"""
        return wait_for(lambda: self.stamps(pattern), WAIT)

    def get(self, path, host=None, headers=None):
        c = http.client.HTTPConnection('127.0.0.1', self.port, timeout=WAIT)
        h = dict(headers or {})
        if host:
            h['Host'] = host
        c.request('GET', path, headers=h)
        r = c.getresponse()
        body = r.read()
        c.close()
        return r.status, {k.lower(): v for k, v in r.getheaders()}, body

    def mapped(self, write=False):
        return Share(self.share, write)


# ---- a WebSocket client, as small as one can be --------------------------

class WS:
    def __init__(self, port, upgrade='websocket', origin='', answer=True):
        """origin '' is the page's own, http://127.0.0.1:PORT; None sends none.
        answer=False sends the request and leaves the 101 to answered()."""
        self.s = socket.create_connection(('127.0.0.1', port), timeout=WAIT)
        self.key = base64.b64encode(os.urandom(16)).decode()
        self.pass_key = None
        if origin == '':
            origin = f'http://127.0.0.1:{port}'
        self.s.sendall((f'GET /play/ws HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\n'
                        + (f'Origin: {origin}\r\n' if origin is not None else '') +
                        f'Upgrade: {upgrade}\r\nConnection: Upgrade\r\n'
                        f'Sec-WebSocket-Key: {self.key}\r\nSec-WebSocket-Version: 13\r\n\r\n').encode())
        self.buf = b''
        if answer:
            self.answered()

    def answered(self):
        """the 101, checked; what came after it is kept for recv"""
        key = self.key
        while b'\r\n\r\n' not in self.buf:
            got = self.s.recv(4096)
            check(got, 'the handshake was cut off')
            self.buf += got
        head, self.buf = self.buf.split(b'\r\n\r\n', 1)
        check(head.startswith(b'HTTP/1.1 101 '), f'the handshake was answered {head[:60]!r}')
        want = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest())
        check(b'Sec-WebSocket-Accept: ' + want in head, f'a wrong Sec-WebSocket-Accept: {head!r}')

    @staticmethod
    def message(op, data):
        mask = os.urandom(4)
        n = len(data)
        head = bytes([0x80 | op]) + (bytes([0x80 | n]) if n < 126 else
                                     bytes([0x80 | 126]) + struct.pack('>H', n))
        return head + mask + bytes(b ^ mask[i & 3] for i, b in enumerate(data))

    def send(self, op, data):
        self.s.sendall(self.message(op, data))

    def ack(self, frame):
        self.send(2, b'A' + struct.pack('<I', frame))

    def pad(self, mask):
        self.send(2, b'P' + struct.pack('<H', mask))

    def sound(self, on):
        self.send(2, b'U' + bytes([on]))

    def pin(self, secret):
        """the PIN, or the key from the code"""
        self.send(2, b'N' + secret.encode())

    def pictures(self, on=True):
        self.send(2, b'V' + bytes([on]))

    def recv(self, timeout):
        """(opcode, payload); None when nothing whole came in time; (EOF, b'') once closed"""
        end = time.monotonic() + timeout
        while True:
            m = self._take()
            if m:
                return m
            left = end - time.monotonic()
            if left <= 0:
                return None
            self.s.settimeout(left)
            try:
                got = self.s.recv(65536)
            except socket.timeout:
                return None
            except (ConnectionResetError, BrokenPipeError):
                return (EOF, b'')
            if not got:
                return (EOF, b'')
            self.buf += got

    def _take(self):
        b = self.buf
        if len(b) < 2:
            return None
        check(not b[1] & 0x80, 'the server masked a frame')
        op, n, at = b[0] & 15, b[1] & 127, 2
        if n == 126:
            if len(b) < 4:
                return None
            n, at = struct.unpack_from('>H', b, 2)[0], 4
        elif n == 127:
            if len(b) < 10:
                return None
            n, at = struct.unpack_from('>Q', b, 2)[0], 10
        if len(b) < at + n:
            return None
        self.buf = b[at + n:]
        return op, b[at:at + n]

    def until(self, want, timeout):
        """the next message of opcode `want`, others skipped and a ping answered,
        as a browser does by itself; None on timeout or EOF"""
        end = time.monotonic() + timeout
        while True:
            m = self.recv(max(0, end - time.monotonic()))
            if m is None or m[0] == EOF:
                return None
            if m[0] == 9 and want != 9:
                self.send(10, m[1])
            if m[0] == want:
                return m[1]

    def status(self, timeout=WAIT):
        t = self.until(1, timeout)
        if t is not None and t.startswith(IN):
            check(self.pass_key is None, 'the key came twice')
            self.pass_key = t[len(IN):-2].decode()
            t = self.until(1, timeout)
        return t.decode() if t is not None else None

    def seated(self, timeout=WAIT):
        """what it is told, and the picture asked for if it plays, as the page does"""
        st = self.status(timeout)
        if st and '"playing"' in st:
            self.pictures()
        return st

    def frame(self, timeout=WAIT, picture=None):
        """the next frame: (flags, w, h, number); into `picture` too when given"""
        f = self.until(2, timeout)
        if f is not None and picture is not None:
            picture.take(f)
        if f is None:
            return None
        check(len(f) >= 10 and f[0] == ord('F'), f'not a frame: {f[:10]!r}')
        return f[1], struct.unpack_from('<H', f, 2)[0], struct.unpack_from('<H', f, 4)[0], \
            struct.unpack_from('<I', f, 6)[0]

    def hung_up(self, timeout=WAIT):
        """the server closed the socket, whatever came before"""
        end = time.monotonic() + timeout
        while True:
            m = self.recv(max(0, end - time.monotonic()))
            if m is None:
                return False
            if m[0] == EOF:
                return True

    def closed_by_server(self, timeout=WAIT):
        """the server's close came, was answered as a browser answers it, and
        the server then hung up"""
        if self.until(8, timeout) is None:
            return False
        self.send(8, struct.pack('>H', 1000))
        return self.hung_up(timeout)

    def close(self):
        self.s.close()


# ---- a guest's picture, as the page unpacks it ---------------------------

def drawn(k):
    """zn-feed's k-th drawn frame (tools/zypernet/feed.c's draw), the share's frame
    k + 1, as rows of 0xRRGGBB"""
    pal = (0x000000, 0x5c94fc, 0x00a800, 0xfcfcfc, 0xd82800, 0xfca044)
    bx, by = k * 2 % (256 - 24), 60 + (k // ((256 - 24) // 2) % 8) * 16
    box = pal[4 + (k // 30) % 2]
    rows = []
    for y in range(240):
        row = [pal[(y // 40) % 4]] * 256
        if by <= y < by + 24:
            row[bx:bx + 24] = [box] * 24
        rows.append(row)
    return rows


class Picture:
    """One guest's frames unpacked in turn (src/zypernet/codec.h): a delta is XORed
    onto the frame before it, so a guest whose chain is not its own unpacks
    a picture that is not the feed's"""

    def __init__(self):
        self.pal, self.idx, self.w, self.h, self.n = [0] * 256, None, 0, 0, 0
        self.wide, self.flags = False, set()

    def take(self, m):
        flags, w, h = m[1], struct.unpack_from('<H', m, 2)[0], struct.unpack_from('<H', m, 4)[0]
        at = 10
        self.flags.add(flags)
        if flags & 2:
            count = struct.unpack_from('<H', m, at)[0]
            at += 2
            for i in range(count):
                self.pal[i] = m[at] << 16 | m[at + 1] << 8 | m[at + 2]
                at += 3
        d = zlib.decompress(m[at:], -15)
        if flags & 12:
            return self.take_moves(flags, w, h, d, struct.unpack_from('<I', m, 6)[0])
        check(len(d) == w * h, f'a frame of {len(d)} indices for {w}x{h}')
        if flags & 1:
            self.idx = bytearray(d)
        else:
            check(self.idx is not None and (w, h) == (self.w, self.h) and not self.wide, 'a delta with no frame before it')
            self.idx = bytearray(a ^ b for a, b in zip(self.idx, d))
        self.w, self.h, self.n, self.wide = w, h, struct.unpack_from('<I', m, 6)[0], False

    def take_moves(self, flags, w, h, d, n):
        """a frame with MOVES (8) or a WIDE one (4), codec.h: the table of
        moves and each 16 x 16 block's, then the pixels, one byte or two"""
        key, wide, moves = flags & 1, bool(flags & 4), flags & 8
        check(not (key and moves) and not (wide and flags & 2), f'flags {flags} do not go together')
        across, at, mv, pick = (w + 15) // 16, 0, [(0, 0)], None
        blocks = across * ((h + 15) // 16)
        if moves:
            nv = d[0]
            check(1 <= nv <= 4, f'a table of {nv} moves')
            mv += [struct.unpack_from('<bb', d, 1 + 2 * k) for k in range(nv - 1)]
            pick = d[2 * nv - 1:2 * nv - 1 + blocks]
            at = 2 * nv - 1 + blocks
        size = 2 if wide else 1
        check(len(d) == at + w * h * size, f'a frame of {len(d)} bytes for {w}x{h}, {size} a pixel, {at} of table')
        px = struct.unpack_from(f'<{w * h}H', d, at) if wide else d[at:]
        if not key:
            check(self.idx is not None and (w, h) == (self.w, self.h) and wide == self.wide,
                  'a frame with moves and no frame of its kind before it')
            last, out = self.idx, [0] * (w * h)
            for y in range(h):
                for bx in range(across):
                    dx, dy = mv[pick[(y // 16) * across + bx]]
                    sy = y + dy
                    for x in range(bx * 16, min(w, bx * 16 + 16)):
                        sx = x + dx
                        p = last[sy * w + sx] if 0 <= sx < w and 0 <= sy < h else 0
                        out[y * w + x] = px[y * w + x] ^ p
            px = out
        self.idx = list(px)
        self.w, self.h, self.n, self.wide = w, h, n, wide

    def colors(self):
        """the newest frame as 0xRRGGBB, a 5-6-5 pixel widened as the handheld widens it"""
        if not self.wide:
            return [self.pal[i] for i in self.idx]
        return [((v >> 11 & 31) << 3 | (v >> 11 & 31) >> 2) << 16 | ((v >> 5 & 63) << 2 | (v >> 5 & 63) >> 4) << 8
                | ((v & 31) << 3 | (v & 31) >> 2) for v in self.idx]

    def is_the_feeds(self):
        """the newest frame unpacked is what the feed drew for its number"""
        if not self.n or (self.w, self.h) != (256, 240):
            return False
        want = drawn(self.n - 1)
        return all([self.pal[i] for i in self.idx[y * 256:(y + 1) * 256]] == want[y] for y in range(240))


def play(ws, picture, frames):
    """`frames` frames to the guest, each unpacked and acked"""
    for _ in range(frames):
        f = ws.frame(picture=picture)
        check(f is not None, 'frames stopped for a guest that acks every one')
        ws.ack(f[3])


@contextlib.contextmanager
def awake(*guests, takes=0.0):
    """each guest acks its frames meanwhile, as a page on a screen does: one
    quiet for a second is asleep, and gives its place to the next from here.
    A guest with its Picture, (ws, picture), unpacks them into it too, for a
    test that goes on with the frames after them. `takes`: the seconds from a
    frame to its ack, a phone's way there and back"""
    stop = threading.Event()

    def page(ws, picture=None):
        while not stop.is_set():
            f = ws.frame(0.1, picture)
            if f is not None:
                time.sleep(takes)
                ws.ack(f[3])
    threads = [threading.Thread(target=page, args=g if isinstance(g, tuple) else (g,)) for g in guests]
    for t in threads:
        t.start()
    try:
        yield
    finally:
        stop.set()
        for t in threads:
            t.join()


# ---- at the door ---------------------------------------------------------

def knock(r, secret):
    """a browser at the door, asked for the PIN, sends `secret`: its socket,
    and what it was told"""
    ws = WS(r.port)
    st = ws.status()
    check(st == PIN_ASK, f'a browser at the door was told {st!r} first, wanted the PIN asked')
    ws.pin(secret)
    return ws, ws.seated()


def turned_away(r, secret, want, what):
    ws, st = knock(r, secret)
    check(st == want, f'{what}: told {st!r}, wanted {want!r}')
    check(ws.closed_by_server(), f'{what}: the socket was not closed')
    ws.close()


# ---- the run -------------------------------------------------------------

def run(fn, tmp, failures, name):
    try:
        fn(tmp)
    except Fail as e:
        failures.append(f'{name}: FAIL: {fn.__name__}: {e}')
    except Exception as e:                  # noqa: BLE001 - any crash is a failure to report
        failures.append(f'{name}: FAIL: {fn.__name__}: {type(e).__name__}: {e}')


def run_all(name, tests, slow):
    """each of `tests` in turn, each of `slow` (5 s or more) in a thread of its own"""
    for p in (ZYPERNET, FEED):
        if not p.exists():
            print(f'{name}: FAIL: {p} is missing (make {p.relative_to(ROOT)})')
            return 1
    tmp = Path(tempfile.mkdtemp(prefix='zn-web-'))
    failures = []
    try:
        (tmp / 'web' / 'play').mkdir(parents=True)
        (tmp / 'web' / 'i18n').mkdir()
        (tmp / 'web' / 'play' / 'index.html').write_text('<!doctype html><p>stub play page</p>\n')
        (tmp / 'web' / 'play' / 'play.js').write_text('// stub\n')
        (tmp / 'web' / 'play' / '.hidden').write_text('no\n')
        (tmp / 'web' / 'secret.txt').write_text('no\n')
        (tmp / 'web' / 'i18n' / 'en.js').write_text("window.I18N = 'en';\n")
        (tmp / 'web' / 'i18n' / 'fr.js').write_text("window.I18N = 'fr';\n")
        threads = [threading.Thread(target=run, args=(t, tmp, failures, name)) for t in slow]
        for t in threads:
            t.start()
        for t in tests:
            run(t, tmp, failures, name)
        for t in threads:
            t.join()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    for f in failures:
        print(f)
    if failures:
        print(f'{name}: {len(failures)} test(s) failed')
        return 1
    print(f'{name}: ok')
    return 0

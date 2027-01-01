#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The browser server (src/zypernet/web.c) and its door (door.c) over real
sockets: make check-zypernet-web. It is one for every system, so what holds here
holds for a Nintendo DS guest too (ds-check.py). What it holds:

  - the page: /play/ is the page, / and a phone's internet check are sent
    there, and so is a name of the handheld's, by its number; /i18n.js is the
    handheld's language or English; /play/theme.css is the handheld's look, or
    empty; /play/host.js says which kind of guest it is; nothing else is served
  - what a phone and a computer ask as they join, each answer to the byte
  - it listens on its one address alone, and the page is never drawn inside
    another site's
  - anything on /play/ws but a WebSocket request is refused, and so is one from
    any Origin but the page's own, or with none
  - every newcomer that has to go is told so, however many come at once
  - the door: a browser is asked first, and has nothing (no frame, no player's
    place, no bit in guests, no pad in the share) until it sends the key or the
    PIN; four wrong PINs are told how many are left, and the fifth closes the
    PIN for everybody, the right one too, and for good; the key still plays, and
    a wrong key counts for nothing; a browser silent for 5 s is closed
  - a browser with the right PIN gets the key, and with it comes back after
    five wrong PINs of somebody else
  - the session after it: the same key and PIN, and the count goes on; a PIN that
    was closed comes back new, the key the same; the next game has a new key,
    and the old one takes none of its tries
  - neither is ever in the log, and with no door an 'N' is a message that the
    page never sends
"""
import base64
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from guests import (CLOSED, PIN_ASK, FIRST, ROOT, TAKEN, WAIT, WS, ZYPERNET, Rig, awake, check, knock, run_all,
                    turned_away, wait_for, wrong)

TESTS, SLOW = [], []


def test(fn):
    TESTS.append(fn)
    return fn


def slow(fn):
    SLOW.append(fn)
    return fn


def another(pin):
    """a PIN that is not this one"""
    return f'{(int(pin) + 1) % 10000:04d}'


@test
def serves_the_page(tmp):
    with Rig(tmp) as r:
        s, h, body = r.get('/play/')
        check(s == 200, f'GET /play/ was {s}')
        check(h.get('content-type', '').startswith('text/html'), f'/play/ is {h.get("content-type")}')
        check(b'stub play page' in body, f'/play/ was not the page: {body[:80]!r}')
        policy = h.get('content-security-policy', '')
        check("frame-ancestors 'none'" in policy and h.get('x-frame-options') == 'DENY',
              f'/play/ may be drawn in another page: CSP {policy!r}, X-Frame-Options {h.get("x-frame-options")!r}')
        check(f"connect-src 'self' ws://127.0.0.1:{r.port};" in policy and "default-src 'self'" in policy,
              f'/play/ may speak to others: {policy!r}')
        s, h, _ = r.get('/play/play.js')
        check(s == 200 and h.get('content-type', '').startswith('text/javascript'),
              f'/play/play.js was {s} {h.get("content-type")}')
        s, _, body = r.get('/play/host.js')
        check(s == 200 and body == b'window.ZYPERNET = { ds: false };\n', f'/play/host.js was {s} {body!r}')
        for path in ('/', '/play'):
            s, h, _ = r.get(path)
            check(s == 302 and h.get('location') == '/play/', f'GET {path} was {s} to {h.get("location")}')
        for path in ('/play/../secret.txt', '/play/.hidden', '/play/nothing.js', '/other', '/ds/', '/play/%2e%2e/secret.txt',
                     '/i18n/en.js', '/play/play.js/'):
            s, _, _ = r.get(path)
            check(s == 404, f'GET {path} was {s}, wanted 404')


@test
def listens_on_its_address(tmp):
    """on the cable the handheld's Wi-Fi may still be on a home or public
    network, and nobody there is to reach it"""
    lsof = shutil.which('lsof')
    if not lsof:
        print('zypernet web: listens_on_its_address skipped: no lsof')
        return
    with Rig(tmp) as r:
        out = subprocess.run([lsof, '-nP', '-a', '-p', str(r.p.pid), '-iTCP', '-sTCP:LISTEN'],
                             capture_output=True, text=True, timeout=30).stdout
        check(f'127.0.0.1:{r.port} (LISTEN)' in out and f'*:{r.port}' not in out,
              f'it listens on {out.strip()!r}, wanted 127.0.0.1:{r.port} alone')


@test
def theme_css_from_the_option(tmp):
    css = b':root { --accent: #ff00ff; }\n'
    file = tmp / 'handheld-theme.css'
    file.write_bytes(css)
    # The file's bytes, as CSS, never cached; the next request after the file
    # changes has the new one
    with Rig(tmp, ['--theme', str(file)]) as r:
        s, h, body = r.get('/play/theme.css')
        check(s == 200 and body == css, f'/play/theme.css was {s} {body!r}')
        check(h.get('content-type', '').startswith('text/css'), f'/play/theme.css is {h.get("content-type")}')
        check('no-cache' in h.get('cache-control', ''), f'/play/theme.css cache-control is {h.get("cache-control")}')
        file.write_bytes(b':root { --accent: #00ff00; }\n')
        s, _, body = r.get('/play/theme.css')
        check(s == 200 and b'#00ff00' in body, f'/play/theme.css after a change was {s} {body!r}')
        file.unlink()
        s, _, body = r.get('/play/theme.css')
        check(s == 200 and body == b'', f'/play/theme.css with the file gone was {s} {body!r}')
    # No option: the page's own colors, whatever lies in its folder
    with Rig(tmp) as r:
        s, _, body = r.get('/play/theme.css')
        check(s == 200 and body == b'', f'/play/theme.css with no --theme was {s} {body!r}')


@test
def i18n_in_the_language(tmp):
    for args, want in (([], b"'en'"), (['--lang', 'fr'], b"'fr'"), (['--lang', 'xx'], b"'en'"),
                       (['--lang', '../../etc'], b"'en'")):
        with Rig(tmp, args) as r:
            s, h, body = r.get('/i18n.js')
            check(s == 200 and h.get('content-type', '').startswith('text/javascript'),
                  f'/i18n.js with {args} was {s} {h.get("content-type")}')
            check(want in body, f'/i18n.js with {args} was {body!r}')


@test
def names_lead_to_the_number(tmp):
    with Rig(tmp) as r:
        for host, path in (('captive.apple.com', '/'), ('captive.apple.com', '/hotspot-detect.html'),
                           ('connectivitycheck.gstatic.com', '/generate_204'), ('zyperos.local', '/play/'),
                           (f'zyperos-2.local:{r.port}', '/'), ('127.0.0.10', '/play/')):
            s, h, _ = r.get(path, host=host)
            check(s == 302 and h.get('location') == f'http://127.0.0.1:{r.port}/play/',
                  f'GET {path} for {host} was {s} to {h.get("location")}')
        for host in ('127.0.0.1', f'127.0.0.1:{r.port}'):
            s, _, _ = r.get('/play/', host=host)
            check(s == 200, f'GET /play/ for {host} was {s}, wanted the page')


def joins(addr, port):
    """tools/fixtures/phone-joins.txt, each part's bytes, as tools/joins.h reads it"""
    parts, here = {}, None
    for line in (ROOT / 'tools' / 'fixtures' / 'phone-joins.txt').read_text().split('\n'):
        if line[:1] in ('[', '#'):
            here = parts.setdefault(line.strip('[]'), [b'', True]) if line[0] == '[' else None
        elif here and line:
            for mark, text in (('@ADDR@', addr), ('@PORT@', str(port)), ('@AT@', addr if port == 80 else f'{addr}:{port}')):
                line = line.replace(mark, text)
            here[0] += line.encode() + (b'\r\n' if here[1] else b'\n')
        elif here and here[1]:
            here[0] += b'\r\n'
            here[1] = False
    return {name: text for name, (text, _) in parts.items()}


@test
def joins_to_the_byte(tmp):
    """What a phone and a computer ask as they join, each answer to the byte"""
    with Rig(tmp) as r:
        parts = joins('127.0.0.1', r.port)
        asked = [n for n in parts if n.startswith('ask ')]
        check(len(asked) == 5, f'the questions are {asked}')
        want = parts['answer guest']
        for name in asked:
            with socket.create_connection(('127.0.0.1', r.port), timeout=WAIT) as s:
                s.sendall(parts[name])
                got = b''
                while len(got) < len(want):
                    more = s.recv(4096)
                    if not more:
                        break
                    got += more
            check(got == want, f'{name}: answered {got!r}, wanted {want!r}')


@test
def handshake_refused(tmp):
    key = base64.b64encode(os.urandom(16)).decode()
    with Rig(tmp) as r:
        ws = {'Upgrade': 'websocket', 'Connection': 'Upgrade', 'Sec-WebSocket-Key': key,
              'Sec-WebSocket-Version': '13', 'Origin': f'http://127.0.0.1:{r.port}'}
        for drop, swap in (('Upgrade', None), ('Sec-WebSocket-Key', None),
                           (None, ('Sec-WebSocket-Version', '8')), (None, ('Upgrade', 'h2c'))):
            h = {k: v for k, v in ws.items() if k != drop}
            if swap:
                h[swap[0]] = swap[1]
            s, _, _ = r.get('/play/ws', headers=h)
            check(s == 400, f'/play/ws without {drop or swap} was {s}, wanted 400')
        for old in ('/p2ws', '/dsws'):
            check(r.get(old, headers=ws)[0] == 404, f'{old} is still there')
        a = WS(r.port, upgrade='WebSocket')
        check(a.status() == FIRST, 'Upgrade: WebSocket (capitals) was not taken')
        a.close()


@test
def origin_checked(tmp):
    """on the cable the laptop has the internet: a site in another of its tabs
    must not take the second player's place or watch the game"""
    key = base64.b64encode(os.urandom(16)).decode()
    with Rig(tmp) as r:
        sh = r.mapped()
        p = r.port
        ws = {'Upgrade': 'websocket', 'Connection': 'Upgrade', 'Sec-WebSocket-Key': key,
              'Sec-WebSocket-Version': '13'}
        for origin in (None, 'null', 'http://evil.example', f'http://evil.example:{p}',
                       'http://127.0.0.1', f'http://127.0.0.1:{p + 1}', f'https://127.0.0.1:{p}',
                       f'http://127.0.0.1:{p}.evil.example', f'http://127.0.0.10:{p}',
                       f'http://127.0.0.1:{p}/', 'http://zyperos.local', f'http://zyperos.local:{p}'):
            h = dict(ws)
            if origin is not None:
                h['Origin'] = origin
            s, _, _ = r.get('/play/ws', headers=h)
            check(s == 403, f'/play/ws with Origin {origin} was {s}, wanted 403')
        # A name that an attacker points here (DNS rebinding) leads to the page
        h = dict(ws, Origin=f'http://evil.example:{p}')
        check(r.get('/play/ws', host=f'evil.example:{p}', headers=h)[0] == 302, 'a name opened the socket')
        check(sh.guests == 0, 'a refused origin became player 2')
        a = WS(p)
        check(a.status() == FIRST, 'the page\'s own origin was not player 2')
        a.close()
        sh.close()


@test
def every_newcomer_is_told(tmp):
    """more newcomers at once than it keeps slots for: each is told it is
    taken before its socket goes"""
    with Rig(tmp) as r:
        a = WS(r.port)
        check(a.seated() == FIRST, 'the first guest was not player 2')
        with awake(a):
            many = [WS(r.port, answer=False) for _ in range(8)]
            for ws in many:
                ws.answered()
            for i, ws in enumerate(many):
                st = ws.status()
                check(st == TAKEN, f'newcomer {i + 1} of {len(many)} was told {st!r}')
                check(ws.hung_up(), f'newcomer {i + 1} was not closed')
        a.close()


@test
def a_crowd_at_the_door(tmp):
    """browsers that say nothing hold every slot at the door: the next one is
    told to come again, and a friend comes in as soon as one goes"""
    with Rig(tmp, door='new') as r:
        many = [WS(r.port) for _ in range(4)]
        for ws in many:
            check(ws.status() == PIN_ASK, 'one of four was not asked')
        late = WS(r.port)
        check(late.status() == TAKEN and late.hung_up(), 'a fifth at the door was not told')
        many.pop().close()
        ws = wait_for(lambda: knocks(r), WAIT)
        check(ws, 'nobody came in after one had gone')
        ws.close()
        for ws in many:
            ws.close()


def knocks(r):
    ws = WS(r.port)
    if ws.status() != PIN_ASK:
        ws.close()
        return None
    ws.pin(r.key)
    return ws if ws.status() == FIRST else None


@test
def door_first(tmp):
    """nothing for a browser at the door until the key or the PIN: then it plays"""
    for secret in ('pin', 'key'):
        with Rig(tmp, door='new') as r:
            sh = r.mapped()
            ws = WS(r.port)
            st = ws.status()
            check(st == PIN_ASK, f'the first thing said was {st!r}, wanted the PIN asked')
            ws.pad(0x0101)
            ws.ack(1)
            ws.send(2, b'K')
            m = ws.recv(1.0)
            check(m is None, f'a browser at the door was sent {m!r}')
            check(sh.guests == 0 and sh.pad == 0,
                  f'a browser at the door has guests {sh.guests} and pad {sh.pad:#06x}')
            ws.pin(getattr(r, secret))
            st = ws.seated()
            check(st == FIRST, f'the right {secret} was told {st!r}')
            check(ws.pass_key == (r.key if secret == 'pin' else None), f'the right {secret} got the key {ws.pass_key!r}')
            check(ws.frame() is not None, f'no frame after the right {secret}')
            check(wait_for(lambda: sh.guests == 1, WAIT), f'guests {sh.guests} after the right {secret}')
            ws.pad(0x0100)
            check(wait_for(lambda: sh.pad == 0x0100, WAIT), f'the pad is {sh.pad:#06x}, wanted 0x0100')
            # A second browser with the right one: the place is taken
            with awake(ws):
                turned_away(r, getattr(r, secret), TAKEN, f'a second browser with the right {secret}')
            ws.close()
            check(wait_for(lambda: sh.guests == 0, WAIT), 'the first left, and is still in guests')
            sh.close()
        log = r.log.read_text(errors='replace')
        check(r.key not in log and not re.search(rf'(?i)pin[^\n]*\b{r.pin}\b', log), 'the key or the PIN is in the log')


@test
def what_came_with_the_pin_counts(tmp):
    """a page that says its PIN, asks for the picture and presses a button in
    one go loses none of it"""
    with Rig(tmp, door='new') as r:
        ws, sh = WS(r.port), r.mapped()
        ws.s.sendall(ws.message(2, b'N' + r.pin.encode()) + ws.message(2, b'V\x01') + ws.message(2, b'P\x01\x00'))
        check(ws.status() == PIN_ASK and ws.status() == FIRST, 'the PIN in one go did not play')
        check(wait_for(lambda: sh.pad == 1, WAIT), 'the button that came with the PIN was lost')
        check(ws.frame() is not None, 'the picture asked for with the PIN never came')
        ws.close()
        sh.close()


@test
def five_wrong_close_the_pin(tmp):
    """five in all, whoever sent them and whatever came between; the key plays on"""
    with Rig(tmp, door='new') as r:
        sh, no = r.mapped(), another(r.pin)
        for left in (4, 3):
            turned_away(r, no, wrong(left), f'a wrong PIN with {left} left')
        # No guess can find the key: one that is wrong counts for nothing
        turned_away(r, '0' * 32, wrong(3), 'a wrong key')
        # ...nor does what is neither, as the page never sends it
        for odd in (r.pin[:3], r.pin + '0', 'abcdef'):
            turned_away(r, odd, wrong(3), f'{len(odd)} characters')
        ws, st = knock(r, r.pin)
        check(st == FIRST, f'the right PIN after two wrong was told {st!r}')
        friend = ws.pass_key
        # It plays while others guess
        with awake(ws):
            for left in (2, 1):
                turned_away(r, no, wrong(left), f'a wrong PIN with {left} left, a friend in between')
            turned_away(r, no, CLOSED, 'the fifth wrong PIN in all')
            for pin in (r.pin, no, r.pin):
                turned_away(r, pin, CLOSED, 'a PIN after the fifth')
            check(sh.guests == 1, 'the guesses took the friend\'s place')
        ws.close()
        check(wait_for(lambda: sh.guests == 0, WAIT), 'the friend left, and is still in guests')
        # The friend typed a PIN, which is closed by now, and has the key
        ws, st = knock(r, friend)
        check(st == FIRST, f'the friend who comes back after the fifth wrong PIN was told {st!r}')
        ws.close()
        words = r.said()[2:]
        check(words == [f'WRONG {n}' for n in range(1, 6)], f'the launcher was told {words}')
        check('no PIN is taken' in r.log.read_text(), 'the log does not say that the PIN is closed')
        sh.close()


@test
def the_session_after_it(tmp):
    """the second player turned off and on again in one game: the same key and
    PIN, so the friend's page comes back, and no new count for a guesser"""
    with Rig(tmp, door='new') as r:
        first = r
        for left in (4, 3):
            turned_away(r, another(r.pin), wrong(left), f'a wrong PIN with {left} left')
        check(r.end() == 0, 'it did not end well')
    with Rig(tmp, door=first.door_line(2)) as r:
        check((r.key, r.pin, r.wrong) == (first.key, first.pin, 2), 'the next session has another key, PIN or count')
        turned_away(r, another(r.pin), wrong(2), 'the third wrong PIN, after a start')
        ws, st = knock(r, r.pin)
        check(st == FIRST, f'the PIN of the session before was told {st!r}')
        ws.close()
    # The next game: a page of this one comes by itself and takes no try
    with Rig(tmp, door='new') as r:
        check(r.key != first.key, 'two games have one key')
        for _ in range(6):
            turned_away(r, first.key, wrong(5), 'the key of the game before')
        turned_away(r, another(r.pin), wrong(4), 'the first wrong PIN of the next game')
    # Closed by then: a new PIN, which nobody has guessed at, and the same key
    with Rig(tmp, door=first.door_line(5)) as r:
        check(r.key == first.key and r.wrong == 0, 'after a closed PIN the key is another one or the count went on')
        ws, st = knock(r, r.key)
        check(st == FIRST, f'the key after a closed PIN was told {st!r}')
        ws.close()
        ws, st = knock(r, r.pin)
        check(st == FIRST or wait_for(lambda: knock(r, r.pin)[1] == FIRST, WAIT), f'the new PIN was told {st!r}')
        ws.close()


@test
def no_door_and_an_n(tmp):
    """with no door the browser plays at once, and an 'N' closes it: the page
    sends one only when it is asked"""
    with Rig(tmp) as r:
        ws = WS(r.port)
        check(ws.status() == FIRST, 'with no door the first guest was not player 2')
        ws.pin('4071')
        check(ws.closed_by_server(), 'an \'N\' that nobody asked for was taken')
        ws.close()


@test
def options_checked(tmp):
    """a door line that is none, two doors at once and a path that is none end it
    before it listens, and nothing of the line is said"""
    key = '0123456789abcdef' * 2
    base = [str(ZYPERNET), '--browser', '--bind', '127.0.0.1', '--web', str(tmp / 'web'), '--port', '0']
    share = ['--share', str(tmp / 'none')]
    for args, line in ((share + ['--again', '1'], f'DOOR {key} 407 0'), (share + ['--again', '1'], f'DOOR {key} 4071 6'),
                       (share + ['--again', '1'], f'DOOR {key[1:]}g 4071 0'), (share + ['--again', '1'], f'{key} 4071 0'),
                       (share + ['--again', '1'], f'DOOR {key} 4071 0 '), (share + ['--again', '1'], ''),
                       (share + ['--open', '1', '--again', '1'], f'DOOR {key} 4071 0'), (['--share', 'none'], ''),
                       ([], ''), (share + ['--pin', '4071'], ''), (share + ['--session', 'short'], ''), (share + ['--open', '0'], '')):
        p = subprocess.run(base + args, input=f'{line}\n'.encode(), capture_output=True, timeout=WAIT)
        check(p.returncode == 1 and p.stdout == b'ERROR config\n' and b'4071' not in p.stderr,
              f'{args} with a line of {len(line)} was taken: {p.returncode} {p.stdout!r}')


@slow
def door_silence(tmp):
    """a browser that says nothing at the door is closed after 5 s, and the
    next one is asked as the first was"""
    with Rig(tmp, door='new') as r:
        t0 = time.monotonic()
        ws = WS(r.port)
        check(ws.status() == PIN_ASK, 'the PIN was not asked')
        check(ws.closed_by_server(WAIT), 'a browser silent at the door was never closed')
        took = time.monotonic() - t0
        check(took >= 4.9, f'a browser silent at the door was closed after {took:.1f} s, wanted 5')
        ws.close()
        ws, st = knock(r, r.pin)
        check(st == FIRST, f'the next browser with the right PIN was told {st!r}')
        ws.close()


if __name__ == '__main__':
    sys.exit(run_all('zypernet web', TESTS, SLOW))

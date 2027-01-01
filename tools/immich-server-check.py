#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-immich-server: the launcher's side of Immich against a stand-in for
its server (DESIGN.md 11.68, "Immich").

build-native/immichd-check is the real code (src/immichd.c, src/immichpics.c)
with the real curl; tools/immich-fake.py is the server, stricter than
Immich's own, on 127.0.0.1, its accounts made up. What is held:

  - the sign-in: the key has the seven rights and no others, the session is
    out again, and what a server says no with is told apart; one that failed
    leaves nothing on the handheld, and a key that could not be taken back is
    taken back at the next chance, the launcher's end or a power cut between;
  - the backup: 200 files, each there once, the oldest first, in the album
    ZyperOS, with their words and their time; a second run sends none; the
    power gone at every step of it loses nothing and doubles nothing; another
    account's card is not sent until the player says so; a key taken away
    stops it and a new sign-in goes on; a file refused is left, and three in a
    row end the run; an answer cut short, a server that is slow, an album
    deleted meanwhile; it waits while the screen is recorded, and says so; and nothing at
    all is asked while a game runs, on a battery
    under 10%, or by a handheld that never connected;
  - the key: on no command line, in no log, in no dump, in no file but the
    settings, in none of Sync's groups, and never sent on after a redirect;
  - the photos: a page at a time, the newest first, their pictures kept, and
    only the kept ones with no network; a server that makes its larger
    ones WebP, kept as JPEG; and one whose picture has no end.

    python3 tools/immich-server-check.py [NAME...]    (make check-immich-server)
"""
import contextlib
import hashlib
import importlib.machinery
import importlib.util
import json
import os
import re
import sqlite3
import stat
import subprocess
import sys
import threading
import time
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import scratch  # noqa: E402

BIN = ROOT / 'build-native/immichd-check'
SAM = ('sam@example.com', 'correct horse')
KIM = ('kim@example.com', 'battery staple')

oks, fails = 0, []


MESH = '100.101.102.103'        # the stand-in's address inside a private network


def check(ok, what):
    global oks
    if ok:
        oks += 1
    else:
        fails.append(what)
        print('  FAIL ' + what)
    return ok


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    sys.dont_write_bytecode = True
    loader.exec_module(mod)
    return mod


class Bench:
    """One server, and handhelds of its own"""

    def __init__(self):
        self.tmp = Path(scratch.folder('zyperos-immich-server-'))
        self.fake = module('immich_fake', ROOT / 'tools/immich-fake.py')
        self.srv, self.port = self.fake.start()
        self.url = f'http://127.0.0.1:{self.port}'
        self.n = 0
        self.argv, self.modes = self.tmp / 'argv', self.tmp / 'modes'
        self.argv.mkdir()
        self.modes.mkdir()
        # curl, its command line and its config's mode noted first, each in a small file by the
        # process: the launcher bounds what a curl may write (RLIMIT_FSIZE), and Linux ends a shell
        # whose line would make one long log pass that
        self.curl = self.tmp / 'curl'
        self.curl.write_text('#!/bin/sh\n'
                             f'echo "$# $*" >> {self.argv}/$$\n'
                             f'ls -l "$2" >> {self.modes}/$$\n'
                             # The stand-in inside a private network: what is sent to MESH is noted
                             # with the interface it may leave by, and goes to the stand-in
                             f'if grep -q "^url = .*//{MESH}[:/]" "$2"; then\n'
                             f'  grep -c "^url = " "$2" >> {self.tmp}/mesh.log\n'
                             f'  grep "^interface = " "$2" >> {self.tmp}/mesh.log || echo none >> {self.tmp}/mesh.log\n'
                             f'  sed -i.was -e "s#//{MESH}#//127.0.0.1#" -e "/^interface = /d" "$2"; rm -f "$2.was"\n'
                             # A device's name there: the address that curl is handed for it is
                             # noted, and with none it would have asked a name server
                             'elif grep -q "^url = .*//nas[.]nord[:/]" "$2"; then\n'
                             f'  grep "^interface = " "$2" >> {self.tmp}/names.log || echo any way >> {self.tmp}/names.log\n'
                             f'  grep "^resolve = " "$2" >> {self.tmp}/names.log || {{ echo A NAME SERVER >> {self.tmp}/names.log; exit 6; }}\n'
                             '  sed -i.was -e "s#^\\(resolve = .*:[0-9]*:\\).*#\\1127.0.0.1\\"#" -e "/^interface = /d" "$2"; rm -f "$2.was"\n'
                             f'elif grep -q "^interface = " "$2"; then echo stray >> {self.tmp}/mesh.log\n'
                             'fi\n'
                             'exec /usr/bin/curl "$@"\n')
        self.curl.chmod(0o755)
        (self.tmp / 'mesh.log').write_text('')
        (self.tmp / 'names.log').write_text('')
        self.mesh = f'http://{MESH}:{self.port}'
        self.said = ''        # everything every run printed or logged
        self.logged = ''      # and what of it goes to the launcher's log, which the log pack takes
        self.heard = []       # what a server on another address was asked: nothing, ever
        other = type('Other', (BaseHTTPRequestHandler,), {'log_message': lambda *a: None})
        for m in ('GET', 'POST', 'PUT', 'DELETE'):
            setattr(other, 'do_' + m, lambda s: (self.heard.append(s.path), s.send_response(200), s.end_headers()))
        srv = ThreadingHTTPServer(('127.0.0.1', 0), other)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        self.other = f'http://127.0.0.1:{srv.server_address[1]}'
        self.home = self.tmp / 'home'
        self.home.mkdir()
        (self.home / '.curlrc').write_text(f'proxy = {self.other}\n')
        self.reached = self.tmp / 'reached'   # made as a request answered slowly is here

    def noted(self, where):
        return [line for p in where.iterdir() for line in p.read_text().splitlines()]

    def ran(self, argv, env):
        """The run, to its end. One that stands still is ended: no request for four minutes, or more
        requests than any part has. Never for how long it takes, which is the computer's to say"""
        def asked():
            return sum(1 for _ in self.argv.iterdir())
        p = subprocess.Popen(argv, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        first = last = asked()
        still = 0
        while True:
            try:
                out, err = p.communicate(timeout=10)
                return subprocess.CompletedProcess(argv, p.returncode, out, err)
            except subprocess.TimeoutExpired:
                n = asked()
                still = 0 if n != last else still + 10
                last = n
                if still >= 240 or n - first > 5000:
                    p.kill()
                    p.communicate()
                    raise

    def set(self, **k):
        urllib.request.urlopen(urllib.request.Request(f'{self.url}/_fake/set', json.dumps(k).encode(), method='POST')).read()

    def state(self):
        return json.loads(urllib.request.urlopen(f'{self.url}/_fake/state').read())

    def handheld(self, files=(), card=None):
        """A card with these files, and a handheld's own folder"""
        self.n += 1
        h = Handheld(self, self.tmp / f'h{self.n}', card)
        for path, data in files:
            p = h.card / path
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(data)
        return h


class Handheld:
    def __init__(self, bench, root, card):
        self.b, self.card, self.user = bench, card or root / 'card', root / 'user'
        self.cut = False
        self.card.mkdir(parents=True, exist_ok=True)
        self.user.mkdir(parents=True)

    def run(self, *words, cut=0, ok=True):
        env = dict(os.environ, IMMICH_CURL=str(self.b.curl), TZ='America/Sao_Paulo')
        env.pop('http_proxy', None)
        # A .curlrc that would send everything elsewhere: curl is told to read none
        env['CURL_HOME'] = env['HOME'] = str(self.b.home)
        env['IMMICH_REACHED'] = str(self.b.reached)
        self.b.reached.unlink(missing_ok=True)
        if cut:
            env['IMMICH_CUT'] = str(cut)
        r = self.b.ran([str(BIN), str(self.card), str(self.user), *map(str, words)], env)
        self.log = r.stderr
        self.b.said += r.stdout + r.stderr
        self.b.logged += r.stderr
        self.code = r.returncode
        if ok and r.returncode != 0:
            check(False, f'{words[:3]} ended with {r.returncode}: {r.stdout[-300:]} {r.stderr[-300:]}')
        # A run the power ended leaves what it had in memory's own folder
        for x in self.user.glob('*.xmp'):
            if ok and not self.cut:
                check(False, f'{words[:3]} left {x.name}')
        self.cut = self.cut or bool(cut)
        return r.stdout

    def join(self, who=SAM, show='all'):
        return self.run('signin', self.b.url, *who, 'connect', show, 'wait')

    def lines(self):
        p = self.card / '.album/backup.txt'
        return p.read_text().split('\n') if p.exists() else []

    def settings(self):
        with contextlib.closing(sqlite3.connect(self.user / 'zyperos.db')) as d, d:
            return dict(d.execute("select key, value from settings where key like 'immich.%'"))


def shots(n, system='SNES', game='Super Metroid (USA)', day=1, ext='png'):
    return [(f'Screenshots/{system}/{game} 2026-{1 + day // 28:02d}-{1 + day % 28:02d} {k // 3600:02d}.{k // 60 % 60:02d}.{k % 60:02d}.{ext}',
             b'\x89PNG' + f'{system}{game}{day}{k}'.encode() * 9) for k in range(n)]


def sent(st):
    return [a for a in st['asked'] if a['on'] == 'POST /assets']


def once(b, h, n, what):
    """Every file of the card there once, in the album once, and with its line"""
    st = b.state()
    want = {hashlib.sha1(p.read_bytes()).hexdigest(): p.name for p in h.card.glob('Screenshots/*/*') if p.suffix in ('.png', '.mp4') and p.name[0] != '.'}
    got = [a['sha'] for a in st['assets']]
    album = [a for a in st['albums'] if a['name'] == 'ZyperOS']
    check(sorted(got) == sorted(want) and len(want) == n, f'{what}: {len(set(got))} of {n} files there, {len(got) - len(set(got))} twice')
    check(len(album) == 1 and sorted(album[0]['assets']) == sorted(a['id'] for a in st['assets']), f'{what}: every one in the one album, once')
    lines = [x for x in h.lines()[1:] if x]
    check(len(lines) == n and len(set(lines)) == n, f'{what}: {len(lines)} lines for {n} files')


# ---- the parts -------------------------------------------------------------


def never(b):
    """A handheld that never connected"""
    b.set(reset=True, photos=3)
    h = b.handheld(shots(3))
    out = h.run('net', 1, 'look', 'now', 'game', 0, 'wait', 'threads')
    check('threads: 0 0 0' in out and 'status: off' in out, 'never connected: no thread')
    check(b.state()['asked'] == [] and not b.noted(b.argv), 'never connected: no request, no curl')
    check(not (h.card / '.album').exists() and not (h.user / 'album').exists() and not h.settings(), 'never connected: no file, no setting')


def sign_in(b):
    b.set(reset=True, photos=30)
    h = b.handheld()
    out = h.run('signin', b.url, *SAM, 'connect', 'all')
    st = b.state()
    check('signin: done' in out and 'account: Sam, 30 photos, 3 albums' in out and 'connect: kept' in out and 'password: wiped' in out, f'signed in: {out}')
    key = st['keys'][0]
    check(sorted(key['permissions']) == sorted(['asset.read', 'asset.view', 'asset.upload', 'album.read', 'album.create', 'albumAsset.create', 'apiKey.delete']),
          f'the key\'s rights: {key["permissions"]}')
    check(key['name'] == 'ZyperOS, Pixel 2 7F2A' and st['sessions'] == 0, 'its name is the handheld\'s, and the session is out again')
    db = h.settings()
    check(db['immich.key'] == key['secret'] and db['immich.show'] == 'all', 'the key is in the handheld\'s settings')
    raw = (h.user / 'zyperos.db').read_bytes()
    check(SAM[1].encode() not in raw and SAM[0].encode() not in raw, 'the password is not, nor the email')
    check(stat.S_IMODE((h.user / 'zyperos.db').stat().st_mode) == 0o600, 'only the launcher reads them')
    check(not any(a.get('bad') for a in st['asked']), f'no request the server\'s schema does not have: {[a for a in st["asked"] if a.get("bad")]}')
    out = h.run('dump')
    check(key['secret'] not in out and 'immich.key       [hidden, 43 characters]' in out, 'a dump counts the key and never says it')
    check(out.count(': never') == 6 and 'IN A GROUP' not in out, 'in none of Sync\'s groups, its accounts\' too')
    # Not Now: the account is kept and nothing of the card goes, not at
    # once, not at a later start, and Back Up Now is not on either, till
    # Back Up Screenshots is
    b.set(reset=True)
    n = b.handheld(shots(3))
    out = n.run('net', 1, 'signin', b.url, *SAM, 'to-send', 'answer', 0, 'connect', 'all', 'wait')
    check('to-send: 3\n' in out, f'a new account: three to send, said before anything is: {out}')
    out += n.run('net', 1, 'wait')
    st = b.state()
    check('connect: kept' in out and 'status: off' in out and st['assets'] == [] and int(n.settings()['immich.backup']) == 0
          and not (n.card / '.album/backup.txt').exists(), f'Not Now: connected, and nothing sent: {out} {st["assets"]}')
    check(not any(a['on'].startswith(('POST /assets', 'POST /albums', 'PUT /albums')) for a in st['asked']), f'nor asked about: {[a["on"] for a in st["asked"]]}')
    # Signed in again with it off: it stays off, whatever is said
    out = n.run('net', 1, 'signin', b.url, *SAM, 'to-send', 'answer', 1, 'connect', 'all', 'wait')
    check('to-send: -1\n' in out, f'the account that is on: not asked again: {out}')
    check(b.state()['assets'] == [] and int(n.settings()['immich.backup']) == 0, f'signed in again: off as it was: {out}')
    out = n.run('net', 1, 'backup', 1, 'wait')
    check(len(b.state()['assets']) == 3 and 'status: done 0' in out, f'turned on: all three go: {out}')
    b.set(reset=True)
    h = b.handheld(shots(3))
    h.run('signin', b.url, *SAM, 'connect', 'all')
    # Signed in again: the key it had goes
    h.run('signin', b.url, *SAM, 'connect', 'all', 'job')
    keys = b.state()['keys']
    check(len(keys) == 1 and keys[0]['secret'] != key['secret'], f'a new sign-in takes the old key away: {len(keys)} keys')
    h.run('signin', b.url, *SAM, 'drop')
    check(len(b.state()['keys']) == 1, 'B after the sign-in takes the new key back, and leaves the old')


def waiting(h):
    """The keys that wait to be taken back, as the settings have them"""
    return [v.split('\n') for k, v in sorted(h.settings().items()) if k.startswith('immich.back.')]


def undone(b, h, what):
    """The next start takes back what the one before it could not. A key whose answer never came is
    nobody's, this handheld's neither: the next sign-in finds it by its name"""
    had = waiting(h)
    h.run('net', 1, 'wait')
    if had and had[0][3]:
        check(b.state()['keys'] == [] and not h.settings(), f'{what}: the next start takes the key back: {h.log[-200:]}')
    else:
        h.run('signin', b.url, *SAM, 'drop')


def taken_back(b):
    """A key that could not be taken back when its sign-in ended: written down, and gone at the next chance"""
    gone = [{'on': 'DELETE /api-keys/{id}', 'how': 'drop'}]
    b.set(reset=True, fail=[dict(f) for f in gone])
    h = b.handheld()
    h.run('signin', b.url, *SAM, 'drop')
    key = b.state()['keys'][0]
    check([w[3] for w in waiting(h)] == [key['secret']], 'the server did not answer: the key is written down')
    check(stat.S_IMODE((h.user / 'zyperos.db').stat().st_mode) == 0o600, 'where the account\'s own is, for the launcher alone')
    out = h.run('dump')
    check(key['secret'] not in out + h.log and b.url not in out and 'immich.back.0.key [hidden, ' in out, f'a dump counts it and never says it: {out[:300]}')
    b.set(asked=[])
    h.run('wifi', 'Cafe', 'net', 1, 'wait')
    check(b.state()['asked'] == [] and len(waiting(h)) == 1, 'on another Wi-Fi the server is asked nothing, and the key waits')
    # Another sign-in, left in its turn, that cannot remove the first one either: neither is lost
    b.set(fail=[dict(f) for f in gone])
    h.run('signin', b.url, *SAM, 'drop')
    st = b.state()
    check(len(st['keys']) == 2 and sorted(w[3] for w in waiting(h)) == sorted(k['secret'] for k in st['keys']), f'two of them wait: {len(waiting(h))}')
    # And one that is kept: the others go, and it stays
    b.set(fail=[])
    h.run('signin', b.url, *SAM, 'connect', 'all')
    own = h.settings()['immich.key']
    h.run('net', 1, 'wait')
    check([k['secret'] for k in b.state()['keys']] == [own] and not waiting(h) and h.settings()['immich.key'] == own, 'the next start takes both back, and leaves the account\'s own')
    raw = b''.join(p.read_bytes() for p in h.user.glob('zyperos.db*'))
    check(key['secret'].encode() not in raw, 'and nothing of them is on the handheld')
    # The power went between the two writes of a sign-in that was kept: the account's own stays
    with contextlib.closing(sqlite3.connect(h.user / 'zyperos.db')) as d, d:
        d.execute('insert into settings (key, value) values (?, ?)', ('immich.back.3.key', '\n'.join((b.url, '', b.state()['keys'][0]['id'], own, '', 'Home'))))
    check(len(waiting(h)) == 1, 'the account\'s own key, written down as one to be taken back too')
    h.run('net', 1, 'wait')
    check([k['secret'] for k in b.state()['keys']] == [own] and not waiting(h) and h.settings()['immich.key'] == own, 'is the account\'s, and stays')
    # Begun on a network with no name: another with none is not known to be that one
    b.set(reset=True, fail=[dict(f) for f in gone])
    h = b.handheld()
    h.run('wifi', '', 'signin', b.url, *SAM, 'drop')
    b.set(fail=[], asked=[])
    h.run('wifi', '', 'net', 1, 'wait')
    check(b.state()['asked'] == [] and len(waiting(h)) == 1, 'left on a network with no name: on another with none the server is sent nothing')
    h.run('signin', b.url, *SAM, 'drop')
    check(b.state()['keys'] == [] and not h.settings(), 'and the next sign-in there removes it')
    # Called something else in Immich meanwhile: it is that key all the same. And not forgotten before the server says it is gone
    b.set(reset=True, fail=[dict(f) for f in gone])
    h = b.handheld()
    h.run('wifi', '', 'signin', b.url, *SAM, 'drop')
    for k in b.fake.W.keys.values():
        k['name'] = 'Renamed'
    h.run('signin', b.url, *SAM, 'connect', 'all')
    check(any(k['name'] == 'Renamed' for k in b.state()['keys']) and len(waiting(h)) == 1, 'renamed there, and the server does not say it is gone: it waits on')
    b.set(fail=[])
    h.run('signin', b.url, *SAM, 'drop')
    check([k['secret'] for k in b.state()['keys']] == [h.settings()['immich.key']] and not waiting(h), 'and the next sign-in removes it, by its id')
    # The server is off then too: it waits on, and a later network finds it
    b.set(reset=True, fail=[dict(f) for f in gone])
    h = b.handheld()
    h.run('signin', b.url, *SAM, 'drop')
    b.set(fail=[{'on': 'GET /server/version', 'how': 'drop'}])
    h.run('net', 1, 'wait')
    check(len(b.state()['keys']) == 1 and len(waiting(h)) == 1, 'the server is off at the next start: the key waits on')
    b.set(fail=[])
    h.run('net', 1, 'wait')
    check(b.state()['keys'] == [] and not h.settings(), 'and goes at the one after')
    # The power goes at each step of a sign-in
    k = 1
    while True:
        b.set(reset=True)
        h = b.handheld()
        h.run('signin', b.url, *SAM, 'connect', 'none', cut=k, ok=False)
        if h.code == 0:
            break
        undone(b, h, f'cut at step {k}')
        own = [h.settings()['immich.key']] if 'immich.key' in h.settings() else []
        check([x['secret'] for x in b.state()['keys']] == own and not waiting(h), f'the power went at step {k}: no key is left that this handheld does not have')
        k += 1
        if k > 60:
            check(False, 'a sign-in has more than 60 steps')
            break
    check(k > 12, f'the power went at {k - 1} steps of a sign-in')


def left(b):
    """The player leaves, or the launcher ends, at each step of a sign-in: no key stays on the server that no handheld has"""
    for how in ('leave-at', 'quit-at'):
        for slow in ([], [{'on': 'POST /api-keys', 'how': 'slow'}]):
            k = 1
            while True:
                b.set(reset=True, fail=[dict(f) for f in slow])
                h = b.handheld()
                out = h.run(how, k, 'signin', b.url, *SAM)
                st = b.state()
                # The launcher's end waits for a server a moment and no longer, so how far that
                # comes is the server's and the computer's to say: what it did not reach, it says
                late = how == 'quit-at' and 'the launcher ended before the server said' in h.log
                check(st['sessions'] == 0 or k < 7 or late, f'{how} {k}: the session is out again')
                if how == 'quit-at' and (st['keys'] or h.settings()):
                    undone(b, h, f'{how} {k}{" (slow)" if slow else ""}')
                    st = b.state()
                check(st['keys'] == [] and not h.settings(), f'{how} {k}{" (slow)" if slow else ""}: {len(st["keys"])} keys are left: {out.splitlines()[0]}')
                if 'no such step' in out:
                    break
                k += 1
            check(k > 12, f'{how}: a sign-in has {k - 1} steps')
    # The key was made, and its answer never came
    for how in ('cut', 'cut-after'):
        b.set(reset=True, fail=[{'on': 'POST /api-keys', 'how': how}])
        out = b.handheld().run('signin', b.url, *SAM)
        check('signin: no-answer' in out and b.state()['keys'] == [], f'an answer that never came ({how}): the key it was about is off the server')
    # Nobody there to take it back: said, and not which
    b.set(reset=True, fail=[{'on': 'DELETE /api-keys/{id}', 'how': 'drop'}])
    h = b.handheld()
    h.run('signin', b.url, *SAM, 'drop')
    key = b.state()['keys'][0]
    check('"ZyperOS, Pixel 2 7F2A" is still on the server' in h.log and key['secret'] not in h.log, f'a key that could not be taken back is said in the log, by its name: {h.log[-200:]}')
    # Signed in again and left: the account's own key stays
    b.set(reset=True)
    h = b.handheld()
    h.run('signin', b.url, *SAM, 'connect', 'all')
    own = b.state()['keys']
    h.run('leave-at', 6, 'signin', b.url, *SAM)
    h.run('signin', b.url, *SAM, 'drop')
    check(b.state()['keys'] == own and h.settings()['immich.key'] == own[0]['secret'], 'a second sign-in left: the account\'s own key is as it was')


def refusals(b):
    b.set(reset=True)
    old, now = b.handheld(), {}
    page = ThreadingHTTPServer(('127.0.0.1', 0), type('Page', (BaseHTTPRequestHandler,), {
        'do_GET': lambda s: (s.send_response(200), s.end_headers(), s.wfile.write(b'<html>A printer</html>')), 'log_message': lambda *a: None}))
    threading.Thread(target=page.serve_forever, daemon=True).start()
    closed = 'http://127.0.0.1:9'
    for what, url, who, fail, want in [
            ('a wrong password', b.url, ('sam@example.com', 'wrong'), [], 'wrong'),
            ('an email that is none', b.url, ('sam', 'correct horse'), [], 'wrong'),
            ('nobody there', closed, SAM, [], 'no-answer'),
            ('a printer', f'http://127.0.0.1:{page.server_address[1]}', SAM, [], 'not-immich'),
            ('no lock where one was typed', b.url.replace('http:', 'https:'), SAM, [], 'bad-lock'),
            ('a server that breaks at the sign-in', b.url, SAM, [{'on': 'POST /auth/login', 'how': 500}], 'refused'),
            ('one that will make no key', b.url, SAM, [{'on': 'POST /api-keys', 'how': 403}], 'refused'),
            ('an answer cut in the middle of the token', b.url, SAM, [{'on': 'POST /auth/login', 'how': 'cut'}], 'no-answer'),
            ('an answer cut in the middle of the key', b.url, SAM, [{'on': 'POST /api-keys', 'how': 'cut'}], 'no-answer'),
            ('a sign-in sent elsewhere', b.url, SAM, [{'on': 'POST /auth/login', 'how': 'redirect'}], 'refused'),
            ('a sign-in sent to another server', b.url, SAM, [{'on': 'POST /auth/login', 'how': 'other-host'}], 'refused'),
            ('a greeting sent to another server', b.url, SAM, [{'on': 'GET /server/ping', 'how': 'other-host'}], 'not-immich'),
            ('a hotspot\'s page for the greeting', b.url, SAM, [{'on': 'GET /server/ping', 'how': 'html'}], 'not-immich'),
            ('a page in place of the token', b.url, SAM, [{'on': 'POST /auth/login', 'how': 'html'}], 'refused'),
            ('a token said to be shorter than it is', b.url, SAM, [{'on': 'POST /auth/login', 'how': 'short-length'}], 'refused'),
            ('a token said to be a terabyte', b.url, SAM, [{'on': 'POST /auth/login', 'how': 'huge-length'}], 'no-answer'),
            ('a token with no end', b.url, SAM, [{'on': 'POST /auth/login', 'how': 'endless'}], 'no-answer'),
            ('a key said to be shorter than it is', b.url, SAM, [{'on': 'POST /api-keys', 'how': 'short-length'}], 'refused'),
            ('a key that is none', b.url, SAM, [{'on': 'POST /api-keys', 'how': 'liar'}], 'refused')]:
        b.set(fail=fail, other=b.other)
        out = old.run('signin', url, *who, 'connect', 'all', 'threads')
        check(f'signin: {want}\n' in out and 'NOT KEPT' in out and 'password: wiped' in out, f'{what}: {want}, not [{out.splitlines()[0]}]')
        check(not old.settings(), f'{what}: nothing was changed')
    b.set(fail=[], version='1.144.1', asked=[])
    check('signin: old' in old.run('signin', b.url, *SAM), 'a server older than 2.0.0 is said to be')
    check(not any(a['on'] == 'POST /auth/login' for a in b.state()['asked']), 'and is sent no password')
    st = b.state()
    check(not any(a['on'] == 'ELSEWHERE' for a in st['asked']), 'no redirect was followed with a password')
    check(st['sessions'] <= 3, f'the sessions are out again, but for one whose token never came: {st["sessions"]}')
    check(st['keys'] == [], f'and no key is left: {len(st["keys"])}')
    check(b.heard == [], f'the other server heard nothing: {b.heard}')


def backup(b, version='4.0.1', most=150):
    b.set(reset=True, version=version)
    files = shots(most) + shots(30, 'PlayStation', 'Pok\u00e9mon "Snap" & <Friends>; a, b (USA)'.replace('"', '').replace('<', '').replace('>', ''), 40) + \
        shots(19, 'SNES', 'Super Metroid (USA)', 60, 'mp4') + shots(1, 'ZyperOS', 'ZyperOS', 80)
    h = b.handheld(files + [('Pictures/Mine.png', b'x'), ('.album/deleted/Screenshots/SNES/Gone 2026-11-20 09.12.40.png', b'x'), ('Screenshots/SNES/._a.png', b'x')])
    out = h.join()
    check('status: done 0' in out, f'{version}: {len(files)} files backed up: {out.splitlines()[-1]}')
    n = len(files)
    once(b, h, n, version)
    st = b.state()
    check(not any(a.get('bad') for a in st['asked']), f'{version}: no request outside its schema: {[a for a in st["asked"] if a.get("bad")][:2]}')
    check(st['order'] == [p.rsplit('/', 1)[1] for p, _ in sorted(files, key=lambda f: f[0][-23:-4])], f'{version}: the oldest first')
    a = next(x for x in st['assets'] if x['name'].startswith('Super') and x['name'].endswith('.png'))
    check(a['about'] == 'Super Metroid \u00b7 Super Nintendo', f'{version}: its words: [{a["about"]}]')
    t = a['name'][-23:-4]
    check(a['taken'] == t.replace(' ', 'T').replace('.', ':') + '-03:00', f'{version}: the time in its name, in the handheld\'s zone: {a["taken"]}')
    check(a['at'][11:13] == f'{(int(t[11:13]) + 3) % 24:02d}', f'{version}: and in UTC: {a["at"]}')
    p = next(x for x in st['assets'] if x['name'].startswith('Pok'))
    check(p['about'] == 'Pok\u00e9mon Snap & Friends; a, b \u00b7 PlayStation' and p['name'].startswith('Pok\u00e9mon Snap & Friends; a, b (USA) '), f'{version}: a name with every mark in it: {p["name"]} {p["about"]}')
    check(sum(x['type'] == 'VIDEO' for x in st['assets']) == 19, f'{version}: recordings are videos')
    check(h.lines()[0].split()[:2] == ['immich', st['users'][0]['id']], f'{version}: the list says whose it is')
    b.set(asked=[])
    out = h.run('net', 1, 'wait', 'look', 'wait', 'now', 'wait')
    st = b.state()
    check('status: done 0' in out and not sent(st) and not any('bulk' in a['on'] for a in st['asked']), f'{version}: a second run sends none, and asks for none: {st["asked"][:3]}')
    # A second handheld, the same pictures and no list
    h2 = b.handheld(files[:5])
    out = h2.join()
    check('status: done 0' in out and not sent(b.state()) and len(h2.lines()) == 7, f'{version}: a file the server has is not sent again by another handheld')
    check(len(b.state()['assets']) == n, f'{version}: still {n}')


def oldest(b):
    backup(b, '2.0.0', 10)


def cuts(b):
    """The power gone at each step of a run of six files, then a run to the end"""
    b.set(reset=True)
    k, worst = 1, 0
    while True:
        b.set(reset=True)
        h = b.handheld(shots(5) + shots(1, 'GB', 'Tetris (World)', 3, 'mp4'))
        h.run('signin', b.url, *SAM, 'connect', 'none', 'net', 0, 'wait')
        h.run('net', 1, 'wait', cut=k, ok=False)
        if h.code == 0:
            break
        there = len(b.state()['assets'])
        out = h.run('net', 1, 'wait')
        check('status: done 0' in out, f'cut at step {k}: the next run ends well: {out}')
        st = b.state()
        lines = [x for x in h.lines()[1:] if x]
        if len(st['assets']) != 6 or len(set(a['sha'] for a in st['assets'])) != 6 or len(lines) != 6 or len(set(lines)) != 6:
            check(False, f'cut at step {k}: {len(st["assets"])} files there and {len(lines)} lines, for 6')
        album = [a for a in st['albums'] if a['name'] == 'ZyperOS']
        check(len(album) == 1 and len(album[0]['assets']) == 6, f'cut at step {k}: one album, with all six')
        worst = max(worst, there)
        k += 1
        if k > 80:
            check(False, 'a run of six files has more than 80 steps')
            break
    check(k > 15 and worst == 6, f'the power went at {k - 1} places, some with every file there and no line')
    print(f'  the power went at each of {k - 1} steps')


def other_card(b):
    b.set(reset=True)
    h = b.handheld(shots(4))
    h.join()
    was = h.lines()
    k = b.handheld(card=h.card)
    b.set(asked=[])
    out = k.run('signin', b.url, *KIM, 'connect', 'all', 'wait', 'where', shots(1)[0][0])
    check('status: other-card' in out and not sent(b.state()), 'a card of another account: nothing is sent')
    check('where: unknown' in out, f'and no picture of it is said to be in Immich: {out}')
    out = h.run('where', shots(1)[0][0], 'look', 'wait', 'where', shots(1)[0][0], 'net', 1, 'hold', 'where', shots(1)[0][0])
    check(re.findall('where: (.*)', out) == ['unknown', 'seen', 'there'], f'nor of one\'s own before the card was looked at, then when it was last seen, and there once the server says so: {out}')
    check(h.lines() == was, 'and its list is as it was')
    out = k.run('net', 1, 'wait', 'take', 'wait')
    st = b.state()
    check('status: other-card' in out and out.rstrip().endswith('status: done 0'), f'until the player says so: {out}')
    kim = st['users'][1]['id']
    check(sum(a['owner'] == kim for a in st['assets']) == 4 and k.lines()[0].split()[1] == kim and len(k.lines()) == 6, 'then a list of its own, and every file')


def new_card(b):
    """A card the backup has not seen: asked about first, where there is something on it"""
    b.set(reset=True)
    h = b.handheld(shots(2))
    h.join()
    friend = b.handheld(shots(5, 'GB', 'Tetris (World)')).card
    was = h.card
    h.card = friend
    b.set(asked=[])
    out = h.run('net', 1, 'wait', 'now', 'wait', 'where', shots(1, 'GB', 'Tetris (World)')[0][0])
    check(out.count('status: new-card 5') == 2 and b.state()['asked'] == [], f'a friend\'s card: nothing of it goes, nor with Back Up Now, and nothing is asked of the server: {out}')
    check('where: unknown' in out and not (friend / '.album/backup.txt').exists(), f'nothing is said of its pictures, and nothing written on it: {out}')
    out = h.run('net', 1, 'wait', 'take', 'wait')
    check('status: new-card 5' in out and out.rstrip().endswith('status: done 0') and len(b.state()['assets']) == 7, f'until the player says so: {out}')
    h.card = was
    out = h.run('net', 1, 'wait')
    check('status: done 0' in out and len(b.state()['assets']) == 7, f'the first card goes on by itself: {out}')
    # One with nothing on it has nothing to ask about
    h.card = b.handheld().card
    h.run('net', 1, 'wait')
    for path, data in shots(1, 'NES', 'Zelda (USA)', 9):
        (h.card / path).parent.mkdir(parents=True, exist_ok=True)
        (h.card / path).write_bytes(data)
    out = h.run('net', 1, 'wait')
    check('status: done 0' in out and len(b.state()['assets']) == 8, f'an empty new card: what is made on it goes by itself: {out}')
    # The yes outlives a launcher that ended before the card had its list
    b.set(reset=True)
    h = b.handheld(shots(3))
    h.card.chmod(0o555)
    out = h.join(show='none')
    h.card.chmod(0o755)
    check('status: card' in out and not b.state()['assets'], f'a card that takes no list: nothing goes: {out}')
    out = h.run('net', 1, 'wait')
    check('status: done 0' in out and len(b.state()['assets']) == 3, f'and once it does, it is not asked about again: {out}')
    # The yes is for the card that is in, not for the next
    b.set(reset=True)
    h = b.handheld(shots(3))
    h.join(show='none')
    h.card = friend
    (friend / '.album/backup.txt').unlink()
    check('status: new-card 5' in h.run('net', 1, 'wait') and len(b.state()['assets']) == 3, 'the yes at the sign-in was for its own card')
    out = h.run('net', 1, 'backup', 0, 'backup', 1, 'wait')
    check('status: done 0' in out and len(b.state()['assets']) == 8, f'turning the backup on is a yes to the card that is in: {out}')


def shared_album(b):
    """An album named ZyperOS that another person shares: theirs, and not the backup's"""
    for version in ('2.0.0', '4.0.1'):
        b.set(reset=True, version=version, shared='ZyperOS')
        h = b.handheld(shots(3))
        out = h.join()
        st = b.state()
        kim, sam = st['users'][1]['id'], st['users'][0]['id']
        al = {a['owner']: a['assets'] for a in st['albums'] if a['name'] == 'ZyperOS'}
        check('status: done 0' in out and al.get(kim) == [] and len(al.get(sam, [])) == 3, f'{version}: another person\'s album of the name has none of it, the account\'s own has all: {al} {out}')
        h2 = b.handheld(shots(4))
        h2.join()
        st = b.state()
        check(sum(a['owner'] == sam and a['name'] == 'ZyperOS' for a in st['albums']) == 1 and len(st['assets']) == 4, f'{version}: a second handheld finds the same one')


def same_name(b):
    """A name that comes again with another picture in it, and a list that cannot be read"""
    b.set(reset=True)
    bor = 'Saves/openbor/ScreenShots/Beats of Rage - 0000.png'
    h = b.handheld([(bor, b'\x89PNG first')])
    h.join()
    (h.card / bor).unlink()
    (h.card / bor).write_bytes(b'\x89PNG another, longer')
    out = h.run('net', 1, 'look', 'wait', 'where', bor)
    check('status: done 0' in out and 'where: there' in out and len(b.state()['assets']) == 2, f'both pictures of one name are there: {out}')
    b.set(asked=[])
    out = h.run('net', 1, 'look', 'wait')
    check('status: done 0' in out and not b.state()['asked'], 'and neither is asked about again')
    # Another time zone's card: the times moved by hours, and nothing is sent
    at = (h.card / bor).stat().st_mtime
    os.utime(h.card / bor, (at + 5400, at + 5400))
    out = h.run('net', 1, 'look', 'wait')
    check('status: done 0' in out and not b.state()['asked'], 'nor after the clock moved by a time zone')
    lst, was = h.card / '.album/backup.txt', h.lines()
    lst.chmod(0)
    out = h.run('net', 1, 'look', 'wait')
    lst.chmod(0o644)
    check('status: card' in out and h.lines() == was, f'a list the card would not give is not written over: {out}')
    new = shots(2)
    for path, data in new:
        (h.card / path).parent.mkdir(parents=True, exist_ok=True)
        (h.card / path).write_bytes(data)
    (h.card / new[0][0]).chmod(0)
    out = h.run('net', 1, 'look', 'wait')
    (h.card / new[0][0]).chmod(0o644)
    check('status: not-taken 1' in out, f'a picture that cannot be read is not said to be backed up: {out}')


def signed_out(b):
    b.set(reset=True)
    h = b.handheld(shots(40))
    h.run('signin', b.url, *SAM, 'connect', 'all', 'net', 0, 'wait')
    b.set(fail=[{'on': 'POST /assets', 'how': 'drop-keys', 'after': 20}])
    out = h.run('net', 1, 'wait')
    check('status: sign-in' in out, f'a key taken away in the middle: {out}')
    n = len(b.state()['assets'])
    check(n == 20, f'the files before it are there: {n}')
    b.set(drop_keys=True, fail=[], asked=[])
    out = h.run('net', 1, 'look', 'wait', 'photos', 'all', 5)
    check('status: sign-in' in out and not any(a['key'] for a in b.state()['asked']), 'the key is not sent again after')
    out = h.run('backup', 0, 'wait')
    check('status: sign-in' in out, f'and it is said with the backup off too: {out}')
    h.run('backup', 1)
    out = h.join()
    check('status: done 0' in out, 'signed in again, it goes on')
    once(b, h, 40, 'signed in again')


def held(b):
    """What is said to be in Immich is what the server says, now or then"""
    looks = lambda: [a for a in b.state()['asked'] if a['on'] == 'POST /assets/bulk-upload-check']
    files = shots(5)
    path = lambda i: files[i][0]
    sha = lambda i: hashlib.sha1(files[i][1]).hexdigest()
    b.set(reset=True)
    h = b.handheld(files)
    h.run('signin', b.url, *SAM, 'connect', 'none', 'wait')
    out = h.run('net', 1, 'hold', 'seen', path(0))
    check('seen: there, a time, now, 0 gone' in out, f'held against the server: it is there, said as now: {out}')
    out = h.run('net', 0, 'hold', 'seen', path(0))
    check('seen: seen, a time, then, 0 gone' in out, f'with no connection: when it was last seen: {out}')
    b.set(asked=[])
    out = h.run('net', 1, 'wait', 'wait')
    check(not looks(), f'no page open: the list is not held against it by itself: {looks()}')
    # Nobody ever looked: nothing is claimed
    (h.card / '.album/backup-seen.txt').unlink()
    out = h.run('net', 0, 'hold', 'seen', path(0))
    check('seen: unknown, no time, never' in out, f'never held against it: nothing is said: {out}')
    # One deleted there, one in its trash
    b.set(deleted=[sha(0)], trashed=[sha(1)], asked=[])
    out = h.run('net', 1, 'hold', 'seen', path(0), 'seen', path(1), 'seen', path(2))
    check(out.count('gone, no time, gone, 2 gone, 1 in the trash') == 2 and 'seen: there, a time' in out and 'status: gone 2' in out, f'deleted there, and in its trash: neither is there: {out}')
    out = h.run('net', 1, 'now', 'wait', 'hold')
    check(not sent(b.state()), f'and neither is sent again by itself, nor by Back Up Now: {out}')
    out = h.run('net', 0, 'hold', 'seen', path(0))
    check('seen: gone' in out, f'which is known with no connection too: {out}')
    out = h.run('net', 1, 'wait', 'send-gone', 'wait', 'hold', 'seen', path(0), 'seen', path(1))
    check(len(sent(b.state())) == 1 and 'seen: there' in out and 'seen: gone, no time, gone, 1 gone, 1 in the trash' in out, f'on the player\'s yes the deleted one goes again, and not the one in the trash: {out}')
    # A file that waits, and is in the server's trash
    b.set(reset=True)
    h = b.handheld(files)
    h.run('signin', b.url, *SAM, 'connect', 'none', 'wait')
    b.set(trashed=[sha(3)], asked=[])
    (h.card / '.album/backup.txt').unlink()
    (h.card / '.album/backup-seen.txt').unlink(missing_ok=True)
    out = h.run('net', 1, 'wait', 'now', 'take', 'wait', 'hold', 'seen', path(3), 'seen', path(4))
    check('seen: gone' in out and 'seen: there' in out and not sent(b.state()), f'a copy in the trash is no copy: {out}')
    album = [a for a in b.state()['albums'] if a['name'] == 'ZyperOS']
    check(len(album) == 1, 'and the album is still one')
    # A renamed file is known by its bytes
    p = h.card / path(3)
    q = p.with_name(p.name.replace('Super Metroid (USA)', 'Metroid 3'))
    p.rename(q)
    out = h.run('net', 1, 'wait', 'seen', str(q.relative_to(h.card)))
    check('seen: gone' in out, f'the same picture under another name: {out}')

    # The question before one is deleted for good
    b.set(reset=True)
    h = b.handheld(files)
    h.run('signin', b.url, *SAM, 'connect', 'none', 'wait')
    b.set(trashed=[sha(1)], deleted=[sha(2)])
    out = h.run('net', 1, 'wait', *[x for i in range(4) for x in ('seek', path(i), h.card / path(i))])
    check(re.findall(r'seek: (.*)', out) == ['stays', 'nothing said', 'nothing said', 'stays'], f'a question says that it stays only when it does: {out}')
    away = h.card / '.album/deleted' / path(0)
    away.parent.mkdir(parents=True)
    (h.card / path(0)).rename(away)
    out = h.run('net', 1, 'wait', 'seek', path(0), away)
    check('seek: stays' in out, f'one in Recently Deleted too: {out}')
    away.write_bytes(b'another picture')
    out = h.run('net', 1, 'wait', 'seek', path(0), away)
    check('seek: nothing said' in out, f'another picture under its name is not that one: {out}')
    out = h.run('net', 1, 'wait', 'backup', 0, 'seek', path(3), h.card / path(3))
    check('seek: stays' in out, f'the backup off: what is there is there: {out}')
    b.set(asked=[])
    out = h.run('net', 0, 'wait', 'seek', path(3), h.card / path(3)) + h.run('wifi', 'Airport', 'net', 1, 'wait', 'hold', 'seek', path(3), h.card / path(3))
    check(out.count('seek: nothing said') == 2 and b.state()['asked'] == [], f'with no way to it nothing is said, and nothing asked: {out}')

    # Many: a part at a time, and an answer lost in the middle claims nothing
    many = shots(150)
    b.set(reset=True)
    h = b.handheld(many)
    h.run('signin', b.url, *SAM, 'connect', 'none', 'wait')
    b.set(asked=[])
    out = h.run('net', 1, 'hold', 'seen', many[0][0])
    check(len(looks()) == 3 and 'seen: there, a time, now, 0 gone' in out, f'150 files in 3 parts: {len(looks())} {out}')
    b.set(fail=[{'on': 'POST /assets/bulk-upload-check', 'how': 'cut', 'after': 1, 'times': 1}])
    was = (h.card / '.album/backup-seen.txt').read_bytes()
    out = h.run('net', 1, 'hold')
    check('status: done 0' in out and (h.card / '.album/backup-seen.txt').read_bytes() == was, f'cut in the middle: what was known stays as it was: {out}')
    (h.card / '.album/backup-seen.txt').write_text('immich somebody-else 700000000\n')
    out = h.run('net', 0, 'hold', 'seen', many[0][0])
    check('seen: unknown' in out, f'what was said to another account is not this one\'s: {out}')


def not_the_key(b):
    """401 and 403 from what stands before the server, or for one thing only: the key is still the key"""
    said = lambda: [a['on'] for a in b.state()['asked']]
    # A proxy's own sign-in has run out: it says 401 to everything, the version too
    b.set(reset=True, photos=12)
    h = b.handheld(shots(6))
    h.run('signin', b.url, *SAM, 'connect', 'all', 'net', 0, 'wait')
    every = ('POST /assets', 'POST /assets/bulk-upload-check', 'GET /api-keys/me', 'GET /server/version', 'GET /albums', 'POST /search/metadata')
    b.set(fail=[{'on': on, 'how': 401, 'after': int(on == 'GET /server/version')} for on in every])
    out = h.run('net', 1, 'wait')
    check('status: no-server 6' in out, f'a proxy that wants its own sign-in: the server does not answer, and nobody signs in again: {out}')
    b.set(fail=[])
    out = h.run('net', 1, 'wait')
    check('status: done 0' in out, f'and it goes on by itself when that is over: {out}')
    # A rule on one path: the key is known, so the files are what is refused
    for how in (401, 403):
        b.set(reset=True)
        h = b.handheld(shots(6))
        h.run('signin', b.url, *SAM, 'connect', 'none', 'net', 0, 'wait')
        b.set(fail=[{'on': 'POST /assets', 'how': how, 'after': 2, 'times': 1}])
        out = h.run('net', 1, 'wait')
        check('status: not-taken 1' in out and len(b.state()['assets']) == 5, f'one file refused with {how}: that one is left, and the rest go: {out}')
    # The key is there, without a right it was made with
    b.set(reset=True)
    h = b.handheld(shots(6))
    h.run('signin', b.url, *SAM, 'connect', 'none', 'net', 0, 'wait')
    b.set(take_right='asset.upload', asked=[])
    out = h.run('net', 1, 'wait')
    check('status: sign-in' in out, f'a key with a right taken from it: sign in again: {out}')
    # The photos: one that is not this account's to see, then a proxy in the way
    b.set(reset=True, photos=12)
    h = b.handheld()
    h.run('signin', b.url, *SAM, 'connect', 'all')
    b.set(fail=[{'on': 'GET /assets/{id}/thumbnail', 'how': 403, 'times': 1}], asked=[])
    out = h.run('net', 1, 'photos', 'all', 5, 'pictures', 12, 'wait')
    check('pictures: 11 here, 1 none' in out and 'sign-in' not in out, f'one picture refused: it is none, and the rest come: {out}')
    b.set(fail=[{'on': on, 'how': 401, 'after': int(on == 'GET /server/version')} for on in every], asked=[])
    out = h.run('net', 1, 'photos', 'all', 5, 'wait')
    check('photos: saved' in out and 'sign-in' not in out and len(said()) < 12, f'a proxy in the way of the photos: the saved ones, and not again and again: {out} {said()}')
    b.set(fail=[], drop_keys=True)
    out = h.run('net', 1, 'photos', 'all', 5, 'wait')
    check('status: sign-in' in out, f'and a key that is gone is said there too: {out}')


def home_only(b):
    """A server with no lock: its key goes out on the network it was signed in on, and on no other"""
    b.set(reset=True, photos=12)
    h = b.handheld(shots(3))
    out = h.join()
    check('status: done 0' in out and h.settings()['immich.wifi'] == 'Home', 'signed in at home, and its name is kept')
    for path, data in shots(2, day=9):
        (h.card / path).write_bytes(data)
    b.set(asked=[])
    out = h.run('wifi', 'Airport', 'net', 1, 'look', 'wait', 'now', 'wait', 'photos', 'all', 5)
    check(out.count('status: away 2') == 2 and 'photos: nothing' in out, f'elsewhere: it waits for home, Back Up Now too, and no photo is asked for: {out}')
    check(b.state()['asked'] == [], f'and the server hears nothing, with a key or without: {b.state()["asked"][:2]}')
    out = h.run('wifi', '', 'net', 1, 'wait')
    check('status: away 2' in out and b.state()['asked'] == [], 'nor over a way out that is no Wi-Fi')
    out = h.run('wifi', 'Airport', 'net', 1, 'wait', 'wifi', 'Home', 'wait')
    check('status: away 2' in out and out.rstrip().endswith('status: done 0') and len(b.state()['assets']) == 5, f'home again: they go by themselves: {out}')
    # The network changes under a run
    for path, data in shots(30, day=12):
        (h.card / path).write_bytes(data)
    out = h.run('net', 1, 'moved', 'Airport', 'wait')
    n = len(b.state()['assets'])
    check('status: away' in out and 5 < n < 35, f'the network changed under a run: it ends there: {n} of 35, {out}')
    b.set(asked=[])
    out = h.run('wifi', 'Airport', 'net', 1, 'disconnect')
    check('disconnect: no-answer' in out and 'on: 0' in out and b.state()['asked'] == [] and len(b.state()['keys']) == 1, f'Disconnect elsewhere: off the handheld, and the key is not sent: {out}')
    # Signed in again elsewhere: that is its home
    b.set(reset=True)
    h = b.handheld(shots(2))
    h.join()
    out = h.run('wifi', 'Cabin', 'net', 1, 'signin', b.url, *SAM, 'connect', 'all', 'wait')
    check('status: done 0' in out and h.settings()['immich.wifi'] == 'Cabin', 'signed in again elsewhere, that is its home')


def private_network(b):
    """A server with no lock at an address of the player's private network: asked while that carries it, by its interface, and never else"""
    log = b.tmp / 'mesh.log'
    ways = lambda: [x for x in log.read_text().split('\n') if x and not x.isdigit()]
    asked = lambda: b.state()['asked']
    b.set(reset=True, photos=12)
    h = b.handheld(shots(3))
    log.write_text('')
    # Not carried: not a word of it leaves, the password least of all
    out = h.run('signin', b.mesh, *SAM)
    check('signin: stopped' in out or 'signin: no-answer' in out, f'no private network: no sign-in: {out}')
    out += h.run('mesh', '100.101.102.104', 'signin', b.mesh, *SAM)
    check(out.count('signin: done') == 0 and asked() == [] and ways() == [], f'nor over one that has no such device, and curl is not begun: {out} {asked()[:2]} {ways()[:2]}')
    # Carried, on whatever Wi-Fi
    out = h.run('mesh', MESH, 'wifi', 'Airport', 'signin', b.mesh, *SAM, 'connect', 'all', 'wait', 'wifi', 'Cabin', 'net', 1, 'wait', 'photos', 'all', 12, 'pictures', 5, 'leave')
    check('signin: done' in out and out.count('status: done 0') == 2 and len(b.state()['assets']) == 3, f'carried: signed in and backed up on any Wi-Fi: {out}')
    check(len(ways()) > 10 and set(ways()) == {'interface = "if!mesh0"'}, f'every request, the pictures too, may leave by its interface alone: {set(ways())}')
    # Off: nothing, by itself or asked for
    for path, data in shots(2, day=9):
        (h.card / path).write_bytes(data)
    b.set(asked=[])
    log.write_text('')
    out = h.run('net', 1, 'look', 'wait', 'now', 'wait', 'albums', 'photos', 'all', 5)
    check(out.count('status: away 2') == 2 and asked() == [] and ways() == [], f'off: it waits for it, and nothing is asked: {out} {asked()[:2]}')
    out = h.run('net', 1, 'wait', 'mesh', MESH, 'wait')
    check(out.rstrip().endswith('status: done 0') and len(b.state()['assets']) == 5, f'it comes up: they go by themselves: {out}')
    # It goes in the middle of a run, with no screen's pass to say so
    for path, data in shots(30, day=12):
        (h.card / path).write_bytes(data)
    out = h.run('mesh', MESH, 'net', 1, 'mesh-cut', 'wait')
    n = len(b.state()['assets'])
    check('status: away' in out and 5 < n < 35, f'it went under a run: it ends there: {n} of 35, {out}')
    b.set(asked=[])
    out = h.run('mesh', MESH, 'net', 1, 'wait')
    check('status: done 0' in out and len(b.state()['assets']) == 35, f'and goes on when it is back, no file twice: {out}')
    b.set(asked=[])
    out = h.run('net', 1, 'disconnect')
    check('disconnect: no-answer' in out and 'on: 0' in out and asked() == [], f'Disconnect with it off: the key is not sent: {out}')
    # Under a sign-in, each of its requests answered slowly as it goes
    for on in ('GET /server/version', 'POST /auth/login', 'POST /api-keys'):
        b.set(reset=True)
        h = b.handheld(shots(1))
        b.set(asked=[], fail=[{'on': on, 'how': 'slow', 'times': 1, 'reached': str(b.reached)}])
        out = h.run('mesh', MESH, 'mesh-during', 'signin', b.mesh, *SAM)
        said = [a['on'] for a in asked()]
        check('signin: done' not in out and said and said[-1] == on, f'it went under a sign-in at {on}: nothing after it: {said} {out}')
    # Another private network, which gives out the same addresses: what is at this one is somebody's
    b.set(reset=True, photos=12)
    h = b.handheld(shots(3))
    h.run('mesh', MESH, 'signin', b.mesh, *SAM, 'connect', 'all', 'wait')
    check(h.settings().get('immich.net') == 'first', f'which network it was is kept: {h.settings()}')
    for path, data in shots(2, day=9):
        (h.card / path).write_bytes(data)
    b.set(asked=[])
    log.write_text('')
    out = h.run('mesh-net', 'second', 'mesh', MESH, 'net', 1, 'look', 'wait', 'now', 'wait', 'albums', 'photos', 'all', 5)
    check(out.count('status: other-net 2') == 2 and 'albums: no-answer' in out and asked() == [] and ways() == [], f'on another private network not one request goes, the version neither: {out} {asked()[:2]} {ways()[:2]}')
    out = h.run('mesh-net', 'second', 'mesh', MESH, 'net', 1, 'disconnect')
    check('disconnect: no-answer' in out and 'on: 0' in out and asked() == [], f'nor its key at Disconnect: {out}')
    b.set(reset=True, photos=12)
    h = b.handheld(shots(3))
    h.run('mesh', MESH, 'signin', b.mesh, *SAM, 'connect', 'all', 'wait')
    for path, data in shots(2, day=9):
        (h.card / path).write_bytes(data)
    b.set(asked=[])
    out = h.run('mesh', MESH, 'net', 1, 'net-ask', 'mesh-net', 'second', 'net-yes', 'net-ask', 'mesh-net', 'third', 'net-yes', 'wait')
    check('net-ask: 0\nnet-yes: 0\nnet-ask: 1\nnet-yes: 0' in out and out.rstrip().endswith('status: other-net 2'), f'a yes is for the network that was asked about, and no other: {out}')
    n = len(b.state()['assets'])
    out = h.run('mesh-net', 'second', 'mesh', MESH, 'net', 1, 'wait', 'net-ask', 'net-yes', 'wait')
    check('status: other-net' in out and 'net-yes: 1' in out and out.rstrip().endswith('status: done 0') and len(b.state()['assets']) == 5, f'after the yes it goes on: {n} there, {out}')
    b.set(asked=[])
    out = h.run('mesh-net', 'second', 'mesh', MESH, 'net', 1, 'wait', 'net-ask')
    check('net-ask: 0' in out and 'status: done 0' in out, f'and is not asked about again: {out}')
    # It changes in the middle of a run, and under a sign-in
    for path, data in shots(30, day=12):
        (h.card / path).write_bytes(data)
    out = h.run('mesh-net', 'second', 'mesh', MESH, 'net', 1, 'mesh-net-cut', 'third', 'wait')
    n = len(b.state()['assets'])
    check('status: other-net' in out and 5 < n < 35, f'another one under a run: it ends there: {n} of 35, {out}')
    # A sign-in before the word was kept: asked about, once
    with contextlib.closing(sqlite3.connect(h.user / 'zyperos.db')) as d, d:
        d.execute("delete from settings where key = 'immich.net'")
    b.set(asked=[])
    out = h.run('mesh-net', 'second', 'mesh', MESH, 'net', 1, 'wait')
    check('status: other-net' in out and asked() == [], f'an account with no word of its network asks: {out}')
    # The search: the private network's own /24 is no network around the handheld
    out = h.run('look-private')
    check('look-private: 0, 2 known, nobody asked' in out, f'the search asks no address of the private network that it does not carry: {out}')
    # And the rule is for these addresses alone: at home nothing is changed
    b.set(reset=True)
    h = b.handheld(shots(1))
    log.write_text('')
    out = h.join()
    check('status: done 0' in out and ways() == [], f'a server at home is asked with no private network, by any interface: {out} {ways()[:2]}')


def private_name(b):
    """A server by its device's name on the private network: the name is kept, its address of now is
    asked, and no name server hears it"""
    log = b.tmp / 'names.log'
    lines = lambda: set(log.read_text().split('\n')) - {''}
    way = lambda ip: {'interface = "if!mesh0"', f'resolve = "nas.nord:{b.port}:{ip}"'}
    url = f'http://nas.nord:{b.port}'
    b.set(reset=True, photos=12)
    h = b.handheld(shots(3))
    log.write_text('')
    out = h.run('signin', url, *SAM)
    check('signin: done' not in out and lines() == set() and b.state()['asked'] == [], f'no private network: nobody is asked, a name server least of all: {out} {lines()}')
    out = h.run('mesh', MESH, 'signin', url, *SAM, 'connect', 'all', 'wait', 'net', 1, 'photos', 'all', 12, 'pictures', 5, 'leave')
    check('signin: done' in out and 'status: done 0' in out and len(b.state()['assets']) == 3, f'signed in and backed up by the name: {out}')
    check(lines() == way(MESH), f'every request, the files and the pictures too, goes to its address, by its interface: {lines()}')
    kept = str(h.settings())
    check(url in kept and MESH not in kept, 'the name is kept, and no number')
    # The device has another number: the next request goes there
    for path, data in shots(2, day=9):
        (h.card / path).write_bytes(data)
    log.write_text('')
    out = h.run('mesh', '100.101.102.109', 'net', 1, 'wait')
    check(out.rstrip().endswith('status: done 0') and len(b.state()['assets']) == 5 and lines() == way('100.101.102.109'), f'its new number, with nothing typed again: {out} {lines()}')
    # And with the network off: it waits, and nothing leaves
    for path, data in shots(1, day=12):
        (h.card / path).write_bytes(data)
    log.write_text('')
    b.set(asked=[])
    out = h.run('net', 1, 'look', 'wait', 'now', 'wait')
    check('status: away' in out and lines() == set() and b.state()['asked'] == [], f'off: nothing is asked: {out} {lines()}')
    check('nas.nord' not in b.logged and MESH not in b.logged and '100.101.102.109' not in b.logged, 'no name and no number in the log')


def home_moved(b):
    """The network changes under what is not a backup: nothing more goes out"""
    slow = lambda on: b.set(asked=[], fail=[{'on': on, 'how': 'slow', 'times': 1, 'reached': str(b.reached)}])
    said = lambda: [a['on'] for a in b.state()['asked'] if a['key'] or a['bearer']]
    b.set(reset=True)
    h = b.handheld(shots(3))
    h.join()
    slow('GET /server/version')
    out = h.run('net', 1, 'wait', 'during', 'Airport', 'albums')
    check('albums: no-answer' in out and 'GET /albums' not in said(), f'under the albums: they are not asked for: {out} {said()}')
    (path, data), = list(shots(1, day=9))
    (h.card / 'taken').write_bytes(data)
    b.set(asked=[], fail=[])
    out = h.run('net', 1, 'wait', 'game-moved', 'Airport', h.card / 'taken', h.card / path, 'wait')
    check(out.count('status: away 1') == 2 and b.state()['asked'] == [], f'while a game was played: nothing goes before the Wi-Fi is looked at: {out} {b.state()["asked"][:2]}')
    h.run('net', 1, 'wait')
    slow('GET /server/version')
    out = h.run('net', 1, 'wait', 'during', 'Airport', 'disconnect')
    check('disconnect: no-answer' in out and 'on: 0' in out and 'DELETE /api-keys/{id}' not in said() and len(b.state()['keys']) == 1, f'under Disconnect: the key is not sent: {out} {said()}')
    # Under a sign-in, before its password and after it
    for on, never in (('GET /server/version', 'POST /auth/login'), ('POST /auth/login', 'POST /api-keys'), ('POST /api-keys', 'GET /albums')):
        b.set(reset=True)
        h = b.handheld(shots(1))
        slow(on)
        out = h.run('net', 1, 'during', 'Airport', 'signin', b.url, *SAM)
        asked = [a['on'] for a in b.state()['asked']]
        check('signin: no-answer' in out and never not in asked and asked[-1] == on, f'under a sign-in at {on}: nothing after it: {asked} {out}')
    # Between the sign-in and its last page
    b.set(reset=True)
    h = b.handheld(shots(2))
    out = h.run('net', 1, 'signin', b.url, *SAM, 'wifi', 'Airport', 'connect', 'all', 'wait')
    check('connect: away' in out and 'status: away' in out and not b.state()['assets'], f'moved before it was kept: it waits for its home: {out}')

    # Signed in where the network has no name: no network is that one again
    b.set(reset=True)
    h = b.handheld(shots(2))
    out = h.run('wifi', '', 'signin', b.url, *SAM, 'connect', 'all', 'wait')
    check('signin: done' in out and 'status: away 2' in out and h.settings()['immich.wifi'] == '', f'on a network with no name: signed in, and nothing goes by itself: {out}')
    b.set(asked=[])
    out = h.run('wifi', '', 'net', 1, 'wait', 'albums', 'disconnect')
    check('albums: no-answer' in out and 'disconnect: no-answer' in out and 'on: 0' in out and b.state()['asked'] == [], f'nor the albums, nor its key at Disconnect: {out} {[a["on"] for a in b.state()["asked"]]}')


def silent(b):
    """A server that takes a request and never answers: the launcher's end is not held by it"""
    for on, words in (('GET /server/version', ('disconnect-only',)), ('DELETE /api-keys/{id}', ('disconnect-only',)),
                      ('POST /auth/logout', ('signin-only', b.url, *SAM))):
        b.set(reset=True)
        h = b.handheld()
        if words[0] == 'disconnect-only':
            h.run('signin', b.url, *SAM, 'connect', 'all', 'job')
        b.set(fail=[{'on': on, 'how': 'hold'}])
        b.fake.W.hold = True
        out = h.run(*words, 'pause', 700, 'quit')
        b.fake.W.hold = False
        took = int(re.search(r'quit: (\d+) ms', out).group(1))
        check(took < 4500, f'{on} never answered: the launcher ends in {took} ms')


def never_answers(b):
    """A server that takes a file and says nothing: the run ends by itself, and a game is not kept waiting"""
    files = shots(3)
    for on in ('POST /assets', 'POST /assets/bulk-upload-check'):
        b.set(reset=True)
        h = b.handheld(files)
        h.run('signin', b.url, *SAM, 'connect', 'none', 'net', 0, 'wait')
        b.set(fail=[{'on': on, 'how': 'hold', 'times': 1}])
        b.fake.W.hold = True
        t = time.monotonic()
        out = h.run('net', 1, 'wait')
        took = time.monotonic() - t
        b.fake.W.hold = False
        check('status: no-server 3' in out and took < 30, f'{on} never answered: it waits, after {took:.0f} s: {out}')
        check('status: done 0' in h.run('net', 1, 'wait'), f'{on}: the next run ends well')
        once(b, h, 3, f'{on} never answered')


def not_taken(b):
    files = shots(6)
    b.set(reset=True, fail=[{'on': 'POST /assets', 'how': 413, 'after': 2, 'times': 1}])
    h = b.handheld(files)
    out = h.run('signin', b.url, *SAM, 'connect', 'none', 'wait', 'look', 'wait')
    check(out.count('status: not-taken 1') == 2 and len(b.state()['assets']) == 5, f'one refused, the rest are there: {out}')
    check(len(sent(b.state())) == 6, 'and it is not sent again by itself')
    out = h.run('net', 1, 'wait')
    check('status: done 0' in out, 'the next start asks again, and it is taken')
    once(b, h, 6, 'one refused')
    for how in ('full', 500, 507):     # a full account, and a server whose own disk is
        b.set(reset=True, fail=[{'on': 'POST /assets', 'how': how}])
        h = b.handheld(files)
        out = h.join()
        check('status: not-taken 6' in out and len(sent(b.state())) == 3, f'{how}: three refused in a row end the run: {len(sent(b.state()))} sent, {out.splitlines()[-1]}')
        b.set(fail=[])
        out = h.run('net', 0, 'now', 'net', 1, 'now', 'wait')
        check('status: done 0' in out, f'{how}: Back Up Now sends them')
        once(b, h, 6, f'{how}, then room')


def broken(b):
    files = shots(20)
    for on, how in [('POST /assets', 'cut'), ('POST /assets', 'drop'), ('POST /assets', 503), ('POST /assets', 'redirect'), ('POST /assets', 'other-host'), ('POST /assets', 'endless'), ('POST /assets', 'huge-length'),
                    ('GET /server/version', 'html'), ('GET /server/version', 'other-host'), ('POST /assets/bulk-upload-check', 'html'), ('POST /assets/bulk-upload-check', 'endless'),
                    ('POST /assets/bulk-upload-check', 'short-length'), ('GET /albums', 'endless'), ('GET /albums', 'short-length'), ('PUT /albums/{id}/assets', 'other-host'),
                    ('PUT /albums/{id}/assets', 'drop'), ('PUT /albums/{id}/assets', 500),
                    ('POST /albums', 500), ('GET /albums', 'cut'), ('POST /assets/bulk-upload-check', 'cut'), ('GET /server/version', 'drop')]:
        b.set(reset=True)
        h = b.handheld(files)
        h.run('signin', b.url, *SAM, 'connect', 'none', 'net', 0, 'wait')
        b.set(fail=[{'on': on, 'how': how, 'times': 1, 'after': 3 if on == 'POST /assets' else 0}], asked=[], other=b.other)
        out = h.run('net', 1, 'wait')
        check('status: no-server' in out, f'{on} {how}: it waits: {out}')
        asked = b.state()['asked']
        check(sum(a['on'] == on for a in asked) <= (4 if on == 'POST /assets' else 1), f'{on} {how}: and is not asked again and again')
        check(not any(a['on'] == 'ELSEWHERE' for a in asked) and b.heard == [], f'{on} {how}: nothing followed: {b.heard}')
        out = h.run('net', 1, 'wait')
        check('status: done 0' in out, f'{on} {how}: the next run ends well')
        once(b, h, 20, f'{on} {how}')
    # An answer that says yes to nothing: this file is not said to be there
    for how in ('html', 'liar', 'short-length'):
        b.set(reset=True)
        h = b.handheld(files[:6])
        h.run('signin', b.url, *SAM, 'connect', 'none', 'net', 0, 'wait')
        b.set(fail=[{'on': 'POST /assets', 'how': how, 'times': 1, 'after': 2}])
        out = h.run('net', 1, 'wait')
        check('status: not-taken 1' in out and len([x for x in h.lines()[1:] if x]) == 5, f'POST /assets {how}: five there, and one not said to be: {out}')
        check('status: done 0' in h.run('net', 1, 'wait'), f'POST /assets {how}: the next run asks about it again')
        once(b, h, 6, f'POST /assets {how}')
    b.set(reset=True, fail=[{'on': 'POST /assets', 'how': 'slow', 'times': 2}])
    h = b.handheld(files[:3])
    check('status: done 0' in h.join(), 'a slow server is waited for')
    b.set(drop_album='ZyperOS')
    for path, data in shots(2, 'GB', 'Tetris (World)', 5):
        (h.card / path).parent.mkdir(parents=True, exist_ok=True)
        (h.card / path).write_bytes(data)
    out = h.run('net', 1, 'wait')
    al = [a for a in b.state()['albums'] if a['name'] == 'ZyperOS']
    check('status: done 0' in out and len(al) == 1 and len(al[0]['assets']) == 2, 'the album deleted in Immich is made again')


def when_not(b):
    b.set(reset=True)
    h = b.handheld(shots(30))
    h.run('signin', b.url, *SAM, 'connect', 'none', 'net', 0, 'wait')
    b.set(asked=[])
    out = h.run('battery', 9, 'wait')
    check('status: battery 30' in out and not b.state()['asked'], f'under 10%: it waits, and asks nothing: {out}')
    out = h.run('net', 0, 'look', 'wait')
    check('status: no-network 30' in out and not b.state()['asked'], 'no network: it waits')
    out = h.run('backup', 0, 'net', 1, 'look', 'wait')
    check('status: off' in out and not b.state()['asked'], 'Back Up Screenshots off: nothing')
    out = h.run('net', 1, 'backup', 1, 'off-at', 3)
    check('ring: on\nring: off\nstatus: off' in out and out.rstrip().endswith('ring: off'), f'turned off in the middle: the ring goes at once, and the run stops: {out}')
    out = h.run('battery', 9, 'charging', 1, 'backup', 1, 'game', 5, 'wait')
    st = b.state()
    check('game: nothing ran' in out and 'status: done 0' in out, f'a game stops it, and it goes on after: {out}')
    once(b, h, 30, 'a game in the middle')
    # A renamed game's picture is the same bytes: a line, and no request for it
    p = sorted(h.card.glob('Screenshots/SNES/*'))[0]
    p.rename(p.with_name(p.name.replace('Super Metroid (USA)', 'Metroid 3')))
    b.set(asked=[])
    out = h.run('net', 1, 'wait')
    check('status: done 0' in out and not sent(b.state()) and len(b.state()['assets']) == 30, 'a renamed file is not sent again')
    del st
    b.set(reset=True)
    r = b.handheld(shots(30, 'GBA', 'Drill Dozer (USA)'))
    out = r.run('signin', b.url, *SAM, 'connect', 'none', 'recorded', 5, 'wait')
    check('recorded: nothing ran' in out and 'recorded: albums: done' in out and out.count('status: done 0') == 1,
          f'a recording of the screen stops it, a page still asks, and it goes on after: {out}')
    # Five were up as it was cut, or some more
    said = re.findall(r'^says: (.*)$', out, re.M)
    left = re.fullmatch(r'screen (\d+), ring off', said[0]) if len(said) == 1 else None
    check(left and 1 <= int(left[1]) <= 25, f'the page says that they wait for the screen, not that they go: {said}')
    # What they waited for is here again, and the screen still holds them
    for word, good, line in (('net', 1, 'no-network'), ('battery', 80, 'battery')):
        b.set(reset=True)
        r = b.handheld(shots(4))
        # Connected on a low battery, so nothing goes before the word is said
        ready = ('net', 0, 'battery', 80, 'wait') if word == 'net' else ()
        out = r.run('battery', 9, 'signin', b.url, *SAM, 'connect', 'none', 'wait', *ready,
                    'screen', 1, 'says', word, good, 'says', 'screen', 0, 'wait')
        check(re.findall(r'^says: (.*)$', out, re.M) == [f'{line} 4, ring off', 'screen 4, ring off'] and out.rstrip().endswith('status: done 0'),
              f"{word}: its own line first, the screen's once it is back, and they go when the screen is free: {out}")


def disconnect(b):
    b.set(reset=True, photos=12)
    h = b.handheld(shots(2))
    h.run('signin', b.url, *SAM, 'connect', 'all', 'wait', 'photos', 'all', 5, 'pictures', 5, 'leave')
    check(len(list((h.user / 'album/immich').glob('*.jpg'))) == 10, 'five pictures are kept, small and larger')
    out = h.run('net', 1, 'disconnect')
    check('disconnect: done' in out and 'on: 0' in out and b.state()['keys'] == [], f'Disconnect takes the key off the server: {out}')
    check(not h.settings() and not (h.user / 'album/immich').exists(), 'and everything of it off the handheld')
    check(len(b.state()['assets']) == 2 and len(list(h.card.rglob('Screenshots/*/*.png'))) == 2, 'every picture stays, on the card and in Immich')
    h.join()
    b.set(fail=[{'on': 'GET /server/version', 'how': 'drop'}])
    out = h.run('net', 1, 'disconnect')
    check('disconnect: no-answer' in out and 'on: 0' in out and not h.settings(), 'with no answer it is off the handheld all the same, and says so')
    keys = [k['secret'].encode() for k in b.state()['keys']]
    left = [p.name for p in h.user.glob('zyperos.db*') if any(k in p.read_bytes() for k in keys)]
    check(keys and not left, f'and the key is not left in the settings\' own files: {left}')


def disconnect_open(b):
    b.set(reset=True, photos=12)
    h = b.handheld()
    out = h.run('signin', b.url, *SAM, 'connect', 'all', 'photos', 'all', 5, 'pictures', 5, 'disconnect', 'leave', 'pause', 300)
    check('disconnect: done' in out and not (h.user / 'album/immich').exists(), 'Disconnect with the tab open: nothing of it comes back')


def no_room(b):
    """A card with no more free than what is the player's: Album keeps no picture"""
    b.set(reset=True, photos=100)
    h = b.handheld()
    kept = lambda: len(list((h.user / 'album/immich').glob('*.jpg')))
    h.run('signin', b.url, *SAM, 'connect', 'all', 'photos', 'all', 20, 'pictures', 20, 'leave')
    check(kept() == 40, f'with room, twenty are kept, small and larger: {kept()}')
    b.set(asked=[])
    out = h.run('card', 150_000_000, 'net', 1, 'photos', 'all', 20, 'pictures', 20)
    check('photos: here' in out and 'pictures: 0 here, 0 none, 0 bytes, no room' in out, f'a card almost full: the list comes, and no picture: {out}')
    check(not any(a['on'].endswith('/thumbnail') for a in b.state()['asked']) and kept() == 0, 'none is asked for, and those that were there make room')
    out = h.run('net', 1, 'photos', 'all', 20, 'pictures', 20)
    check('pictures: 20 here' in out, f'with room again they come: {out}')


def tab_cut(b):
    """The network gone as the albums come: the page does not read for ever"""
    b.set(reset=True, photos=20)
    h = b.handheld()
    h.run('signin', b.url, *SAM, 'connect', 'all')
    b.set(fail=[{'on': 'GET /albums', 'how': 'slow'}])
    out = h.run('net', 1, 'tab-cut')
    check('tab: nothing' in out, f'with no albums kept it says so: {out}')


def photos(b, version='4.0.1'):
    b.set(reset=True, photos=1000, version=version)
    h = b.handheld()
    h.run('signin', b.url, *SAM, 'connect', 'all')
    b.set(asked=[])
    out = h.run('net', 1, 'photos', 'all', 1, 'pictures', 20, 'large', 2, 'leave')
    st = b.state()
    check('photos: here 250 more' in out, f'{version}: a page of 250, and there are more: {out}')
    check(sum(a['on'] == 'POST /search/metadata' for a in st['asked']) == 1, f'{version}: one page asked for')
    check('pictures: 20 here, 0 none' in out and 'large: here' in out, f'{version}: twenty pictures, and one larger')
    check(sum(a['on'].endswith('/thumbnail') for a in st['asked']) == 20, f'{version}: each asked for once, the larger one with it')
    check(not any(a.get('bad') for a in st['asked']), f'{version}: no request outside its schema: {[a for a in st["asked"] if a.get("bad")][:2]}')
    size = [p.stat().st_size for p in (h.user / 'album/immich').glob('*.jpg') if not p.name.endswith('-l.jpg')]
    check(len(size) == 20 and max(size) < 30000, f'{version}: the small ones are small: {size}')
    out = h.run('net', 1, 'photos', 'all', 1000)
    check('photos: here 1000\n' in out, f'{version}: every page, to the end: {out}')
    out = h.run('net', 1, 'photos', 'favorites', 1000)
    check(f'photos: here {len(range(0, 1000, 7))}\n' in out, f'{version}: the favorites: {out}')
    al = next(a for a in st['albums'] if a['name'] == 'Lisbon 2026')
    out = h.run('net', 1, 'photos', al['id'], 1000)
    check('photos: here 500\n' in out, f'{version}: an album: {out}')
    b.set(asked=[])
    out = h.run('net', 0, 'photos', 'all', 1000)
    check('photos: saved 20\n' in out and not b.state()['asked'], f'{version}: with no network, the twenty that were seen, and nothing asked: {out}')
    out = h.run('net', 0, 'photos', 'favorites', 1000)
    check('photos: saved 3\n' in out, f'{version}: of the favorites, those three: {out}')


def photos_oldest(b):
    photos(b, '2.0.0')


def bad_pictures(b):
    b.set(reset=True, photos=12, webp=True)
    h = b.handheld()
    h.run('signin', b.url, *SAM, 'connect', 'all')
    out = h.run('net', 1, 'photos', 'all', 5, 'pictures', 12, 'large', 2)
    check('pictures: 12 here, 0 none' in out and 'large: here' in out, f'a server that makes WebP: every one is here: {out}')
    n = sum(a['on'].endswith('/thumbnail') for a in b.state()['asked'])
    check(n == 12, f'and each is asked for once: {n}')
    kept = [p for p in (h.user / 'album/immich').iterdir() if p.is_file() and p.suffix != '.json']
    bad = [p.name for p in kept if p.name.endswith('.jpg') and p.read_bytes()[:3] != b'\xff\xd8\xff']
    check(len([p for p in kept if p.name.endswith('.jpg')]) == 24 and not bad, f'and kept as JPEG, the larger with the small: {bad or [p.name for p in kept]}')
    check(not [p for p in kept if p.name.endswith('.part')], 'and nothing half made is left')
    h = b.handheld()
    h.run('signin', b.url, *SAM, 'connect', 'all')
    b.set(webp=False, fail=[{'on': 'GET /assets/{id}/thumbnail', 'how': 'endless', 'times': 1}])
    out = h.run('net', 1, 'photos', 'all', 5, 'pictures', 12)
    check('pictures: 11 here, 1 none' in out, f'a picture with no end is let go, and the rest come: {out}')
    check(not list((h.user / 'album/immich').glob('*.part')), 'and nothing of it is left')
    # A page where a picture should be, with the small one here already
    larger = sorted((h.user / 'album/immich').glob('*.jpg'), key=lambda p: -p.stat().st_size)[:11]
    for p in larger:
        p.unlink()
    b.set(fail=[{'on': 'GET /assets/{id}/thumbnail', 'how': 'html'}])
    out = h.run('net', 1, 'photos', 'all', 5, 'large', 2)
    check('large: none' in out and not any(p.read_bytes()[:3] != b'\xff\xd8\xff' for p in (h.user / 'album/immich').glob('*.jpg')), f'a page is no picture, though it came as one: {out}')
    b.set(fail=[{'on': 'GET /assets/{id}/thumbnail', 'how': 404, 'times': 2}])
    h2 = b.handheld()
    h2.run('signin', b.url, *SAM, 'connect', 'all')
    out = h2.run('net', 1, 'photos', 'all', 5, 'pictures', 12)
    check('pictures: 10 here, 2 none' in out, f'two the server has not made yet: {out}')
    b.set(fail=[{'on': 'GET /assets/{id}/thumbnail', 'how': 'redirect', 'times': 1}])
    h2.run('net', 1, 'photos', 'all', 5, 'pictures', 12)
    check(not any(a['on'] == 'ELSEWHERE' for a in b.state()['asked']), 'a picture sent elsewhere is not followed there with the key')
    b.set(fail=[{'on': 'POST /search/metadata', 'how': 'endless', 'times': 1}])
    out = h2.run('net', 1, 'photos', 'all', 5)
    check('photos: saved 12' in out or 'photos: nothing' in out or 'photos: saved' in out, f'a page with no end is no page: {out}')
    b.set(fail=[{'on': 'POST /search/metadata', 'how': 500}])
    n = len(b.state()['asked'])
    h2.run('net', 1, 'photos', 'all', 5)
    check(len(b.state()['asked']) - n < 6, 'a server that breaks is not asked again and again')


def secrets_kept(b):
    """After every other part: what was said, and what was run"""
    keys = b.secret | {k['secret'] for k in b.state()['keys']}
    check(len(keys) > 5, f'{len(keys)} keys were made')
    said = b.said
    check(not any(k in said for k in keys), 'no key is in anything printed or logged')
    check(not any(p in said for p in (SAM[1], KIM[1])), 'nor a password')
    # The log pack takes the launcher's log as it is
    tell = [x for x in (*keys, SAM[0], KIM[0], SAM[1], KIM[1], b.url, '127.0.0.1', 'Super Metroid', 'Tetris', 'Lisbon', 'IMG_') if x in b.logged]
    check(len(b.logged) > 1000 and not tell, f'the log has no key, no account, no address and no picture\'s name: {[x for x in tell if x not in keys]}')
    check(b.heard == [], f'no other server was asked anything: {b.heard}')
    argv = b.noted(b.argv)
    check(len(argv) > 500 and all(re.fullmatch(r'2 -qK /tmp/zyperos-ra-\d+-\d+\.curl', a) for a in argv), f'{len(argv)} curls, each with its config\'s name and nothing else')
    modes = b.noted(b.modes)
    check(modes and all(m.startswith('-rw-------') for m in modes), 'each config read by its owner alone')
    # Every launcher on this computer keeps its requests there, so a file of
    # another one can go between the list and the read: it is not left, then
    def there(p):
        try:
            return p.read_bytes()
        except FileNotFoundError:
            return b''
    left = [p for p in Path('/tmp').glob('zyperos-ra-*') if any(k.encode() in there(p) for k in keys)]
    check(not left, f'none is left in /tmp: {left}')
    held = [p for p in b.tmp.rglob('*') if p.is_file() and p.name != 'zyperos.db' and not p.name.startswith('zyperos.db-') and any(k.encode() in p.read_bytes() for k in keys)]
    check(not held, f'no key is in any file but the settings: {held}')


PARTS = [never, sign_in, left, taken_back, refusals, backup, oldest, cuts, other_card, new_card, shared_album, same_name, signed_out, not_the_key, held, home_only, private_network, private_name, home_moved, silent, never_answers, not_taken, broken, when_not, disconnect, disconnect_open, no_room, tab_cut, photos, photos_oldest, bad_pictures]


def main():
    if not BIN.is_file():
        print(f'check-immich-server: {BIN} missing (make check-immich-server)')
        return 1
    b = Bench()
    b.secret = set()
    only = sys.argv[1:]
    # Each key ever made, noted as the server makes it
    make = b.fake.secrets.token_urlsafe
    b.fake.secrets.token_urlsafe = lambda n=32: (lambda t: (b.secret.add(t), t)[1])(make(n))
    for part in PARTS:
        if only and part.__name__ not in only:
            continue
        print(f'- {part.__name__}')
        part(b)
    if not only:
        secrets_kept(b)
    if fails:
        print(f'check-immich-server: {len(fails)} failed, {oks} ok ({b.tmp})')
        return 1
    print(f'ok: {oks} checks: the sign-in, the backup and the photos against a strict stand-in for Immich')
    return 0


if __name__ == '__main__':
    sys.exit(main())

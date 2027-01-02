#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""zyperos.com/play in headless Chrome, with the handheld's own server on loopback.

The page is built as the site builds it (mk/site_guest.py) and served with its
own rule of _headers. Chrome is given Safari's name where the page has to stay:
the two differ in speed there, not in what the page does. No game of anybody,
no network outside loopback. The site's page takes no code for loopback, so the
copies that meet the broker here do.
"""
import argparse
import base64
import contextlib
import functools
import http.client
import http.server
import importlib.util
import json
import os
from pathlib import Path
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'mk'), str(ROOT / 'tools/zypernet/ds')]
import scratch                          # noqa: E402
import site_guest                       # noqa: E402
from rom import cartridge               # noqa: E402

spec = importlib.util.spec_from_file_location('play', ROOT / 'tools/play-check.py')
play = importlib.util.module_from_spec(spec)
spec.loader.exec_module(play)

IPHONE = 'Mozilla/5.0 (iPhone; CPU iPhone OS 18_7 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) %s Mobile/15E148 Safari/604.1'
APPLE = "Object.defineProperty(Navigator.prototype, 'vendor', { get: () => 'Apple Computer, Inc.' });"
# The version of the code that the page reads now
NOW = int(re.search(r"const KNOWN = (\d+);", (ROOT / "site/play/start.js").read_text(encoding="utf-8"))[1])
STAGE = "(document.getElementById('dsjoin') || { dataset: {} }).dataset.stage"
LINE = "(document.getElementById('dsline') || {}).textContent"


class Site:
    """OUT/play as Cloudflare Pages serves it: the rule of _headers, and off and on again"""

    def __init__(self, folder):
        self.folder, self.seen, self.port, self.server = folder, [], 0, None
        self.on()

    def on(self):
        """On the same port, so the phone takes it for the same site"""
        site = self
        rule = (self.folder / '_headers').read_text(encoding='utf-8').split('\n/play/*\n')[1]
        self.headers = [line.strip().split(': ', 1) for line in rule.splitlines() if line.startswith('  ')]

        class Handler(http.server.SimpleHTTPRequestHandler):
            protocol_version = 'HTTP/1.1'

            def do_GET(self):
                site.seen.append(self.requestline + '\n' + str(self.headers))
                super().do_GET()

            def send_header(self, name, value):
                # The site tells a changed file by its content. By its time,
                # two builds in one second would be the same file.
                if name != 'Last-Modified': super().send_header(name, value)

            def end_headers(self):
                for name, value in site.headers if self.path.startswith('/play/') else []:
                    self.send_header(name, value)
                super().end_headers()

            def log_message(self, *args): pass

            def handle(self):
                with contextlib.suppress(ConnectionError):      # a tab that closed
                    super().handle()

        self.server = http.server.ThreadingHTTPServer(('127.0.0.1', self.port), functools.partial(Handler, directory=self.folder))
        self.server.daemon_threads = True
        self.port = self.server.server_port
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def off(self):
        self.server.shutdown()
        self.server.server_close()

    @property
    def url(self): return f'http://127.0.0.1:{self.port}/play/'


def fresh(folder):
    """The site again without the page, for one more build"""
    shutil.rmtree(folder / 'play', ignore_errors=True)
    shutil.copyfile(ROOT / 'site/_headers', folder / '_headers')
    return folder


def build(folder, version=NOW):
    """The page as the site has it, but that it takes loopback for a home's
    network, and reads only its own version's code. Version 0: the very page."""
    shutil.copytree(ROOT / 'design/fonts/web', fresh(folder) / 'fonts', dirs_exist_ok=True)
    own = ROOT / 'site/play'
    if version:
        own = folder.parent / f'own{version}'
        shutil.copytree(ROOT / 'site/play', own, dirs_exist_ok=True)
        text = (own / 'start.js').read_text(encoding='utf-8')
        for was, here in (('LOCAL = [', "LOCAL = ['127.0.0.0/8', "), (f'KNOWN = {NOW}', f'KNOWN = {version}'),
                          (f'code[0] !== {NOW}', f'code[0] !== {version}')):
            assert text.count(was) == 1, was
            text = text.replace(was, here)
        (own / 'start.js').write_text(text, encoding='utf-8')
    site_guest.OWN = own
    site_guest.build(folder)


def code(port, direct, key, mark, version=NOW, system=6, way=0, ip='127.0.0.1'):
    raw = bytes([version, system, way]) + socket.inet_aton(ip) + struct.pack('!HH', port, direct) + bytes.fromhex(key + mark)
    return base64.urlsafe_b64encode(raw).decode().rstrip('=')


def line(proc, prefix=''):
    assert select.select([proc.stdout], [], [], 30)[0], 'the broker did not say ' + prefix
    word = proc.stdout.readline().decode().strip()
    assert word.startswith(prefix), (prefix, word.split(' ')[0])
    return word


class Broker:
    """The handheld's side, with the synthetic cartridge of the DS guest's own check"""
    title = 'Zyper <A> & B'

    def __init__(self, tmp, program, *more):
        self.room = Path(tempfile.mkdtemp(dir=tmp))
        rom = self.room / f'{self.title}.nds'
        rom.write_bytes(cartridge() + bytes(131072))
        self.p = subprocess.Popen([program, '--browser', '--bind', '127.0.0.1', '--port', '0', '--dir', self.room,
                                   '--rom', rom, '--web', tmp / 'web', '--lang', 'en', *more],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        self.port = int(line(self.p, 'PORT ').split()[1])
        words = line(self.p).split()
        self.direct = words[0] == 'DIRECT'
        self.udp, self.mark, self.key = (int(words[1]), *words[2:]) if self.direct else (9, '5a' * 32, '12' * 16)
        if self.direct: words = line(self.p).split()
        # The handheld's own hotspot has no door, and the link has a key all the same
        assert words[0] == ('OPEN' if '--open' in more else 'DOOR')
        if words[0] == 'DOOR': self.key = words[1]

    def code(self, **more): return code(self.port, self.udp, self.key, more.pop('mark', self.mark), **more)
    def say(self, prefix): return line(self.p, prefix)
    def answer(self, yes): self.p.stdin.write(b'YES\n' if yes else b'NO\n')

    def end(self):
        if self.p.poll() is None: self.p.terminate()
        self.p.wait(timeout=10)


@contextlib.contextmanager
def broker(tmp, program, *more):
    b = Broker(tmp, program, *more)
    try:
        yield b
    finally:
        b.end()


@contextlib.contextmanager
def tab(browser, apple=True, version='Version/27.0'):
    t = browser.tab()
    t.dt.call('Network.enable')
    # what the page's rule refuses, and an error of a script
    t.dt.call('Page.addScriptToEvaluateOnNewDocument', source=(APPLE if apple else '') + """
        window.bad = [];
        addEventListener('securitypolicyviolation', e => bad.push(e.violatedDirective + ' ' + e.blockedURI));
        addEventListener('error', e => bad.push(String(e.message)));
        addEventListener('unhandledrejection', e => bad.push(String(e.reason)));""")
    if apple:
        t.dt.call('Network.setUserAgentOverride', userAgent=IPHONE % version)
    try:
        yield t
    finally:
        t.close()


def go(t, url):
    """A new visit, also where only the part after the # is another one"""
    t.dt.call('Page.navigate', url='about:blank')
    assert t.until("location.href === 'about:blank'", 10)
    t.dt.call('Page.navigate', url=url)


def clean(t):
    assert t.js('bad') == [], t.js('bad')


def launcher_code(site, browser):
    """The very code that the launcher's check expects of src/zypernet/launcher/session.c"""
    text = (ROOT / 'tools/zypernet/launcher-check.c').read_text(encoding='utf-8')
    words = re.search(r'https://zyperos\.com/play/#"\s*"([\w-]{79})"', text)[1]
    with tab(browser) as t:
        go(t, site.url + '#' + words)
        assert t.until('window.DSDirect && DSDirect.ip', 20)
        got = json.loads(t.js('JSON.stringify([DSDirect.ip, DSDirect.port, DSDirect.key, DSDirect.print, DSDirect.way])'))
        assert got == ['192.168.1.42', 56396, '1234567890abcdef' * 2, bytes(range(32)).hex(), 'hotspot'], got
        assert not t.js('location.hash')
    print('site guest: the launcher\'s code is read right')


def others(site, browser, tmp, program):
    """A phone that is fast on the handheld's page is there at once"""
    for name, apple, version in (('another browser', False, ''), ('an older iPhone', True, 'Version/26.3')):
        with broker(tmp, program) as b, tab(browser, apple, version) as t:
            go(t, site.url + '#' + b.code())
            b.say('JOINED')
            assert t.js('location.href') == f'http://127.0.0.1:{b.port}/play/'
            # about:blank twice (the tab's first page, go's), then this page
            steps = t.js('history.length')
            history = t.dt.call('Page.getNavigationHistory')
            urls = [e['url'] for e in history['entries']]
            assert not any(u.startswith(site.url) for u in urls) and len(urls) == steps, 'Back returns to the page between'
            print(f'site guest: {name} goes on to the handheld, and Back is free')


def nothing(site, browser):
    """The address typed by hand, and a code that is no code"""
    for words in ('', '#', '#x', '#' + 'A' * 79, '#AgYAwKgBKgBQ3Ew', '#%%%',
                  '#' + code(80, 9, '12' * 16, '34' * 32, version=NOW - 1)):
        with tab(browser) as t:
            go(t, site.url + words)
            assert t.until(f"{STAGE} === 'scan'", 30), (words, t.js(STAGE))
            assert t.js("document.getElementById('dspin') === null || document.getElementById('dspin').hidden !== false"), 'a PIN field'
            assert t.js(LINE) and not t.js('location.hash')
            clean(t)
    print('site guest: no code, or a broken one, asks for the scan')


def ranges():
    """The handheld's own rule for a local address (src/zypernet/broker.c), but for loopback"""
    text = (ROOT / 'src/zypernet/broker.c').read_text(encoding='utf-8')
    rule = re.search(r'static bool local_ip\(struct in_addr a\)\n\{.*?\n\}', text, re.S)[0]
    nets = [(int(shift), int(value, 0)) for shift, value in re.findall(r'ip >> (\d+) == (\w+)', rule)]
    assert len(nets) == rule.count('==') and (24, 127) in nets, rule
    return [(value << shift, (value + 1 << shift) - 1) for shift, value in nets if (shift, value) != (24, 127)]


def addresses(folder, browser):
    """Anybody can make a code. It takes nobody to a server on the internet"""
    build(folder, 0)
    page = Site(folder)
    name = lambda number: socket.inet_ntoa(struct.pack('!I', number))
    nets = ranges()
    good = {name(n) for net in nets for n in net}
    bad = {name(n) for first, last in nets for n in (first - 1, last + 1)} | {
        '0.0.0.0', '127.0.0.1', '8.8.8.8', '100.64.0.1', '100.127.255.254', '203.0.113.7', '224.0.0.1', '255.255.255.255'}
    assert len(nets) == 4 and not good & bad
    # Each way out of the page is written down, and goes nowhere. And why a connection ended before it had an address:
    # the page itself says only that the handheld is out of reach
    watch = """window.sent = []; window.peers = []; window.ends = [];
        navigation.addEventListener('navigate', e => {
            if (!e.destination.sameDocument) { sent.push(e.destination.url); e.preventDefault(); } });
        window.RTCPeerConnection = class extends RTCPeerConnection {
            constructor(...all) {
                super(...all);
                this.at = peers.push('') - 1;
                this.addEventListener('connectionstatechange', () => ends.push(this.connectionState));
            }
            setLocalDescription() { return super.setLocalDescription().catch(e => { ends.push(String(e)); throw e; }); }
            setRemoteDescription(d) { peers[this.at] = / udp \\d+ ([\\d.]+) /.exec(d.sdp)[1]; return new Promise(() => {}); } };"""
    for apple in (False, True):
        with tab(browser, apple) as t:
            t.dt.call('Page.addScriptToEvaluateOnNewDocument', source=watch)
            for ip in sorted(good | bad):
                go(t, page.url + '#' + code(8080, 9, '12' * 16, '34' * 32, ip=ip))
                if ip in bad: assert t.until(f"{STAGE} === 'scan' && !location.hash", 20), (ip, t.js(STAGE), t.js('sent'), t.js('peers'))
                elif apple: assert t.until('peers[0]', 20), (ip, t.js(STAGE), t.js('ends'), t.js('bad'))
                else: assert t.until('sent.length', 20), (ip, t.js(STAGE))
                want = [[], []] if ip in bad else [[], [ip]] if apple else [[f'http://{ip}:8080/play/#' + '12' * 16], []]
                assert [t.js('sent'), t.js('peers')] == want, (ip, apple, t.js('sent'), t.js('peers'))
    page.off()
    print(f'site guest: a code for one of {len(bad)} other addresses opens nothing, as the handheld takes none of them')


def kept(site, browser, tmp, program):
    """With the site off, a newer page, and a code of a later ZyperOS"""
    with tab(browser) as t:
        go(t, site.url)
        assert t.until(f"{STAGE} === 'scan'", 30)
        assert t.until("navigator.serviceWorker.getRegistration().then(r => !!(r && r.active && r.active.state === 'activated'))", 30)
        names = t.js('caches.keys().then(k => k.join())')
        site.off()
        go(t, site.url)
        assert t.until(f"{STAGE} === 'scan'", 30), 'the page needs the site'
        # A code of a later version, or for a system that this page has not,
        # and no internet to get the page for it
        old = json.loads((ROOT / 'res/web/i18n/en.js').read_text(encoding='utf-8').split('"play.ds.old_page": ')[1].split('\n')[0].rstrip(','))
        for more in ({'version': NOW + 1}, {'system': 7}):
            later = '#' + code(80, 9, '12' * 16, '34' * 32, **more)
            go(t, site.url + later)
            assert t.until(f'document.body.innerText.includes({json.dumps(old)})', 30), t.js('document.body.innerText')
            assert t.js('location.hash') == later
            clean(t)
        print('site guest: opens with no internet, and says when it is too old')

        build(site.folder, NOW + 1)
        site.on()
        with broker(tmp, program) as b:
            go(t, site.url + '#' + b.code(version=NOW + 1))
            # In place: the same visit becomes the new page's, with the code
            assert t.until(f"window.DSDirect && !DSDirect.old && DSDirect.port === {b.udp}", 30), 'no newer page'
            assert t.js("performance.getEntriesByType('navigation')[0].type") == 'reload', 'the old page was not there'
            if b.direct: b.say('JOINED')
            assert t.until(f'caches.keys().then(k => k.length === 1 && k.join() !== {json.dumps(names)})', 30), t.js('caches.keys()')
            clean(t)
        print('site guest: the page for that code takes the old one\'s place at once')

        site.off()
        build(site.folder, NOW + 2)
        site.on()
        names = t.js('caches.keys().then(k => k.join())')
        go(t, site.url)
        assert t.until(f'caches.keys().then(k => k.length === 1 && k.join() !== {json.dumps(names)})', 30)
        assert f'KNOWN = {NOW + 1}' in t.js("document.head.querySelector('script').textContent"), 'two versions in one visit'
        go(t, site.url)
        assert t.until('window.DSDirect', 20) and f'KNOWN = {NOW + 2}' in t.js("document.head.querySelector('script').textContent")
        print('site guest: a newer page is there for the next visit')


def whole(folder, browser, tmp):
    """Half a deployment, other headers alone, and a page that was kept broken"""
    build(folder)
    site = Site(folder)
    start = "document.head.querySelector('script').textContent.includes('KNOWN = %d')"
    alone = "caches.keys().then(k => k.length === 1 && (now => now !== %s)(k.join()))"
    def names(t): return json.dumps(t.js('caches.keys().then(k => k.join())'))
    def again():            # the site with its rule as it is now
        site.off()
        site.on()
    def visit(t):
        go(t, site.url)
        assert t.until("document.readyState === 'complete' && window.DSDirect", 20)
    def taken(t, was):      # the newer set is there, and the next visit has it
        assert t.until(alone % was, 30), t.js('caches.keys()')
        visit(t)
    with tab(browser) as t:
        visit(t)
        assert t.until("navigator.serviceWorker.getRegistration().then(r => !!(r && r.active && r.active.state === 'activated'))", 30)
        was = names(t)
        old = (site.folder / 'play/direct.js').read_bytes()
        build(site.folder, NOW + 1)
        new = (site.folder / 'play/direct.js').read_bytes() + b'/* newer */\n'
        (tmp / f'own{NOW + 1}/direct.js').write_bytes(new)
        site_guest.build(fresh(site.folder))
        (site.folder / 'play/direct.js').write_bytes(old)       # one file is not there yet
        again()
        visit(t)
        end = t.js("""navigator.serviceWorker.getRegistration().then(async r => {
            await r.update();
            const next = r.installing || r.waiting;
            while (next && next.state === 'installing') await new Promise(done => next.addEventListener('statechange', done, { once: true }));
            return next ? next.state : 'none';
        })""")
        assert end in ('redundant', 'none'), f'half a page is kept: {end}'      # none: it failed before we asked
        full = t.js("caches.keys().then(async k => { const full = []; "
                    "for (const n of k) if ((await (await caches.open(n)).keys()).length) full.push(n); return full.join(); })")
        assert json.dumps(full) == was and t.js(start % NOW), 'half a page is kept'
        (site.folder / 'play/direct.js').write_bytes(new)
        visit(t)
        taken(t, was)
        assert t.js(start % (NOW + 1)) and t.js("fetch('direct.js').then(r => r.text()).then(x => x.includes('newer'))")
        print('site guest: half a deployment is not kept, and the whole one is')

        was, rule = names(t), site_guest.RULE
        site_guest.RULE = rule.replace("form-action 'none'", "form-action 'self'")
        assert site_guest.RULE != rule
        try: site_guest.build(fresh(site.folder))
        finally: site_guest.RULE = rule
        again()
        visit(t)
        taken(t, was)
        assert "form-action 'self'" in t.js("fetch('./').then(r => r.headers.get('Content-Security-Policy'))")
        print('site guest: the same files with another rule are a newer page')

        was, core = names(t), site_guest.core
        site_guest.core = lambda: None
        try:
            build(site.folder, NOW + 3)
            (tmp / f'own{NOW + 3}/ds.wasm').write_bytes(b'no emulator')
            site_guest.build(fresh(site.folder))
        finally: site_guest.core = core
        again()
        visit(t)
        taken(t, was)
        assert t.until(f"{STAGE} === 'error'", 30), t.js(STAGE)
        was = names(t)
        build(site.folder, NOW + 4)
        again()
        visit(t)
        taken(t, was)
        assert t.js(start % (NOW + 4)) and t.until(f"{STAGE} === 'scan'", 30), 'the broken page stays'
        print('site guest: a page that was kept broken gets the next one')
    site.off()


def join(site, browser, tmp, program):
    """Over WebRTC: the same session as on the handheld's page"""
    def words(key): return f"{LINE} === FRAME.t('{key}')"
    for end in ('refused', 'canceled', 'played', 'gone'):
        with broker(tmp, program) as b, tab(browser) as t:
            go(t, site.url + '#' + b.code())
            b.say('JOINED')
            b.say('SEND ')
            assert t.until(f"document.getElementById('dstitle').textContent === {json.dumps(b.title)}", 15)
            assert t.js("document.getElementById('dsprivate').textContent === FRAME.t('play.ds.private')")
            assert t.js('!location.hash && !sessionStorage.length && !localStorage.length && !playStats.frame')
            if end == 'refused':
                b.answer(False)
                assert t.until(f"{STAGE} === 'declined'", 10), t.js(STAGE)
                continue
            b.answer(True)
            b.say('LOBBY NDS')
            if end == 'canceled':
                b.answer(False)
                assert t.until(words('play.ds.canceled'), 10), t.js(LINE)
                continue
            if end == 'gone':
                b.p.kill()          # the handheld is off, with no last word
                assert t.until(words('play.ds.error'), 60), t.js(LINE)
                clean(t)
                continue
            if sys.platform != 'linux':
                print('skipped: the radio over WebRTC, needs Linux AF_UNIX SOCK_SEQPACKET')
                continue
            b.answer(True)
            b.say('READY NDS')
            with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as peer:
                peer.settimeout(10)
                peer.connect(str(b.room / 'play.sock'))
                assert t.until('playStats.frame >= 3', 30)
                for key, value in (('x', 1), ('z', 2)):
                    for down, want in ((True, value), (False, 0)):
                        t.key(key, down)
                        radio(peer, want)
            assert t.until("document.querySelector('#game').dataset.state === 'ended'", 10)
            clean(t)
    print('site guest: transfer, refusal, cancel, radio and a handheld that is gone, over WebRTC')
    with broker(tmp, program) as b, tab(browser) as t:
        go(t, site.url + '#' + b.code(mark=b.mark[:8] + '00' * 28))
        assert t.until(f"{STAGE} === 'unreachable'", 60), t.js(STAGE)
        # The browser left before a word, so the invitation is still good. The
        # right code comes to the tab that is open: only its fragment is new.
        t.dt.call('Page.navigate', url=site.url + '#' + b.code())
        b.say('JOINED')
        clean(t)
    print('site guest: another certificate is refused, and the next code works in the same tab')
    with tab(browser) as t, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as deaf:
        deaf.bind(('127.0.0.1', 0))
        go(t, site.url + '#' + code(80, deaf.getsockname()[1], '12' * 16, '34' * 32))
        assert t.until(f"{STAGE} === 'unreachable'", 90), t.js(STAGE)
        assert t.js(f"{LINE} === FRAME.t('play.ds.unreachable')")
    print('site guest: a handheld that does not answer is said to be out of reach')


@contextlib.contextmanager
def far(port):
    """A way to the broker's data channel that carries nothing until it is opened"""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as near, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as out:
        near.bind(('127.0.0.1', 0))
        out.bind(('127.0.0.1', 0))
        out.connect(('127.0.0.1', port))
        opened, done = threading.Event(), threading.Event()

        def carry():
            back = None
            while not done.is_set():
                for s in select.select([near, out], [], [], 0.1)[0]:
                    with contextlib.suppress(ConnectionError):
                        if s is near:
                            data, back = near.recvfrom(4096)
                            if opened.is_set(): out.send(data)
                        else: near.sendto(out.recv(4096), back)
        worker = threading.Thread(target=carry, daemon=True)
        worker.start()
        try: yield near.getsockname()[1], opened.set
        finally:
            done.set()
            worker.join()


def hotspot(site, browser, tmp, program):
    """An iPhone on the handheld's hotspot, with mobile data as its way out:
    WebRTC does not get there until the phone has joined once more"""
    def check(b):
        c = http.client.HTTPConnection('127.0.0.1', b.port, timeout=5)
        c.request('GET', '/hotspot-detect.html', headers={'Host': 'captive.apple.com'})
        return c.getresponse().status
    with broker(tmp, program, '--open', '1', '--hotspot', '1') as b:
        with far(b.udp) as (way, back), far(b.udp) as (never, _), tab(browser) as t, tab(browser) as u:
            go(t, site.url + '#' + code(b.port, way, b.key, b.mark, way=1))
            began = t.js('performance.timeOrigin')
            assert check(b) == 302
            b.say('KEPT 127.0.0.1')
            # Not before the page is there to stay
            assert t.js("navigator.serviceWorker.getRegistration().then(r => !!(r && r.active))")
            assert check(b) == 200
            assert t.until(f"{LINE} === FRAME.t('play.ds.rejoin')", 10), t.js(LINE)
            # One that never comes back: the last words, in the same page
            go(u, site.url + '#' + code(b.port, never, b.key, b.mark, way=1))
            other = u.js('performance.timeOrigin')
            assert not t.until(f"{STAGE} !== 'rejoin'", 8), t.js(STAGE)
            back()
            b.say('JOINED')
            b.say('SEND ')
            assert t.js('performance.timeOrigin') == began, 'the page was left'
            assert u.until(f"{LINE} === FRAME.t('play.ds.unreachable_hotspot')", 90), u.js(LINE)
            assert u.js('performance.timeOrigin') == other, 'the page was left'
            clean(t)
            clean(u)
    print('site guest: on the hotspot the phone joins again, and the page waits for it')


def radio(peer, value):
    for _ in range(2000):
        frame = peer.recv(2065)
        assert frame[:3] == b'DS\x03' and frame[4] == 1 and len(frame) <= 2064
        if frame[3] == 0 and frame[52] == value: return
    raise AssertionError(f'no DS radio packet carrying {value}')


def slow(browser, tmp, program):
    """The handheld's own page on a slow iPhone: it asks for the other code"""
    worker = tmp / 'web/play/ds-worker.js'
    text = worker.read_text(encoding='utf-8')
    assert text.count('const ENOUGH = 20e3') == 1
    worker.write_text(text.replace('const ENOUGH = 20e3', 'const ENOUGH = 1e12'), encoding='utf-8')
    with broker(tmp, program) as b, tab(browser) as t:
        go(t, f'http://127.0.0.1:{b.port}/play/#{b.key}')
        want = 'scan' if b.direct else 'slow'
        assert t.until(f"{STAGE} === '{want}'", 30), t.js(STAGE)
        if b.direct: b.say('SECURE')
    worker.write_text(text, encoding='utf-8')
    print('site guest: a slow iPhone on the handheld\'s page asks for this page\'s code')


def private(site, secrets):
    """What the site heard: its own files' names, and nothing of a code"""
    files = {p.relative_to(site.folder).as_posix() for p in site.folder.rglob('*') if p.is_file()}
    for request in site.seen:
        request = request.replace(f'127.0.0.1:{site.port}', 'here')     # its own number can be any other's
        path = request.split(' ')[1].lstrip('/')
        assert (path or 'play/') == 'play/' or path in files or path == 'favicon.ico', path
        assert not any(s in request for s in secrets), 'the site heard a code'
        assert 'referer' not in request.lower() or '#' not in request
    print(f'site guest: {len(site.seen)} requests, none with an address, a key or a game\'s name')


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--broker', type=Path)
    opts = cli.parse_args()
    if not Path(play.rs.CHROME).exists():
        print('skipped: zyperos.com/play, Chrome required')
        sys.exit(0)
    temp = Path(scratch.folder('site-guest-')).resolve()
    (temp / 'site').mkdir()
    build(temp / 'site')
    play.page_root(temp / 'web')
    (temp / 'web/ds').mkdir()
    for name in site_guest.CORE:
        shutil.copyfile(ROOT / 'site/play' / name, temp / 'web/ds' / name)
    play.CHROME_FLAGS += ['--allow-loopback-in-peer-connection']
    site, secrets = Site(temp / 'site'), []
    make = Broker.__init__

    def noted(self, *args, **more):
        make(self, *args, **more)
        # With no usrsctp there is no such port, and the 9 in its place is in many a request
        secrets.extend([self.key, self.mark, self.code(), self.title, *[str(self.udp)] * self.direct])
    Broker.__init__ = noted
    app = play.Browser(play.rs.CHROME, temp / 'profile')
    try:
        launcher_code(site, app)
        nothing(site, app)
        (temp / 'real').mkdir()
        addresses(temp / 'real', app)
        if opts.broker:
            others(site, app, temp, opts.broker)
            slow(app, temp, opts.broker)
            with broker(temp, opts.broker) as first: channel = first.direct
            if channel:
                join(site, app, temp, opts.broker)
                hotspot(site, app, temp, opts.broker)
            else: print('skipped: the page over WebRTC, usrsctp required')
            kept(site, app, temp, opts.broker)
        else:
            print('skipped: the page with a handheld, OpenSSL and liblzma required')
        (temp / 'parts').mkdir()
        whole(temp / 'parts', app, temp)
        private(site, secrets)
    finally:
        app.close()
    print('site guest: ok')

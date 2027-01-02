#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Album's Send to Phone, end to end (`make check-phone-walk`, src/phone_screen.h,
src/filelink.h).

The real launcher in desk mode's dummy window, its Wi-Fi the computer's own
loopback. Details of a picture and of a recording have Send to Phone; those of
a clip of a rewind have not. The page's link gives a phone that one file, byte
for byte, and a video in parts; no other path, no other link and no other way of
asking gives anything; and with the page closed nothing listens. With no Wi-Fi
the page says so, and A opens Wi-Fi.

    tools/phone-walk-check.py [--keep DIR]
"""
import http.client
import importlib.machinery
import importlib.util
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from urllib.parse import quote, unquote, urlsplit

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import scratch  # noqa: E402

scratch.programs()
fails = []


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    it = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(it)
    return it


def check(ok, what):
    print(f'  {"ok  " if ok else "FAIL"} {what}', flush=True)
    if not ok:
        fails.append(what)
    return bool(ok)


def asked(url, path=None, how='GET', **headers):
    """Status, headers and body of one request"""
    at = urlsplit(url)
    c = http.client.HTTPConnection(at.hostname, at.port, timeout=10)
    try:
        c.request(how, path if path is not None else at.path, headers={k.replace('_', '-'): v for k, v in headers.items()})
        r = c.getresponse()
        return r.status, dict(r.getheaders()), r.read()
    finally:
        c.close()


def main():
    binary = ROOT / 'build-native/zyperos'
    if not binary.exists():
        print('check-phone-walk: skipped, not built')
        return 0
    desk, dw = module('desk', ROOT / 'tools/desk'), module('deskwalk', ROOT / 'tools/deskwalk.py')
    album = module('album_walk', ROOT / 'tools/album-walk-check.py')
    dw.CEILING = 15
    until = dw.until
    tmp = Path(scratch.folder('phone-walk-'))
    card = tmp / 'card'
    desk.make_card(card, 'pixel2', False)
    shots = card / 'Screenshots/NES'
    shots.mkdir(parents=True, exist_ok=True)
    pic = shots / 'Two & Half? 2031-01-03 08.00.00.png'
    video = shots / 'Two & Half? 2031-01-02 08.00.00.mp4'
    clip = shots / 'Two & Half? 2031-01-01 08.00.00.clip'
    pic.write_bytes(album.PNG)
    # As long in a link as no request can be
    long = shots / ('ゼルダの伝説' * 9 + ' 2030-12-31 08.00.00.png')
    long.write_bytes(album.PNG)
    video.write_bytes(album.mp4(34200, album.PNG) + bytes(range(256)) * 9000)
    clip.write_bytes(album.PNG)
    procs, places = [], []

    def launcher(name, **more):
        place = Path(tempfile.mkdtemp(prefix='zyp-', dir='/tmp'))
        places.append(place)
        env = desk.card_env(card, None)
        env.update(SDL_AUDIODRIVER='dummy', SDL_VIDEODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
                   ZYPEROS_DESK_SOCK=str(place / 'desk'), **more)
        env.pop('ZYPEROS_HEADLESS', None)
        subprocess.run([str(binary), '--set', 'tour.done=1'], env=env, check=True, stdout=subprocess.DEVNULL)
        log = tmp / f'{name}.log'
        proc = subprocess.Popen([str(binary), '--device', 'pixel2'], env=env, stdout=open(log, 'w'), stderr=subprocess.STDOUT)
        procs.append(proc)
        v = dw.Walk(place / 'desk', proc, log)
        check(v.up('systems'), f'{name}: the home is up')
        for _ in range(30):
            at = v.state().get('focus')
            if at == 'SHOT':
                break
            v.press('right')
            until(lambda: v.state().get('focus') != at)
        check(v.step('a', 'Album Library', then=lambda: v.state().get('focus')), 'Album')
        return v, proc

    def details(v, path):
        """Details of `path` from the page"""
        rel = str(path.relative_to(card))
        return (v.state().get('focus') == rel or v.to('right', rel, 'Album Library')) and v.step('x', 'Album Sheet')

    def page(v):
        """Send to Phone in the Details that are open, and the link"""
        if not (v.to('down', 'Send to Phone', 'Album Sheet')):
            return ''
        v.press('a')
        until(lambda: v.state().get('screen') == 'Send to Phone')
        return v.state().get('focus') or ''

    def gone(url):
        try:
            asked(url)
            return False
        except OSError:
            return True

    try:
        v, proc = launcher('with Wi-Fi', ZYPEROS_DESK_WIFI='127.0.0.1')
        check(details(v, pic), 'Details of a picture')
        url = page(v)
        if not check(url.startswith('http://127.0.0.1:') and '/to-phone/' in url, f'Send to Phone has a link ({url})'):
            return 1
        dw.ask(v.sock, f'shot {tmp / "page.png"}')
        status, head, _ = asked(url)
        to = head.get('Location', '')
        check(status == 302 and to == urlsplit(url).path + '/' + quote(pic.name), f'which goes on to the file\'s name ({status}, {to})')
        status, head, body = asked(url, to)
        check(status == 200 and body == pic.read_bytes() and head.get('Content-Type') == 'image/png', f'and that is the picture ({status}, {len(body)} bytes)')
        check(until(lambda: v.state().get('focus') == 'sent'), 'and the page says that it was opened')
        token = urlsplit(url).path
        for path, what in ((token[:-1] + ('a' if token[-1] != 'a' else 'b'), 'another link'), ('/to-phone/', 'no link'), ('/', 'the top'),
                           ('/api/list?p=/', 'File Transfer\'s list'), (token + 'x', 'a longer link'), (token[:-1], 'a shorter link')):
            status, _, body = asked(url, path)
            check(status == 404 and album.PNG not in body, f'{what} is not there ({status})')
        status, _, body = asked(url, token + '/../../' + quote(str(video.relative_to(card))))
        check(status == 302 and album.PNG not in body, f'another name goes back to the one file ({status})')
        for how in ('PUT', 'DELETE', 'POST'):
            status, _, _ = asked(url, to, how)
            check(status in (404, 405) and pic.read_bytes() == album.PNG, f'{how} does nothing ({status})')
        v.press('b')
        check(until(lambda: v.state().get('screen') == 'Album Sheet' and v.state().get('focus') == 'Send to Phone'), 'B is Details again')
        check(gone(url), 'and nothing listens any more')
        again = page(v)
        check(again and again != url, 'the next time the link is another')
        check(asked(again, token)[0] == 404, 'and the first is nothing now')
        v.press('b')
        until(lambda: v.state().get('screen') == 'Album Sheet')
        v.press('b')
        until(lambda: v.state().get('screen') == 'Album Library')

        check(details(v, video), 'Details of a recording')
        url = page(v)
        to = urlsplit(url).path + '/' + quote(video.name)
        whole = video.read_bytes()
        status, head, body = asked(url, to, Range='bytes=0-1')
        check(status == 206 and body == whole[:2], f'a phone\'s first two bytes of the video ({status})')
        time.sleep(0.3)
        check(v.state().get('focus') == url, 'are not the video yet')
        status, head, body = asked(url, to, Range='bytes=1000-')
        check(status == 206 and body == whole[1000:] and head.get('Content-Type') == 'video/mp4', f'the rest of it ({status}, {len(body)} bytes)')
        check(until(lambda: v.state().get('focus') == 'sent'), 'is')
        v.press('b')
        until(lambda: v.state().get('screen') == 'Album Sheet')
        v.press('b')
        until(lambda: v.state().get('screen') == 'Album Library')
        check(details(v, clip), 'Details of a clip')
        rows = v.rows()
        check(rows and 'Send to Phone' not in rows, f'have no Send to Phone ({rows})')
        v.press('b')
        until(lambda: v.state().get('screen') == 'Album Library')

        # Its name is longer than the state's: the last of the four
        v.press('right')
        check(until(lambda: 'ゼ' in (v.state().get('focus') or '')) and v.step('x', 'Album Sheet'), 'Details of a picture with a long name')
        url = page(v)
        _, head, _ = asked(url)
        to = head.get('Location', '')
        status, _, body = asked(url, to)
        check(status == 200 and body == long.read_bytes() and to.endswith('.png') and unquote(to).split('/')[-1][:-4] in long.name,
              f'is given too, by as much of its name as a link takes ({status}, {len(to)})')

        # SELECT over the page opens File Transfer, which has the one server then
        check(v.step('select', dw.SHEET) and dw.sheet_tiles(v, 'Wi-Fi File Transfer') and v.state().get('focus') == 'Wi-Fi File Transfer', 'File Transfer in Quick Settings')
        v.press('a')
        until(lambda: v.state().get('screen') not in (dw.SHEET, 'Send to Phone'))
        check(until(lambda: gone(url) or asked(url)[0] == 404), f'has the server ({v.state().get("screen")})')
        v.press('b')
        check(until(lambda: v.state().get('screen') == 'Album Sheet'), 'and B is Details, with no link that is nothing')
        check(proc.poll() is None, 'the launcher is there')
        dw.ask(v.sock, 'quit')
        proc.wait(30)

        v, proc = launcher('with no Wi-Fi')
        check(details(v, pic) and page(v) == 'no wifi', 'Send to Phone says that there is no Wi-Fi')
        dw.ask(v.sock, f'shot {tmp / "nowifi.png"}')
        check(any('not connected to Wi-Fi' in s for s in v.drawn()), 'in words')
        v.press('a')
        check(until(lambda: v.state().get('screen') != 'Send to Phone'), f'A opens Wi-Fi ({v.state()})')
        v.press('b')
        check(until(lambda: v.state().get('screen') == 'Send to Phone'), 'B is the page again')
        v.press('b')
        check(until(lambda: v.state().get('screen') == 'Album Sheet'), 'and B Details')
        dw.ask(v.sock, 'quit')
        proc.wait(30)
    finally:
        if '--keep' in sys.argv:
            shutil.copytree(tmp, sys.argv[sys.argv.index('--keep') + 1], dirs_exist_ok=True, symlinks=True)
        for p in procs:
            if p.poll() is None:
                p.kill()
            p.wait()
        for p in places:
            shutil.rmtree(p, ignore_errors=True)
    print(f'check-phone-walk: {"ok" if not fails else f"{len(fails)} failed"}')
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())

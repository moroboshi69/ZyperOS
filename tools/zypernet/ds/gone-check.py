#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A browser's match whose network goes away: the handheld's own page over its
WebSocket, and the page from a secure address over WebRTC.

Chrome is one device and the broker with its DS is the other one, each in a
network of its own (../air.py). In the match the air between them goes down,
which neither device's own network says. Each side has to find out and end.

Linux, Chrome, a broker with usrsctp, web/native.c as --native (README.md) and
the browser's core as web-check.py takes it.
"""
import argparse
import importlib.util
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'mk'), str(ROOT / 'tools/zypernet')]
import air      # noqa: E402
import rom      # noqa: E402


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, ROOT / path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


web = load('web_check', 'tools/zypernet/ds/web-check.py')
guest = load('site_guest_check', 'tools/site-guest-check.py')
play = guest.play
STATES = """
window.states = [];
window.Worker = class extends Worker {
    constructor(...all) {
        super(...all);
        this.addEventListener('message', e => { if (e.data.state) states.push(e.data.state + (e.data.on ? ' on' : '')); });
    }
};
"""


def check(temp, network, args, direct):
    play.page_root(temp / 'web')
    (temp / 'web/ds').mkdir()
    for name in 'ds.js', 'ds.wasm':
        shutil.copyfile(web.wasm_dir() / name, temp / 'web/ds' / name)
    game, room = temp / 'match.nds', temp / 'room'
    game.write_bytes(rom.match(1) + bytes(131072))
    room.mkdir(mode=0o700)
    here, there = network.own[1], network.space[1]
    ends = {}
    broker = subprocess.Popen([*there, args.broker, '--browser', '--bind', here, '--port', '0', '--dir', room,
                               '--rom', game, '--web', temp / 'web', '--lang', 'en'],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
    native = None
    app = play.Browser(play.rs.CHROME, temp / 'profile')
    try:
        port = int(web.line(broker, 'PORT ').split()[1])
        said = {}
        while 'DOOR' not in said:
            word = web.line(broker, '').split()
            said[word[0]] = word[1:]
        key = said['DOOR'][0]
        tab = app.tab()
        source = STATES
        url = f'http://{here}:{port}/play/#{key}'
        if direct:
            (temp / 'site').mkdir()
            guest.build(temp / 'site')
            udp, mark, _ = said['DIRECT']
            url = guest.Site(temp / 'site').url + '#' + guest.code(port, int(udp), key, mark, ip=here)
            source += guest.APPLE
            tab.dt.call('Network.enable')
            tab.dt.call('Network.setUserAgentOverride', userAgent=guest.IPHONE % 'Version/27.0')
        tab.dt.call('Page.addScriptToEvaluateOnNewDocument', source=source)
        tab.dt.call('Page.navigate', url=url)
        web.line(broker, 'JOINED')
        web.line(broker, 'SEND ')
        broker.stdin.write(b'YES\n')
        web.line(broker, 'LOBBY NDS')
        broker.stdin.write(b'YES\n')
        web.line(broker, 'READY NDS')
        native = subprocess.Popen([args.native, game, room / 'play.sock', '3000'], stderr=subprocess.DEVNULL)
        assert tab.until('playStats.frame > 240', 30), tab.js('[playStats.frame, states]')
        assert 'held on' not in tab.js('states')
        start = network.cut()

        def wait(name, process):
            process.wait()
            ends[name] = time.monotonic() - start
        for one in ('broker', broker), ('DS', native):
            threading.Thread(target=wait, args=one, daemon=True).start()
        assert tab.until("states.includes('held on')", 4), tab.js('states')
        ends['told'] = time.monotonic() - start
        assert tab.until("document.querySelector('#game').dataset.state === 'ended'", 25), tab.js('states')
        ends['page'] = time.monotonic() - start
        assert tab.js("document.body.innerText.includes(FRAME.t('play.state.ended'))")
        assert not goes_on(broker), 'the handheld goes on'
        assert all(10 < ends[name] < 21 for name in ('broker', 'DS', 'page')), ends
        print(f"DS: {'WebRTC' if direct else 'WebSocket'}, no network: the page says that the other one paused after "
              f"{ends['told']:.1f} s and that the game ended after {ends['page']:.1f} s, the handheld's match is over "
              f"after {ends['broker']:.1f} s")
    finally:
        app.close()
        for process in broker, native:
            if process and process.poll() is None:
                process.kill()


def goes_on(process):
    """Whether it is still there five seconds later"""
    try: process.wait(timeout=5)
    except subprocess.TimeoutExpired: return True
    return False


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--broker', type=Path, default=ROOT / 'build-native/zypernet')
    cli.add_argument('--native', type=Path, required=True)
    opts = cli.parse_args()
    if not air.alone():
        sys.exit('a Linux network namespace required (unshare, ip)')
    play.CHROME_FLAGS.append('--no-sandbox')        # root of this namespace, and no page but ours
    for way in False, True:
        with tempfile.TemporaryDirectory(prefix='ds-gone-') as directory, air.Air() as between:
            check(Path(directory), between, opts, way)

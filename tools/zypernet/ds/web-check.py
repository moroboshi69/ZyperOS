#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Headless Chrome, the real DS Wasm guest and ZyperNet's browser server on loopback.

Needs a Linux broker (Unix SOCK_SEQPACKET), Chrome, generated ds.js and ds.wasm.
The ARM7 fixture sends A and B in local wireless frames. No user cartridge,
firmware, persistent browser profile or network outside loopback is required.
"""
import argparse
import base64
import importlib.util
import json
import os
from pathlib import Path
import select
import shutil
import socket
import subprocess
import tempfile
import time

from rom import ASSOCIATION, cartridge
from web import display

ROOT = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location('play', ROOT / 'tools/play-check.py')
play = importlib.util.module_from_spec(spec)
spec.loader.exec_module(play)


def wasm_dir():
    if 'ZYPERNET_WASM_DIR' in os.environ:
        return Path(os.environ['ZYPERNET_WASM_DIR'])
    vendor = os.getenv('ZYPEROS_VENDOR')
    local = ROOT / 'vendor/zypernet'
    if not vendor and (local / 'ds.wasm').is_file():
        return local
    if not vendor:
        trees = subprocess.check_output(['git', 'worktree', 'list', '--porcelain'], cwd=ROOT, text=True)
        vendor = Path(trees.splitlines()[0][9:]) / 'vendor'
    return Path(vendor) / 'zypernet'


def line(proc, prefix):
    assert select.select([proc.stdout], [], [], 15)[0], prefix
    word = proc.stdout.readline().decode().strip()
    assert word.startswith(prefix), (prefix, word.split(' ')[0])
    return word


def shot(tab, args, name):
    if args.shots:
        args.shots.mkdir(parents=True, exist_ok=True)
        (args.shots / (name + '.png')).write_bytes(base64.b64decode(tab.dt.call('Page.captureScreenshot')['data']))


# Record stage names, transfer counts and the input boundary. Never copy
# the ROM, socket address or credentials to the page or test output.
TRACE = """
const original = Worker.prototype.postMessage;
window.dsInput = {};
window.dsSteps = [];
Worker.prototype.postMessage = function(m, ...args) {
    if (m.join) {
        window.dsTest = this;
        this.addEventListener('message', ({data}) => {
            if (data.state) dsSteps.push([data.state, data.percent, data.received, data.size]);
        });
    }
    if (m.pad !== undefined) window.dsInput = m;
    if (m.clear) window.dsInput = {};
    return original.call(this, m, ...args);
};
"""

# Only in the isolated test worker. Let the first real WS chunk reach the
# game. Queue subsequent chunks until the test has read the loading panel.
HOLD_CHUNKS = """
const OriginalSocket = self.WebSocket;
self.WebSocket = class extends OriginalSocket {
    constructor(...args) {
        super(...args);
        let first = true, paused = true;
        const pending = [];
        this.addEventListener('message', e => {
            if (typeof e.data === 'string' || !paused) return;
            if (first) { first = false; return; }
            e.stopImmediatePropagation();
            pending.push(e.data);
        });
        self.addEventListener('message', e => {
            if (!e.data.resumeProbe) return;
            paused = false;
            for (const data of pending) this.onmessage({data});
            pending.length = 0;
        });
    }
};
"""


# This test cartridge samples A on its first instruction. Let the page
# key select the wireless host before GO, while the normal pad is hidden.
# Observe the DS-generated ACK failure mask, without changing the packet.
BROWSER_HOST = """
self.addEventListener('message', e => {
    if (!e.data.testHoldA) return;
    const port = e.ports[0], send = link.send.bind(link);
    let command = 0;
    link.send = bytes => {
        send(bytes);
        if (bytes[3] === 1) command = bytes[6];
        if (bytes[3] === 3 && command && bytes[6] === command && bytes.length >= 56 &&
            bytes[54] === 0 && bytes[55] === 0) {
            port.postMessage('accepted');
            link.send = send;
        }
    };
    held |= 256;
    port.postMessage('ready');
});
"""


def loading(tab, args):
    assert tab.until("document.getElementById('dsjoin').dataset.stage === 'loading'", 6), tab.js('dsSteps')
    assert tab.until("document.getElementById('dsprogress').value > 0", 4), tab.js('dsSteps')
    panel = tab.js("""(() => {
        const get = id => document.getElementById(id);
        const visible = ['dsline','dstitle','dsprogress','dspercent','dsbytes'].every(id => {
            const r = get(id).getBoundingClientRect();
            return r.width && r.height && r.left >= 0 && r.top >= 0 && r.right <= innerWidth && r.bottom <= innerHeight;
        });
        return [get('dsprogress').value, get('dspercent').textContent, get('dsbytes').textContent, visible];
    })()""")
    pct, caption, amount, visible = panel
    assert visible and 0 < pct < 100 and str(pct) in caption and amount.strip(), panel
    assert tab.js("playStats.frame === 0 && dsSteps.at(-1)[0] === 'loading'")
    shot(tab, args, 'partial-transfer')
    tab.js('dsTest.postMessage({resumeProbe:true})')


def stages(tab, size):
    assert tab.until("document.getElementById('dsjoin').dataset.stage === 'waiting'", 5), tab.js("dsSteps")
    trace = tab.js('dsSteps')
    order, counts = [], []
    for state, percent, received, total in trace:
        if not order or state != order[-1]:
            order.append(state)
        if state == 'loading':
            assert total == size and 0 <= received <= size and percent == 100 * received // size, trace
            counts.append(received)
    assert order == ['request', 'loading', 'verifying', 'starting', 'waiting'], order
    assert len(counts) >= 3 and counts == sorted(counts) and counts[-1] == size, counts


def colors(tab, down):
    expected = [0xfb0000, 0x00fb00] + ([0x00fbfb, 0xfbfbfb] if down else [0x0000fb, 0xfb00fb])
    sample = """[32,160,224,352].map(y => {
        const p = document.querySelector('#screen').getContext('2d').getImageData(64,y,1,1).data;
        return (p[0]<<16) | (p[1]<<8) | p[2];
    })"""
    assert tab.until(f"JSON.stringify({sample}) === JSON.stringify({expected})", 5), tab.js(sample)


def guidance(tab, args):
    # GO establishes the transport. The cartridge has not joined a game.
    assert tab.js("""(() => {
        const tip = document.querySelector('#dsviews > #dsready');
        if (!tip || tip.hidden) return false;
        const r = tip.getBoundingClientRect();
        return tip.querySelector('strong').textContent === FRAME.t('play.ds.connected') &&
               tip.querySelector('span').textContent === FRAME.t('play.ds.wireless') &&
               r.height > 0 && r.left >= 0 && r.right <= innerWidth && r.bottom <= innerHeight &&
               !tip.contains(document.elementFromPoint(r.left+r.width/2, r.top+r.height/2));
    })()""")
    shot(tab, args, 'connected')
    # The very first touch must reach the actual emulated stylus.
    cx, cy, _, h = tab.center('#screen')
    tab.touch('touchStart', {1: (cx, cy+h/4)})
    assert tab.until("dsInput.x === 128 && dsInput.y === 96 && !document.querySelector('#dsready').getClientRects().length", 4)
    colors(tab, True)
    tab.touch('touchEnd', {})
    colors(tab, False)


def controls(tab, args, width, height):
    print('DS display:', width, height)
    play.phone_size(tab, width, height)
    assert tab.until("""['#screen','#dpad','#a','#b','#x','#y','#l','#r','#start','#select','#blow','#soundsw']
        .every(s => {const r=document.querySelector(s).getBoundingClientRect();
        return r.width && r.height && r.left>=0 && r.top>=0 && r.right<=innerWidth && r.bottom<=innerHeight;})""")
    cx, cy, w, h = tab.center('#screen')
    assert abs(w / h - 2 / 3) < .001
    if width > height:
        sx, _, sw, _ = tab.center('.switches')
        assert sx - sw / 2 >= cx + w / 2 + 4, 'Sound under display edge'
    colors(tab, False)
    tab.touch('touchStart', {1: (cx, cy - h / 4)})
    assert tab.js('!dsInput.pad && !(dsInput.x>=0)'), 'top display acted as a button'
    tab.touch('touchEnd', {})
    fingers = {1: (cx, cy + h / 4)}
    tab.touch('touchStart', fingers)
    assert tab.until('dsInput.x === 128 && dsInput.y === 96', 2), tab.js('dsInput')
    fingers[2] = tab.center('#a')[:2]
    tab.touch('touchStart', fingers)
    play.visible_icon(tab, '#blow canvas')
    fingers[3] = tab.center('#blow canvas')[:2]
    tab.touch('touchStart', fingers)
    assert tab.until('dsInput.blow && dsInput.pad === 256 && dsInput.x === 128')
    colors(tab, True)
    shot(tab, args, f'controls-{width}')
    fingers[1] = (cx + .4 * w, cy + .4 * h)
    tab.touch('touchMove', fingers)
    assert tab.until('dsInput.blow && dsInput.pad === 256 && dsInput.x === 230 && dsInput.y === 153', 3), tab.js('dsInput')
    tab.touch('touchCancel', {})
    assert tab.until('dsInput.pad === 0 && !dsInput.blow && dsInput.x === -1')
    colors(tab, False)


def layouts(tab, args, width):
    def tap(selector):
        tab.touch('touchStart', {1: tab.center(selector)[:2]})
        tab.touch('touchEnd', {})

    def pick(selector):
        tap('#dsscreens')
        assert tab.until("!document.getElementById('dsmenu').hidden", 3)
        tap(selector)
        assert tab.until("document.getElementById('dsmenu').hidden", 3)

    def check(mode, swapped, w, h, bottom):
        name = mode + ('-swapped' if swapped else '')
        assert tab.js(f"document.querySelector('#screen').width === {w} && document.querySelector('#screen').height === {h}"), name
        cx, cy, rw, rh = tab.center('#screen')
        assert abs(rw / rh - w / h) < .001, name
        shot(tab, args, f'{name}-{width}')
        if bottom:
            bx, by, bw, bh = bottom
            pos = (cx + rw * ((bx + bw / 2) / w - .5), cy + rh * ((by + bh / 2) / h - .5))
            sample = f"document.querySelector('#screen').getContext('2d').getImageData({bx+bw//2},{by+bh//4},1,1).data"
            assert tab.until(sample + '[2] === 251 && ' + sample + '[1] === 0', 4), name
            tab.touch('touchStart', {1: pos})
            assert tab.until('Math.abs(dsInput.x-128)<=1 && Math.abs(dsInput.y-96)<=1', 3), (name, tab.js('dsInput'))
            assert tab.until(sample + '[1] === 251', 4), name
            tab.touch('touchEnd', {})
            assert tab.until(sample + '[1] === 0', 4), name
        if not swapped or mode != 'single':
            # The top LCD stays read-only, even when the two swap places.
            u, v = (.9, .875) if swapped and mode == 'focus' else (.5, .75) if swapped else (.4, .25)
            tab.touch('touchStart', {1: (cx + rw * (u-.5), cy + rh * (v-.5))})
            assert tab.js('dsInput.x === -1 && dsInput.pad === 0'), name
            tab.touch('touchEnd', {})

    # Keep the pen and A down through the menu. Swapping releases the
    # stylus and no other active control.
    cx, cy, w, h = tab.center('#screen')
    fingers = {1: (cx, cy + h / 4), 2: tab.center('#a')[:2]}
    tab.touch('touchStart', fingers)
    assert tab.until('dsInput.pad === 256 && dsInput.x >= 0', 3)
    fingers[3] = tab.center('#dsscreens')[:2]
    tab.touch('touchStart', fingers)
    assert tab.until("!document.getElementById('dsmenu').hidden", 3)
    assert tab.js("""(() => {
        const tip = document.querySelector('#dsmenu #dsready');
        if (!tip) return false;
        const r = tip.getBoundingClientRect();
        return r.width && r.height && r.top >= 0 && r.bottom <= innerHeight && r.right <= innerWidth;
    })()"""), 'Local Wireless instructions clipped in Screens'
    shot(tab, args, f'screens-{width}')
    fingers[4] = tab.center('#dsswap')[:2]
    tab.touch('touchStart', fingers)
    assert tab.until('dsInput.pad === 256 && dsInput.x === -1 && dsInput.release', 3), tab.js('dsInput')
    tab.touch('touchCancel', {})
    first = (0, 0, 256, 192)
    check('stacked', True, 256, 384, first)
    pick('[data-view=focus]')
    check('focus', True, 320, 192, first)
    pick('#dsswap')
    check('focus', False, 320, 192, (256, 144, 64, 48))
    pick('[data-view=single]')
    check('single', False, 256, 192, None)
    pick('#dsswap')
    check('single', True, 256, 192, first)
    pick('#dsswap')
    pick('[data-view=stacked]')
    colors(tab, False)


def display_modes(tab, args, width):
    def pick(selector):
        play.screen_menu(tab, True)
        play.tap(tab, selector)
        assert tab.until("document.querySelector('#dsmenu').hidden", 3)

    def held(mask):
        return tab.until(f'(dsInput.pad || 0) === {mask}', 3)

    def record(mode):
        shot(tab, args, f'{mode}-touch-{width}')

    # Put the touch LCD first and show it alone. The overlay must resolve
    # the same physical tap differently when the pad covers that LCD.
    pick('[data-view=single]')
    pick('#dsswap')
    play.display_modes(tab, held, True, record)
    assert tab.js("document.querySelector('#dsswap').getAttribute('aria-pressed') === 'true'"), 'the layout changed with the pad'
    for mode in ('overlay', 'screen'):
        play.display_choice(tab, mode, True)
        assert tab.js("document.querySelector('[data-view=single]').getAttribute('aria-pressed') === 'true' && "
                      "document.querySelector('#dsswap').getAttribute('aria-pressed') === 'true'")
        cx, cy, w, h = tab.center('#screen')
        sample = "document.querySelector('#screen').getContext('2d').getImageData(64,32,1,1).data[1]"
        assert tab.until(sample + ' === 0', 4)
        if mode == 'overlay':
            # Exercise an actual overlap. A contact that starts on a key
            # cannot become a pen when it drags back into the game.
            for selector, bit in [('#select', 4), ('#y', 2), ('#l', 1024), ('#r', 2048)]:
                x, y = tab.center(selector)[:2]
                if abs(x-cx) < w/2 and abs(y-cy) < h/2:
                    tab.touch('touchStart', {1:(x, y)})
                    assert held(bit) and tab.js('dsInput.x === -1'), (selector, tab.js('dsInput'))
                    tab.touch('touchMove', {1:(cx, cy)})
                    assert tab.js('dsInput.x === -1'), 'a pad drag became a pen stroke'
                    tab.touch('touchEnd', {})
                    assert held(0)
                    break
            else:
                assert width not in (320, 568), 'no overlapping key in small display test'
        fingers = {1: (cx, cy)}
        tab.touch('touchStart', fingers)
        assert tab.until('Math.abs(dsInput.x-128)<=1 && Math.abs(dsInput.y-96)<=1 && !dsInput.pad', 4), (mode, tab.js('dsInput'))
        assert tab.until(sample + ' === 251', 4), mode
        if mode == 'overlay':
            fingers[2] = tab.center('#a')[:2]
            tab.touch('touchStart', fingers)
            assert held(256) and tab.js('dsInput.x>=0'), tab.js('dsInput')
        fingers[1] = (cx, max(1, cy-h/2-2))
        tab.touch('touchMove', fingers)
        assert tab.until('dsInput.x === -1 && dsInput.y === -1', 4)
        if mode == 'overlay':
            assert held(256)
        tab.touch('touchCancel', {})
        assert held(0) and tab.until(sample + ' === 0', 4)
    play.display_choice(tab, 'standard', True)
    pick('#dsswap')
    pick('[data-view=stacked]')
    colors(tab, False)


# The speed that the guest's page asks of a browser (ds-worker.js).
ENOUGH, NEVER_ENOUGH = 'const ENOUGH = 20e3', 'const ENOUGH = 1e12'


def radio_button(peer, value):
    until = time.monotonic() + 5
    while time.monotonic() < until:
        frame = peer.recv(2065)
        assert frame[:3] == b'DS\x02' and frame[4] == 1 and len(frame) <= 2064
        if frame[3] == 0 and frame[52] == value:
            return
    raise AssertionError(f'no DS radio packet carrying {value}')


def session(tmp, args, browser, mode):
    lcd = mode == 'display'
    room = tmp / mode
    room.mkdir(mode=0o700)
    title = 'Zyper LCD Test' if lcd else 'Zyper <A> & B'
    rom = tmp / ('display.nds' if lcd else f'{title}.nds')
    extra = ['--label', title] if lcd else []
    game = display.cartridge() if lcd else cartridge()
    if mode in ('association', 'reverse'):
        game = cartridge(ASSOCIATION)
    rom.write_bytes(game + bytes(131072))  # multiple WS chunks
    page = browser.tab()
    proc = subprocess.Popen([args.broker, '--browser', '--bind', '127.0.0.1', '--port', '0', '--dir', room,
                             '--rom', rom, '--web', tmp / 'web', '--lang', 'en', *extra],
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
    try:
        port = int(line(proc, 'PORT ').split()[1])
        word = line(proc, '')
        if word.startswith('DIRECT '):
            word = line(proc, '')
        _, key, pin, _ = word.split()
        url = f'http://127.0.0.1:{port}/play/'
        target = f'http://zyperos.local:{port}/' if mode == 'decline' else url + '#' + key
        assert page.open(target, before=TRACE)
        if mode == 'slow':
            assert page.until("document.getElementById('dsjoin').dataset.stage === 'slow'", 10)
            assert page.js("document.querySelector('#dsline').textContent === FRAME.t('play.ds.slow') && "
                           "document.querySelector('#dsactivity').hidden && !playStats.frame && !location.hash")
            shot(page, args, 'slow')
            # The guest opens the same invitation in a browser that can play.
            worker = tmp / 'web/play/ds-worker.js'
            worker.write_text(worker.read_text().replace(NEVER_ENOUGH, ENOUGH))
            page.close()
            page = browser.tab()
            assert page.open(url + '#' + key, before=TRACE)
            line(proc, 'JOINED')
            print('DS: a slow browser says so and leaves the invitation unused')
            return
        assert page.js('location.href') == url
        if mode == 'decline':
            say = play.words('en')
            play.says_gate(page, '', 'typed by hand, the address shows the gate of every system')
            shot(page, args, 'code')
            play.type_pin(page, '0000' if int(pin) else '1111')
            line(proc, 'WRONG 1')
            play.says_gate(page, play.wrong_left(say, 4), 'a wrong PIN')
            play.type_pin(page, pin)
        line(proc, 'JOINED')
        line(proc, 'SEND ')
        assert page.until(f"document.getElementById('dstitle').textContent === {json.dumps(title)}")
        assert page.js("!document.querySelector('#dstitle *') && !document.querySelector('input[type=file]')")
        # The tab keeps what let it in, and nothing else, until the match ends
        assert page.js('!location.hash && !localStorage.length && sessionStorage.length === 1')
        assert play.kept(page) == (pin if mode == 'decline' else key)
        assert page.js('playStats.frame === 0')
        if lcd:
            assert page.until("document.getElementById('dsjoin').dataset.stage === 'request'", 4)
            assert page.js("document.getElementById('dsready').hidden")
            shot(page, args, 'approval')
        if mode == 'decline':
            proc.stdin.write(b'NO\n')
            line(proc, 'ERROR declined')
            assert page.until("document.getElementById('dsjoin').dataset.stage === 'declined'", 6), page.js('dsSteps')
            assert page.js("!document.getElementById('dsjoin').hidden && !playStats.frame && document.querySelector('#dsline').textContent === FRAME.t('play.ds.declined')")
            print('DS: local redirect, PIN retry, automatic request and host refusal')
            return
        if mode == 'corrupt':
            # Corrupt the final byte in this test's own synthetic file after
            # GAME and before the server reads the chunks. Keep its exact size.
            with rom.open('r+b') as out:
                out.seek(-1, os.SEEK_END)
                out.write(b'x')
            proc.stdin.write(b'YES\n')
            assert page.until("document.querySelector('#dsline').textContent === FRAME.t('play.ds.checksum')")
            assert page.js('playStats.frame === 0')
            line(proc, 'ERROR ')
            print('DS: corrupt transfer never reached the lobby')
            return
        proc.stdin.write(b'YES\n')
        if lcd:
            loading(page, args)
            stages(page, rom.stat().st_size)
        line(proc, 'LOBBY NDS')
        assert page.js('playStats.frame === 0')
        if mode == 'cancel':
            proc.stdin.write(b'NO\n')
            line(proc, 'ERROR declined')
            assert page.until("document.querySelector('#dsline').textContent === FRAME.t('play.ds.canceled')", 6)
            assert page.js("!document.getElementById('dsjoin').hidden && !playStats.frame")
            print('DS: host canceled after transfer')
            return
        proc.stdin.write(b'YES\n')  # launcher countdown expires
        line(proc, 'READY NDS')
        if mode in ('association', 'reverse'):
            reverse = mode == 'reverse'
            if reverse:
                page.js("""document.addEventListener('keydown', e => {
                    if (e.code !== 'KeyX') return;
                    const ch = new MessageChannel();
                    ch.port1.onmessage = e => { window.dsHost = e.data; };
                    dsTest.postMessage({testHoldA:true}, [ch.port2]);
                }, {once:true})""")
                page.key('x', True)
                assert page.until("window.dsHost === 'ready'", 5)
            extra = ['--client'] if reverse else []
            subprocess.run([args.native, rom, room / 'play.sock', '180', *extra], check=True, timeout=30)
            if reverse:
                page.key('x', False)
                assert page.until("window.dsHost === 'accepted'", 5), 'no successful browser CMD slot'
            assert page.js('playStats.frame > 0')
            print('DS: wireless host', 'browser' if reverse else 'native', 'browser frames', page.js('playStats.frame'))
            return
        with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as peer:
            peer.settimeout(5)
            peer.connect(str(room / 'play.sock'))
            assert page.until('playStats.frame >= 3')
            assert page.drawn()[1] == (256, 384)
            if lcd:
                guidance(page, args)
                for width, height in [(568, 320), (320, 568), (390, 844), (844, 390)]:
                    controls(page, args, width, height)
                    layouts(page, args, width)
                    display_modes(page, args, width)
                assert page.until('playStats.sound.played >= 2 && playStats.acks === 0')
                print('DS: QR, transfer, 256x384, all layouts and swaps, stylus, MIC, audio')
            else:
                for key, word in [('x', 1), ('z', 2)]:
                    page.key(key, True)
                    radio_button(peer, word)
                    page.key(key, False)
                    radio_button(peer, 0)
                print('DS: A and B over radio')
        assert page.until("document.querySelector('#game').dataset.state === 'ended'")
    finally:
        page.close()
        if proc.poll() is None:
            proc.terminate()
        proc.wait(timeout=5)


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--broker', type=Path, default=ROOT / 'build-native/zypernet')
    cli.add_argument('--shots', type=Path)
    cli.add_argument('--stall-ms', type=int, default=0,
                     help='pause only the association test worker at frames 24, 48, 72 and 96')
    cli.add_argument('--native', type=Path, help='also run the native DS host from web/native.c')
    cli.add_argument('--association-only', action='store_true', help='time a browser joining a native host')
    cli.add_argument('--load-workers', type=int, default=0, help='competing CPU workers during the timing test (0..4)')
    opts = cli.parse_args()
    if opts.association_only and opts.stall_ms:
        cli.error('use --stall-ms separately from --association-only')
    if opts.association_only and not opts.native:
        cli.error('--association-only requires --native')
    if not 0 <= opts.load_workers <= 4 or (opts.load_workers and not opts.association_only):
        cli.error('--load-workers requires --association-only and a count from 0 to 4')
    if not 0 <= opts.stall_ms <= 128 or (opts.stall_ms and not opts.native):
        cli.error('--stall-ms needs --native and a delay of 0 to 128 ms')
    with tempfile.TemporaryDirectory(prefix='ds-web-') as directory:
        temp = Path(directory).resolve()
        play.page_root(temp / 'web')
        for name in ['menu.ttf', 'title.ttf']:
            font = ROOT / 'design/fonts' / name
            if font.is_file():
                shutil.copyfile(font, temp / 'web/play' / name)
        (temp / 'web/ds').mkdir()
        for name in ['ds.js', 'ds.wasm']:
            shutil.copyfile(wasm_dir() / name, temp / 'web/ds' / name)
        play.CHROME_FLAGS.append('--host-resolver-rules=MAP zyperos.local 127.0.0.1')
        if opts.association_only:
            from timing import pressure
            with pressure(opts.load_workers):
                app = play.Browser(play.rs.CHROME, temp / 'profile')
                try:
                    session(temp, opts, app, 'association')
                finally:
                    app.close()
            raise SystemExit(0)
        app = play.Browser(play.rs.CHROME, temp / 'profile')
        try:
            for name in ['slow', 'decline', 'corrupt', 'cancel', 'display', 'radio']:
                worker = temp / 'web/play/ds-worker.js'
                if name == 'slow':
                    assert ENOUGH in worker.read_text()
                    worker.write_text(worker.read_text().replace(ENOUGH, NEVER_ENOUGH))
                if name == 'display':
                    original = worker.read_text()
                    worker.write_text(HOLD_CHUNKS + original)
                session(temp, opts, app, name)
                if name == 'display':
                    worker.write_text(original)
            if opts.native:
                if opts.stall_ms:
                    # Add a test hook only to the isolated worker copy. Keep
                    # elapsed times and slot counts as evidence, not thresholds.
                    with (temp / 'web/play/ds-worker.js').open('a') as copy:
                        copy.write('''
const deliver = self.postMessage.bind(self);
self.postMessage = (data, ...rest) => {
    deliver(data, ...rest);
    if (data.frame && data.frame <= 96 && data.frame %% 24 === 0) {
        const end = performance.now() + %d;
        while (performance.now() < end) {}
    }
};
''' % opts.stall_ms)
                    print('DS: four simulated stalls of', opts.stall_ms, 'ms')
                session(temp, opts, app, 'association')
                worker.write_text(original + BROWSER_HOST)
                session(temp, opts, app, 'reverse')
        finally:
            app.close()

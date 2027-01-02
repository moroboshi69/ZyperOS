#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The Nintendo 64 page's controls in headless Chrome against the local ZyperNet and its shared file."""
import argparse
import base64
import importlib.util
import mmap
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

import scratch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/zypernet'))
from guests import BUTTONS_AT, DEMAND_AT, FLAGS_AT, MAGIC, STICK_AT  # the share's head
SPEC = importlib.util.spec_from_file_location('play_check', ROOT / 'tools/play-check.py')
p = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(p)


class N64(p.Rig):
    def start(self, picture):
        self.feed = subprocess.Popen([p.FEED, '--share', self.share, '--buttons', '0xfdfb', '--players', '2',
                                      '--fps', '60', '--sound', '32768'], stdout=subprocess.DEVNULL)
        assert p.wait_for(lambda: self.share.exists() and self.share.stat().st_size >= p.SHARE_SIZE, 10)
        with self.share.open('r+b') as f:
            self.m = mmap.mmap(f.fileno(), p.SHARE_SIZE)
            # The feed writes the magic last
            assert p.wait_for(lambda: self.word(0) == MAGIC, 10)
            if not picture:
                struct.pack_into('<I', self.m, FLAGS_AT, 1)
        assert self.word(BUTTONS_AT) == 0xfdfb
        self.serve('0')

    def controls(self):
        return self.pad, *struct.unpack_from('<hh', self.m, STICK_AT)


def shot(tab, folder, name):
    if folder:
        folder.mkdir(exist_ok=True, parents=True)
        (folder / (name + '.png')).write_bytes(base64.b64decode(tab.dt.call('Page.captureScreenshot')['data']))


def test(tab, rig, args, video):
    def wait(bits, x=0, y=0):
        def matches():
            got, sx, sy = rig.controls()
            return got == bits and abs(sx-x) <= 4 and abs(sy-y) <= 4
        assert p.wait_for(matches, 3), (rig.controls(), bits, x, y)

    def lift():
        tab.touch('touchEnd', {})
        wait(0)

    trace = """window.errors=[]; addEventListener('error',e=>errors.push(e.message));
    window.packets=[]; window.legacy=0;
    const send=WebSocket.prototype.send;
    WebSocket.prototype.send=function(data){
        if(data[0]===0x50) legacy++;
        if(data[0]===0x4a) packets.push(Array.from(data));
        return send.call(this,data);
    };"""
    assert tab.open(rig.origin+'/play/', before=trace)
    assert tab.until("document.querySelector('#game').dataset.state === 'playing'", 8), tab.js('[errors, document.body.innerText]')
    assert tab.js('!!window.PlayN64')
    assert tab.until('packets.length > 0', 3)
    assert tab.js("document.getElementById('picsw').hidden") != video
    assert tab.js("document.getElementById('n64only').hidden") == video
    if video:
        assert tab.until('playStats.frame > 0', 5)
    for w,h in ((320,568),(568,320),(390,844),(844,390)):
        p.phone_size(tab,w,h)
        print('testing',w,h,video)
        shot(tab,args.shots,f'n64-{w}-{"normal" if video else "controller"}')
        for name, bit in [('a',1),('b',2),('z',256),('l',1024),('r',2048),('start',8),
                          ('cu',4096),('cd',8192),('cl',16384),('cr',32768)]:
            tab.touch('touchStart',{1:tab.center('#'+name)[:2]})
            wait(bit)
            lift()
        cx,cy,d,_=tab.center('#stick')
        points={1:(cx,cy)}
        tab.touch('touchStart',points)
        points[1]=(cx+d*.17,cy)
        tab.touch('touchMove',points)
        assert p.wait_for(lambda: 13000 < rig.controls()[1] < 18000, 3), rig.controls()
        points[1]=(cx,cy-d*.43)
        tab.touch('touchMove',points)
        wait(0,0,-32767)
        points[2]=tab.center('#a')[:2]
        points[3]=tab.center('#z')[:2]
        tab.touch('touchStart',points)
        wait(257,0,-32767)
        assert tab.until("packets.slice(-2).filter(a=>String(a)==='74,1,1,0,0,1,128').length===2", 3)
        shot(tab,args.shots,f'n64-{w}-held' if video else f'n64-{w}-controller-held')
        tab.touch('touchCancel',{})
        wait(0)
        dx,dy,size,_=tab.center('#dpad')
        tab.touch('touchStart',{1:(dx-size*.32,dy)})
        wait(64)
        lift()
        if video:
            p.display_choice(tab,'overlay')
            shot(tab,args.shots,f'n64-{w}-overlay')
            tab.touch('touchStart',{1:tab.center('#cu')[:2]})
            wait(4096)
            lift()
            p.display_choice(tab,'screen')
            assert tab.js("!document.getElementById('stick').getClientRects().length")
            tab.key('x',True)
            wait(1)
            tab.key('x',False)
            wait(0)
            p.display_choice(tab,'standard')
            tab.js('typed1=false;keyboardHere()')
        assert not tab.js('errors'),tab.js('errors')
    def send(key, down):
        code = 'Space' if key == ' ' else 'Key' + key.upper()
        tab.dt.call('Input.dispatchKeyEvent', type='keyDown' if down else 'keyUp', key=key,
                    code=code, windowsVirtualKeyCode=ord(key.upper()), nativeVirtualKeyCode=ord(key.upper()))

    send('w',True)
    wait(0,0,-32767)
    tab.key('Shift',True)
    wait(0,0,-11468)
    send(' ',True)
    wait(256,0,-11468)
    send('l',True)
    wait(33024,0,-11468)
    shot(tab,args.shots,'n64-keys' if video else 'n64-keys-controller')
    tab.js("dispatchEvent(new Event('blur'))")
    wait(0)
    for key in (' ', 'l', 'w'):
        send(key,False)
    tab.key('Shift',False)
    # Chromium cannot enumerate a physical pad in a headless container.
    # Supply standard Gamepad positions and pass them through the real poll.
    tab.js('''(() => {
        const buttons = Array.from({length:17},()=>({pressed:false}));
        buttons[0].pressed=buttons[6].pressed=buttons[14].pressed=true;
        window.controller = {mapping:'standard',connected:true,buttons,axes:[0.56,0,0,1]};
        Object.defineProperty(navigator,'getGamepads',{value:()=>[window.controller]});
        dispatchEvent(new Event('gamepadconnected'));
    })()''')
    wait(1|256|64|8192,16384,0)
    tab.js("window.controller.connected=false;dispatchEvent(new Event('gamepaddisconnected'))")
    wait(0)
    assert not tab.js('errors'), tab.js('errors')
    assert tab.js('legacy === 0'), 'legacy message sent before N64 negotiation'
    if video:
        # A hardware renderer can fail after the controller is already in
        # use. Keep the seat and held key, and restore the touch controls.
        p.display_choice(tab, 'screen')
        tab.key('x', True)
        wait(1)
        struct.pack_into('<I', rig.m, FLAGS_AT, 1)
        assert tab.until("!document.getElementById('n64only').hidden && document.getElementById('picsw').hidden", 5)
        assert tab.js("document.getElementById('stick').getClientRects().length > 0")
        assert rig.guests == 1 and rig.word(DEMAND_AT) & 4 == 0
        wait(1)
        tab.key('x', False)
        wait(0)
        tab.touch('touchStart', {1: tab.center('#cu')[:2]})
        wait(4096)
        lift()
        assert not tab.js('errors'), tab.js('errors')
        print('Nintendo 64 live controller fallback passed')
    print('Nintendo 64 pad passed with video' if video else 'Nintendo 64 controller-only mode passed')


def main():
    cli=argparse.ArgumentParser()
    cli.add_argument('--shots',type=Path)
    args=cli.parse_args()
    with tempfile.TemporaryDirectory() as h:
        home=Path(h)
        p.page_root(home/'web')
        browser=p.Browser(p.rs.CHROME,home/'browser')
        try:
            for video in [True,False]:
                folder=home/str(video)
                folder.mkdir()
                rig=N64(folder,home/'web',video)
                tab=browser.tab()
                try:
                    test(tab,rig,args,video)
                except Exception:
                    print('error state',tab.js('[errors,document.body.innerText]'),flush=True)
                    shot(tab,args.shots,'failure')
                    raise
                finally:
                    tab.close()
                    rig.close()
        finally:
            browser.close()


if __name__=='__main__':
    scratch.programs()             # those it starts end with it
    main()

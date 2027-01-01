#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-cable-menu: a computer plugged in on the home, with MENU open, over
Game Details, on a full page and with Quick Settings up is told of on a toast
(src/usbdrive_screen.h, usb_computer_say), once, and what the player was on
stays, its cursor too: nothing opens, and the handheld only charges. The real launcher in desk mode's dummy window, with xferopen-check's
stand-in cable.

    python3 tools/cable-menu-check.py       (make check-cable-menu, after make native)
    python3 tools/cable-menu-check.py --binary PATH    another launcher's walk
"""
import importlib.machinery
import importlib.util
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import deskwalk as dw  # noqa: E402
import scratch  # noqa: E402

BINARY = ROOT / 'build-native/zyperos'
fails = []


def check(ok, what):
    print(('  ok   ' if ok else '  FAIL ') + what)
    if not ok:
        fails.append(what)
    return ok


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    m = importlib.util.module_from_spec(spec)
    loader.exec_module(m)
    return m


def walk(tmp, card, desk, cable, name, way):
    run = tmp / name
    (run / 'flags').mkdir(parents=True)
    root = run / 'cable'
    cable(root, True, 'not attached', False, False)
    (root / 'peer').write_text('none\n')
    env = desk.card_env(card, None)
    env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1', ZYPEROS_DESK_SOCK=str(run / 's'),
               ZYPEROS_FLAG_DIR=str(run / 'flags'), ZYPEROS_CTL_DIR=str(run / 'ctl'),
               ZYPEROS_DESK_CABLE=str(root), ZYPEROS_DESK_CABLE_DELAY_MS='0')
    env.pop('ZYPEROS_HEADLESS', None)
    subprocess.run([str(BINARY), '--set', 'tour.done=1'], env=env, check=True, stdout=subprocess.DEVNULL)
    with open(run / 'log', 'w') as out:
        p = subprocess.Popen([str(BINARY), '--device', 'pixel2'], env=env, stdout=out, stderr=subprocess.STDOUT)
    w = dw.Walk(run / 's', p, run / 'log')
    try:
        if not check(w.up('systems') and way(w), f'{name}: up, with no computer ("{w.state().get("screen")}")'):
            return
        was = w.state()
        cable(root, True, 'configured', True, True)
        check(dw.cable_told(w) and dw.until(lambda: dw.TOLD in w.drawn()), f'{name}: a toast says a computer is there')
        # Five looks at the cable: nothing they do later is another word
        time.sleep(1)
        now = w.state()
        check((now.get('screen'), now.get('cursor')) == (was.get('screen'), was.get('cursor')),
              f'{name}: it is up still, the cursor where it was ("{was.get("screen")}", then "{now.get("screen")}")')
        check(w.text().count('usb: told of a computer') == 1, f'{name}: said once')
        check((root / 'gadget/UDC').read_text().split('\n')[0] == '', f'{name}: charging only, the link let go')
    finally:
        if p.poll() is None:
            p.kill()
        p.wait()


def main():
    global BINARY
    if len(sys.argv) == 3 and sys.argv[1] == '--binary':
        BINARY = Path(sys.argv[2]).resolve()
    if not BINARY.is_file():
        print(f'check-cable-menu: {BINARY} missing (make native)')
        return 1
    desk, rs = module('desk', ROOT / 'tools/desk'), module('readme_shots', ROOT / 'tools/readme-shots.py')
    cable = module('xferopen_check', ROOT / 'tools/xferopen-check.py').cable
    tmp = Path(scratch.folder('zycm-'))
    rs.demo_card(tmp / 'card', None, {'artwork': {}})

    def details(w):
        w.step('a', 'games')
        w.press('x')
        return dw.until(lambda: w.state().get('screen') not in ('games', None))

    def storage(w):
        return (w.leaves('menu') and w.tab('System') and w.to('down', 'Storage', 'System', most=24) and
                w.step('a', 'Storage'))
    for name, way in (('the home', lambda w: True), ('MENU', lambda w: w.step('menu', 'Games')), ("Game Details", details),
                      ('a full page', storage), ('Quick Settings', lambda w: w.step('select', dw.SHEET))):
        walk(tmp, tmp / 'card', desk, cable, name, way)
    print(f'check-cable-menu: {"ok" if not fails else f"{len(fails)} FAIL"}')
    return bool(fails)


if __name__ == '__main__':
    sys.exit(main())

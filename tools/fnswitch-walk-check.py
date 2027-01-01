#!/usr/bin/env python3
"""check-fnswitch-walk: MENU > System's rows as drawn are the rows the keys
act on, with an FN switch and without one (DESIGN.md 11.82).

FN Switch is a row only where the handheld has the switch. Its flag once
went into the rows MENU draws and not into the rows its keys and its opening
count (src/sysmenu_screen.c, menu_dev), so on a handheld with no switch every
row under it was one off: the cursor drawn on Storage, A opened LED Lights.
This walks the real launcher (build-native/zyperos, make native) in desk
mode's dummy window on the README's demonstration card, as the Brick and the
Smart Pro (a switch) and as the Pixel 2 and the R36S (none):

  - System's rows, read off the cursor: FN Switch there with a switch, under
    Sticks or Rewind and Speed and over Power Button, and not there without one;
  - A on Storage opens Storage, and B comes back on it;
  - with a switch, A on FN Switch opens its list, headed FN Switch, and B
    comes back on the row.

Then, as the Pixel 2 with every LED light kept dark from before
(src/lightsdark.h): the start says so for the gauge (its file), MENU's LED
Lights row counts no part on, a part that is on says Lights Off on the page,
and A on it, or on the Color of a board with one light, lights them all as they were, kept.

Then as the Brick with its FN switch on Lights Off and on: the page is the
settings, each part turned over both ways, and the lights stay dark.

Every wait is for an event, never a time or a count of frames
(tools/deskwalk.py).

    python3 tools/fnswitch-walk-check.py          (make check-fnswitch-walk, after make native)
    python3 tools/fnswitch-walk-check.py --binary PATH    another launcher's walk
"""
import argparse
import importlib.machinery
import importlib.util
import os
import sqlite3
import subprocess
import sys
import tempfile
from contextlib import closing
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import deskwalk as dw  # noqa: E402
import scratch  # noqa: E402

fails = []


def check(ok, what):
    print(('  ok   ' if ok else '  FAIL ') + what)
    if not ok:
        fails.append(what)


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    m = importlib.util.module_from_spec(spec)
    loader.exec_module(m)
    return m


def walk(binary, env, tmp, device, switch):
    sock = Path(tempfile.gettempdir()) / f'zyfn-{os.getpid()}-{device}.sock'
    sock.unlink(missing_ok=True)
    log = tmp / f'{device}.log'
    # Desk mode in SDL's dummy window, as every desk mode check runs it: no
    # window or sound on the computer, desk mode on anyway (src/device/desk.c)
    e = dict(env, ZYPEROS_DESK_SOCK=str(sock), SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy',
             ZYPEROS_DESK_FORCE='1')
    e.pop('ZYPEROS_HEADLESS', None)
    proc = subprocess.Popen([str(binary), '--device', device], env=e,
                            stdout=open(log, 'w'), stderr=subprocess.STDOUT)
    w = dw.Walk(sock, proc, log)
    try:
        print(f'as the {device}, {"with" if switch else "without"} an FN switch:')
        check(w.up('systems') and w.leaves('menu') and w.tab('System'), 'MENU > System')
        rows = w.rows(most=24)
        has = 'FN Switch' in rows
        check(has == switch, f'FN Switch {"there" if switch else "not there"} ({", ".join(rows)})')
        if switch and has:
            k = rows.index('FN Switch')
            check(k > 0 and rows[k - 1] in ('Sticks', 'Rewind and Speed') and k + 1 < len(rows) and
                  rows[k + 1] == 'Power Button', 'under Sticks or Rewind and Speed, over Power Button')
        check(w.to('down', 'Storage', 'System', most=24) and w.step('a', 'Storage'),
              'A on Storage opens Storage')
        check(w.step('b', 'System', 'Storage'), 'B: back on Storage')
        if switch:
            check(w.to('up', 'FN Switch', 'System', most=24) and w.step('a', 'FN Switch'),
                  'A on FN Switch opens its list')
            check(w.step('b', 'System', 'FN Switch'), 'B: back on FN Switch')
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()
        sock.unlink(missing_ok=True)


def values(w):
    """Every menu row's value drawn so far, each said once a run (src/ui.c's
    "fit: value: ")"""
    return [part.split('\n', 1)[0] for part in w.text().split('fit: value: ')[1:]]


def counted(w):
    """MENU's LED Lights row said how many parts are on"""
    return [v for v in values(w) if v == 'All on' or v.endswith(' on')]


def dark(binary, env, tmp, card, device, row, tree=None):
    """`row`: the page's row that says Lights Off and gets A. `tree`: a board's
    device tree, for a light of one color that goes dark"""
    db = card / 'userdata/zyperos.db'

    def kept():
        with closing(sqlite3.connect(db)) as c:
            got = c.execute("SELECT value FROM settings WHERE key='lightsdark'").fetchone()
        return got and got[0]

    with closing(sqlite3.connect(db)) as c, c:
        c.execute("INSERT OR REPLACE INTO settings(key,value) VALUES('lightsdark','1')")
    flags = tmp / f'dark-flags-{device}'
    flags.mkdir()
    sock = Path(tempfile.gettempdir()) / f'zyfn-{os.getpid()}-dark-{device}.sock'
    sock.unlink(missing_ok=True)
    log = tmp / f'dark-{device}.log'
    e = dict(env, ZYPEROS_DESK_SOCK=str(sock), SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy',
             ZYPEROS_DESK_FORCE='1', ZYPEROS_FLAG_DIR=str(flags))
    if tree:
        e['ZYPEROS_DEVTOOLS_ROOT'] = str(tree)
    e.pop('ZYPEROS_HEADLESS', None)
    proc = subprocess.Popen([str(binary), '--device', device], env=e,
                            stdout=open(log, 'w'), stderr=subprocess.STDOUT)
    w = dw.Walk(sock, proc, log)
    try:
        print(f'as the {device}, its lights kept dark:')
        ok = w.up('systems')
        check(ok and (flags / 'gauge-dark').exists(), 'the start says it, for a gauge that knows nothing of it')
        ok = ok and w.step('menu', None) and dw.until(lambda: w.state().get('screen', '') != '')
        for _ in range(8):
            if not ok or w.at('System'):
                break
            w.step('r1', None)
        check(ok and w.to('down', 'LED Lights', 'System', most=24) and not counted(w),
              f'MENU: no part counted as on ({counted(w)})')
        n = len(values(w))
        ok = w.step('a', 'LED Lights')
        ok = ok and dw.until(lambda: 'Lights Off' in values(w)[n:])
        page = values(w)[n:]
        check(ok and 'Lights Off' in page, f'the page: a row that is on says Lights Off ({page})')
        ok = ok and (not row or w.to('down', row, 'LED Lights'))
        w.step('a', 'LED Lights', then=lambda: not (flags / 'gauge-dark').exists())
        check(ok and kept() == '0' and not (flags / 'gauge-dark').exists(),
              f'A on {row or "a part"}: lit again, and kept so (kept {kept()})')
        check('desk: side lights set' not in w.text(), f'A on {row or "a part"}: as they were, nothing set anew')
        if tree:
            return
        check(w.step('b', 'System', 'LED Lights') and dw.until(lambda: bool(counted(w))),
              f'MENU counts the parts again ({counted(w)})')
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()
        sock.unlink(missing_ok=True)


def held(binary, env, tmp, card):
    """The FN switch on Lights Off, on: the page's rows are the settings and A
    turns one over both ways, with the switch's note once over them"""
    db = card / 'userdata/zyperos.db'
    with closing(sqlite3.connect(db)) as c, c:
        c.execute("INSERT OR REPLACE INTO settings(key,value) VALUES('fnswitch','lightsoff')")
    flags = tmp / 'held-flags'
    flags.mkdir()
    sock = Path(tempfile.gettempdir()) / f'zyfn-{os.getpid()}-held.sock'
    sock.unlink(missing_ok=True)
    log = tmp / 'held.log'
    e = dict(env, ZYPEROS_DESK_SOCK=str(sock), SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy',
             ZYPEROS_DESK_FORCE='1', ZYPEROS_FLAG_DIR=str(flags), ZYPEROS_FN_SWITCH='on')
    e.pop('ZYPEROS_HEADLESS', None)
    proc = subprocess.Popen([str(binary), '--device', 'brick'], env=e,
                            stdout=open(log, 'w'), stderr=subprocess.STDOUT)
    w = dw.Walk(sock, proc, log)
    said = lambda: [l.split('side lights set: ', 1)[1] for l in w.text().splitlines() if 'side lights set: ' in l]
    try:
        print('as the brick, its FN switch holding the lights dark:')
        ok = w.up('systems') and w.step('menu', None) and dw.until(lambda: w.state().get('screen', '') != '')
        for _ in range(8):
            if not ok or w.at('System'):
                break
            w.step('r1', None)
        check(ok and w.to('down', 'LED Lights', 'System', most=24) and not counted(w),
              f'MENU: no part counted as on ({counted(w)})')
        n = len(values(w))
        ok = w.step('a', 'LED Lights')
        # On itself can have been said on one of MENU's own rows, and is not said again: the
        # page's other value, and below what A does to a row
        # and its row is under the parts, past the first screen of them
        ok = ok and w.to('down', 'Color', 'LED Lights') and dw.until(lambda: 'Theme Accent' in values(w)[n:])
        page = values(w)[n:]
        check(ok and 'On' in values(w) and 'Lights Off' not in page, f'the page: each row its own setting ({page})')
        ok = ok and w.to('up', 'Low Battery', 'LED Lights')
        before = len(said())
        w.step('a', 'LED Lights', then=lambda: len(said()) > before)
        w.step('a', 'LED Lights', then=lambda: len(said()) > before + 1)
        got = said()[before:]
        check(ok and len(got) == 2 and got[0] != got[1], f'A turns a part over, both ways, under the switch ({got})')
        check((flags / 'gauge-dark').exists(), 'and the lights stay dark')
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()
        sock.unlink(missing_ok=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--binary', default=str(ROOT / 'build-native/zyperos'))
    args = ap.parse_args()
    binary = Path(args.binary)
    if not binary.is_file():
        print(f'check-fnswitch-walk: {binary} missing (make native)')
        return 1
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(scratch.folder('zyperos-fnswitch-walk-'))
    card = tmp / 'card'
    rs.demo_card(card, None, {'artwork': {}})
    desk.card_sounds(card)
    env = desk.card_env(card, None)
    # A system with no cardslot: the R36S's Storage one page, as the Pixel 2's
    system = tmp / 'system-without'
    system.write_text('has\n')
    env['ZYPEROS_SYSTEM_FILE'] = str(system)
    subprocess.run([str(binary), '--set', 'tour.done=1'], env=env, check=True, stdout=subprocess.DEVNULL)
    for device, switch in (('brick', True), ('smartpro', True), ('pixel2', False), ('r36s', False)):
        walk(binary, env, tmp, device, switch)
    dark(binary, env, tmp, card, 'pixel2', None)
    # A board with a blue alone, on a line that goes dark (src/sidelights.h's
    # side_one_read): Blue on a new card
    node = tmp / 'tree/sys/class/leds/blue:status/device/of_node/led-1'
    node.mkdir(parents=True)
    (node / 'led-low-color').write_bytes(b'blue\0')
    (node / 'led-goes-dark').write_bytes(b'')
    dark(binary, env, tmp, card, 'r36s', 'Color', tmp / 'tree')
    held(binary, env, tmp, card)
    if fails:
        print(f'check-fnswitch-walk: {len(fails)} failed (logs in {tmp})')
        return 1
    print('ok: MENU > System\'s keys act on the rows drawn, with an FN switch and without one')
    return 0


if __name__ == '__main__':
    sys.exit(main())

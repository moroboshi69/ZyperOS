#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-port-nostates: a port that is not on portstates.txt plays as it did
before ports had save states, on an image that has everything they need.

The real launcher (build-native/zyperos) in desk mode's dummy window, with the
list this tree ships, a stand-in for the image's helper and one for CRIU:
  - A on a port writes the request, and no hand-over (src/portstates.h);
  - nothing is made on the card for states, and what is there stays, less one:
    an Auto state from when the port was on the list is marked as used, as
    what is played now is newer (src/port_saves.c);
  - the in-game menu over it has Continue and Quit, no Save or Load;
  - launch.sh's run_port, given that request, runs the script itself: the
    helper is never started, and its folder and flags are not made.
Then the same port with its name on the list, which shows that the walk would
see each of them: a hand-over, and the helper started with the script. The
launcher's half of that needs Linux's /proc, and is left out elsewhere.

    python3 tools/port-nostates-check.py     (make check-port-nostates)
"""
import importlib.machinery
import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import deskwalk as dw  # noqa: E402

BINARY = ROOT / 'build-native/zyperos'
LIST = ROOT / 'sd/zyperos/portstates.txt'
PORT = 'Star Farm.sh'
HAND, GAME = 'zyperos-port-states', 'zyperos-port-states-game'
fails = []


def check(ok, what):
    print(('  ok   ' if ok else '  FAIL ') + what)
    if not ok:
        fails.append(what)


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    m = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(m)
    return m


def put(path, text, run=False):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    if run:
        path.chmod(0o755)


def tree(folder):
    return {str(p.relative_to(folder)): (p.stat().st_mtime_ns, p.read_bytes() if p.is_file() else None)
            for p in sorted(folder.rglob('*'))}


# ---- the launcher ----------------------------------------------------------

def launcher(tmp, desk, listed, old=False):
    """A on the port: its request, and whether a hand-over came with it"""
    print(f'the launcher, the port {"on" if listed else "not on"} the list'
          f'{", with states from when it was" if old else ""}:')
    d = tmp / ('listed' if listed else 'old' if old else 'plain')
    card, flags = d / 'card', d / 'flags'
    module('readme_shots', ROOT / 'tools/readme-shots.py').portdocs_card(card)
    desk.card_sounds(card)
    pm = card / 'Roms/Ports/PortMaster'
    pm.mkdir(parents=True, exist_ok=True)
    (pm / 'pugwash').touch()
    flags.mkdir()
    shutil.copy(LIST, card / 'ZyperOS/portstates.txt')
    if listed:
        with open(card / 'ZyperOS/portstates.txt', 'a') as f:
            f.write(PORT + '\n')
    states = card / 'shared/.zyperos/Ports'    # beside it is the launcher's library.db
    auto, slot = (states / f'{PORT}.{x}.state' for x in ('auto', '1'))
    if listed or old:
        put(auto, 'an Auto state from another day')
        put(slot, 'a slot')
    for name in ('helper', 'criu'):
        put(d / name, '#!/bin/sh\nexit 0\n', True)
    sock = Path(tempfile.gettempdir()) / f'zypns-{os.getpid()}.sock'
    env = desk.card_env(card, None)
    env.update(ZYPEROS_FLAG_DIR=str(flags), ZYPEROS_DESK_SOCK=str(sock), ZYPEROS_DESK_FORCE='1',
               ZYPEROS_PORTSTATE_HELPER=str(d / 'helper'), DIATOM_CRIU=str(d / 'criu'),
               SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    env.pop('ZYPEROS_HEADLESS', None)
    subprocess.run([str(BINARY), '--set', 'tour.done=1'], env=env, check=True, stdout=subprocess.DEVNULL)
    before = tree(states)      # {} for none

    def run(name, args):
        sock.unlink(missing_ok=True)
        with open(d / f'{name}.log', 'w') as log:
            p = subprocess.Popen([str(BINARY)] + args, env=env, stdout=log, stderr=subprocess.STDOUT)
        return dw.Walk(sock, p, d / f'{name}.log')

    request = flags / 'zyperos_port'
    w = run('launcher', ['--device', 'pixel2'])
    try:
        on = (w.up('systems') and w.to('right', 'PRT', 'systems', most=40) and w.step('a', 'games') and
              (w.at('games', 'Star Farm') or w.to('right', 'Star Farm', 'games', most=40)))
        check(on, 'on the port')
        w.press('a')
        # The hand-over is written before the request (src/launch_screen.c)
        check(on and dw.until(request.exists, 15), 'A: the request is written')
    finally:
        if w.proc.poll() is None:
            w.proc.kill()
        w.proc.wait()
    handed, kept = (flags / HAND).exists(), tree(states) == before
    if listed or old:
        check(handed == listed, 'a hand-over' if listed else 'no hand-over')
        now = {name: was[1] for name, was in tree(states).items()}
        check(now == {auto.name: auto.read_bytes(), slot.name: b'a slot', f'{auto.name}.used': b''},
              f'both states are as they were, the Auto one marked as used ({sorted(now)})')
        sock.unlink(missing_ok=True)
        return None
    check(not handed and not (flags / GAME).exists(), 'no hand-over')
    check(kept and not states.exists(), 'nothing made for states on the card')
    w = run('menu', ['--port-menu', 'PRT', f'{card}/Roms/Ports/{PORT}', '--device', 'pixel2'])
    try:
        rows = w.rows() if w.up('Game', 'Continue') else []
        check(rows == ['Continue', 'Quit'], f'the in-game menu: Continue and Quit ({rows})')
        w.ends('b')
    finally:
        if w.proc.poll() is None:
            w.proc.kill()
        w.proc.wait()
        sock.unlink(missing_ok=True)
    check(tree(states) == before and not (flags / HAND).exists() and not (flags / GAME).exists(),
          'and the menu leaves nothing behind')
    return request.read_text().rstrip('\n').split('\t') if request.exists() else None


# ---- launch.sh --------------------------------------------------------------

def launch_sh(tmp, fields, handed):
    """run_port with the Pixel 2's device.sh, its paths in a scratch folder"""
    print(f'launch.sh, {"a" if handed else "no"} hand-over:')
    d = tmp / ('sh-handed' if handed else 'sh')
    card, bin_ = d / 'card', d / 'bin'
    zy, port = card / 'ZyperOS', card / 'Roms/Ports' / PORT

    def edit(src):
        text = src.read_text()
        if src.name == 'launch.sh':
            for pat in ('/usr/lib/zyperos/portstate', '/run/zyperos', '/tmp/', '/mnt/SDCARD'):
                check(pat in text, f'launch.sh has {pat}')
        for a, b in (('/tmp/', f'{d}/tmp/'), ('/mnt/SDCARD', str(card)), ('/proc/mounts', str(d / 'mounts')),
                     ('/usr/lib/zyperos/portstate', str(d / 'helper')), ('/run/zyperos', str(d / 'run')),
                     ('/usr/share/zyperos/card', str(d / 'seed')), ('/dev/kmsg', str(d / 'kmsg'))):
            text = text.replace(a, b)
        return text

    for p in (d / 'tmp', card / '.userdata/pixel2'):
        p.mkdir(parents=True)
    put(zy / 'launch.sh', edit(ROOT / 'sd/zyperos/launch.sh'))
    put(zy / 'device.sh', edit(ROOT / 'sd/pixel2/device.sh') + '\ndevice_radios() { :; }\n')
    put(d / 'mounts', '')
    for c in ('poweroff', 'reboot', 'sync', 'dmesg', 'killall'):
        put(bin_ / c, '#!/bin/sh\n:\n', True)
    put(bin_ / 'pidof', '#!/bin/sh\nexit 1\n', True)
    put(bin_ / 'setsid', '#!/usr/bin/env python3\nimport os, sys\nos.setsid()\n'
                         'os.execvp(sys.argv[1], sys.argv[1:])\n', True)
    put(zy / 'diatom', '#!/bin/sh\nexit 0\n', True)
    put(zy / 'portkeys', '#!/bin/sh\ntrap "exit 0" TERM\nwhile :; do sleep 0.05; done\n', True)
    put(d / 'helper', f'#!/bin/sh\necho "$*" > "{d}/helped"\n', True)
    put(port, f'#!/bin/bash\necho ran > "{d}/ran"\n')
    put(d / 'request', '\t'.join([str(port)] + fields[1:]) + '\n')
    hand = f'printf "%s\\n\\n\\n" "{card}/states/{PORT}" > "{d}/tmp/{HAND}"' if handed else ':'
    put(zy / 'zyperos.elf', f'''#!/bin/sh
case $1 in -*) exit 0 ;; esac
n=$(cat "{d}/runs" 2> /dev/null || echo 0); n=$((n + 1)); echo $n > "{d}/runs"
if [ $n = 1 ]; then {hand}; cp "{d}/request" "{d}/tmp/zyperos_port"; else : > "{d}/tmp/zyperos_poweroff"; fi
exit 0
''', True)
    env = dict(os.environ, PATH=f'{bin_}:{os.environ["PATH"]}')
    try:
        subprocess.run(['sh', str(zy / 'launch.sh')], env=env, stdin=subprocess.DEVNULL,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    except subprocess.TimeoutExpired:
        check(False, 'launch.sh ended (it ran 60 s)')
    helped = (d / 'helped').read_text().strip() if (d / 'helped').exists() else None
    if handed:
        check(bool(helped) and helped.startswith('run ') and helped.endswith(str(port)),
              f'the helper starts the script ({helped})')
        return
    check((d / 'ran').exists(), 'the script runs')
    check(helped is None, f'the helper is never started ({helped})')
    check(not (d / 'run').exists() and not list((d / 'tmp').glob('zyperos-port-states*')) and
          not (card / 'states').exists(), 'and nothing of it is made')


def main():
    if not BINARY.is_file():
        print('check-port-nostates: build-native/zyperos missing (make native)')
        return 1
    if PORT in LIST.read_text().splitlines():
        print(f'check-port-nostates: {PORT}, a made-up port, is on {LIST.relative_to(ROOT)}')
        return 1
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-nostates-')).resolve()
    desk = module('desk', ROOT / 'tools/desk')
    try:
        fields = launcher(tmp, desk, False)
        if fields:
            launch_sh(tmp, fields, False)
            launch_sh(tmp, fields, True)
        launcher(tmp, desk, False, old=True)
        if Path('/proc/self/timers').exists():
            launcher(tmp, desk, True)
        else:
            print('  (no /proc/self/timers here: the launcher with the port on the list is left out)')
        if fails:
            for log in sorted(tmp.rglob('*.log')):
                print(f'--- {log.name}\n' + '\n'.join(log.read_text(errors='replace').splitlines()[-12:]))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f'check-port-nostates: {len(fails)} failed')
        return 1
    print('ok port-nostates: a port that is not on the list has no row, no helper and no file of save states')
    return 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""What a stranger near two handhelds reaches on the network that the host makes
for a match: the match, and nothing else of either handheld.

Two launchers in desk mode's dummy window, each in a network namespace of its
own, and a third one for the stranger, all on one bridge. Sync, Share Games,
Private Network and SSH over Wi-Fi are on, and on the home they are there for the stranger: without
that the rest would prove nothing. Then a match on the host's own network, from
the page that waits to the end: every socket of each handheld that the network
can reach is the match's, or it is of a program that is stopped and gives no
answer. After the match all of them are there again. Once from the shelf, and
once from the menu of a game that each of the two plays.

Linux only: a network namespace, a mount namespace and `ip`. Run after make
native, build-native/zypernet and make -C diatom all stub. No real network.
"""
import json
import os
from pathlib import Path
import runpy
import sqlite3
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).parent))
import air      # noqa: E402

match = runpy.run_path(str(Path(__file__).with_name('match-desk.py')))
root, Handheld = match['root'], match['Handheld']
SSH, SYNC, SAYS, SHARE = 22, 22000, 56398, 56397      # src/sshlink.c, Syncthing's, src/syncd.h, src/share.h
MESH = 41641                                          # the stand-in's: the real one takes any
STRANGER = '10.42.9.66'
ROUTE = 'Iface\tDestination\tGateway\tFlags\tRefCnt\tUse\tMetric\tMask\tMTU\tWindow\tIRTT\n' \
        '{}\t00000000\t01092A0A\t0003\t0\t0\t0\t00000000\t0\t0\t0\n'

# They are there on every address, as the real ones are. Two go on as the
# stand-ins that the launcher asks.
DROPBEAR = '''#!/usr/bin/env python3
import socket, sys
port = sys.argv[sys.argv.index('-p') + 1]
assert port.isdigit(), port
server = socket.create_server(('', int(port)))
while True:
    with server.accept()[0] as c:
        c.sendall(b'SSH-2.0-stand-in\\r\\n')
'''
SYNCTHING = f'''#!/usr/bin/env python3
import runpy, socket, sys, threading
server = socket.create_server(('', {SYNC}))
def answer():
    while True:
        with server.accept()[0] as c:
            c.sendall(b'a device of this name')
threading.Thread(target=answer, daemon=True).start()
sys.argv[0] = {str(root / 'tools/sync-fake.py')!r}
runpy.run_path(sys.argv[0], run_name='__main__')
'''
MESHNET = f'''#!/usr/bin/env python3
import runpy, socket, sys
door = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
door.bind(('', {MESH}))
sys.argv[0] = {str(root / 'tools/mesh-fake.py')!r}
runpy.run_path(sys.argv[0], run_name='__main__')
'''
# The stranger: each TCP port of an address, and what comes back
ASK = '''
import json, socket, sys
said = {}
for port in map(int, sys.argv[2:]):
    with socket.socket() as s:
        s.settimeout(1)
        try:
            s.connect((sys.argv[1], port))
            s.sendall(b'hello\\r\\n')
            said[port] = 'answers' if s.recv(100) else 'closes'
        except TimeoutError: said[port] = 'silent'
        except ConnectionResetError: said[port] = 'closes'
        except ConnectionRefusedError: said[port] = 'refused'
print(json.dumps(said))
'''


class Near(Handheld):
    """One on the bridge, with all on that answers on a network"""
    def __init__(self, tmp, device, name, number, here, other, wlan, space, ssh):
        self.address, self.net, self.wlan, self.ssh = here, space, wlan, ssh
        self.radio = tmp / f'{name}-radio'
        (self.radio / wlan / 'wireless').mkdir(parents=True)
        # A handheld's launcher is root and reads /etc/shadow for SSH's own one. The user who runs this may not read
        # this computer's: in its space of its own it is a stand-in
        shadow = tmp / f'{name}-shadow'
        shadow.write_text('root:*:20000:0:99999:7:::\n')
        self.space = (*space, 'unshare', '--mount', 'sh', '-c',
                      'mount --bind "$0" /sys/class/net && mount --bind "$1" /etc/shadow && shift && exec "$@"', self.radio, shadow)
        self.hosts = name == 'host'
        self.addresses = dict(ZYPEROS_DESK_AIR_HOST=here if self.hosts else other, ZYPEROS_DESK_AIR_SELF=here)
        super().__init__(tmp, device, name, number)

    def games(self, cores):
        programs = {}
        for name, text in (('dropbear', DROPBEAR), ('syncthing', SYNCTHING), ('meshnet', MESHNET)):
            programs[name] = self.home / name
            programs[name].write_text(text)
            programs[name].chmod(0o700)
        route = self.home / 'route'
        route.write_text(ROUTE.format(self.wlan))
        env = dict(super().games(cores), **self.addresses, ZYPEROS_SYNCTHING=str(programs['syncthing']),
                   ZYPEROS_DESK_DROPBEAR=str(programs['dropbear']), ZYPEROS_DESK_SSH_NS=str(self.home / 'ssh.ns'),
                   ZYPEROS_MESHNET=str(programs['meshnet']), ZYPEROS_MESH_SOCKET=str(self.home / 'mesh.sock'),
                   MESH_FAKE_LOG=str(self.home / 'mesh.log'),
                   ZYPEROS_DESK_ROUTE=str(route))
        # The launcher's first start makes the card's own list
        subprocess.run([root / 'build-native/zyperos', '--set', 'tour.done=1'], check=True, stdout=subprocess.DEVNULL,
                       env=dict(match['helpers']['desk'].card_env(self.card, None), **env))
        data = self.card / 'userdata'
        (data / 'ssh').mkdir(exist_ok=True)
        (data / 'ssh/authorized_keys').write_text('ssh-ed25519 AAAA check\n')
        (data / 'ssh/dropbear_ed25519_host_key').write_text('a key\n')
        (data / 'mesh/meshnet').mkdir(parents=True)
        (data / 'mesh/meshnet/state.json').write_text('a' * 64)
        db = sqlite3.connect(data / 'zyperos.db')
        db.executemany('INSERT OR REPLACE INTO settings(key,value) VALUES(?,?)',
                       [('sync.on', '1'), ('devmode', str(int(self.ssh))), ('devmode.wifi', str(int(self.ssh)))])
        db.commit()
        db.close()
        return env

    def sockets(self):
        """Each one that waits for somebody on its network: (tcp or udp, port) to its programs' ids"""
        inodes, found = {}, {}
        for kind, state in ('tcp', '0A'), ('udp', '07'):
            for six in '', '6':
                text = subprocess.run([*self.net, 'cat', f'/proc/net/{kind}{six}'], capture_output=True, text=True).stdout
                for line in text.splitlines()[1:]:
                    f = line.split()
                    address, port = f[1].split(':')
                    if f[3] != state or address in ('0100007F', '00000000000000000000000001000000'): continue
                    inodes[f'socket:[{f[9]}]'] = key = kind, int(port, 16)
                    found.setdefault(key, set())
        for p in Path('/proc').iterdir():
            if not p.name.isdigit(): continue
            try:
                for fd in (p / 'fd').iterdir():
                    key = inodes.get(os.readlink(fd))
                    if key: found[key].add(int(p.name))
            except OSError:
                pass            # it ended
        return found


def asks(space, address, ports):
    """What the stranger hears from each TCP port"""
    said = subprocess.run([*space, sys.executable, '-c', ASK, address, *map(str, ports)], capture_output=True, text=True,
                          check=True).stdout
    return {int(port): word for port, word in json.loads(said).items()}


def stopped(pid):
    return Path(f'/proc/{pid}/stat').read_text().rsplit(')', 1)[1].split()[0] == 'T'


def at_home(h, stranger):
    """All of them are there, or a check of the match would prove nothing"""
    want = {('tcp', SYNC), ('udp', SAYS), ('udp', SHARE), ('udp', MESH)} | ({('tcp', SSH)} if h.ssh else set())
    h.wait(lambda: want <= {*h.sockets()}, 'Sync, Share Games, Private Network and SSH on the home')
    tcp = [port for kind, port in want if kind == 'tcp']
    h.wait(lambda: asks(stranger, h.address, tcp) == dict.fromkeys(tcp, 'answers'), 'an answer of each to the stranger')


def reached(h, number):
    """What can answer beside the match: not a program that is stopped"""
    return [f'{kind} {port}' for (kind, port), pids in sorted(h.sockets().items())
            if port != number and not (pids and all(map(stopped, pids)))]


def settles(h, number, where):
    """The launcher looks at what it holds five times a second, and SSH takes
    a moment to end: how long until the match is alone"""
    began = time.monotonic()
    try:
        h.wait(lambda: not reached(h, number), 'end of the rest')
    except AssertionError as e:
        raise AssertionError(f'{h.name}, {where}: a stranger reaches {", ".join(reached(h, number))}') from e
    print(f'{h.name}, {where}: the match alone after {(time.monotonic() - began) * 1000:.0f} ms', flush=True)


def in_match(h, number, stranger, where):
    """The match's port alone, and no answer from what is stopped"""
    bad = reached(h, number)
    open_ = h.sockets()
    said = asks(stranger, h.address, [port for kind, port in open_ if kind == 'tcp' and port != number])
    bad += [f'tcp {port} {word}' for port, word in said.items() if word not in ('silent', 'refused')]
    print(f'{h.name}, {where}: {", ".join(f"{k} {p}" for k, p in sorted(open_)) or "nothing"}', said or '', flush=True)
    assert not bad, f'{h.name}, {where}: a stranger reaches {", ".join(bad)}'


def one(ssh, over):
    number = match['port']()
    hs = []
    with air.Air() as net, tempfile.TemporaryDirectory(prefix='zr-') as tmp:
        tmp = Path(tmp)
        third = subprocess.Popen(['unshare', '-n', 'sleep', '600'])
        stranger = ('nsenter', '-t', str(third.pid), '-n')
        try:
            while os.readlink(f'/proc/{third.pid}/ns/net') == os.readlink('/proc/self/ns/net'):
                time.sleep(.01)
            air.ip('link', 'add', 'wlan2', 'type', 'veth', 'peer', 'name', 'far2', 'netns', str(third.pid))
            air.ip('link', 'set', 'wlan2', 'master', 'air', 'up')
            air.ip('address', 'add', STRANGER + '/24', 'dev', 'far2', space=stranger)
            air.ip('link', 'set', 'far2', 'up', space=stranger)
            for i, (name, device, wlan) in enumerate((('host', 'pixel2', 'wlan0'), ('guest', 'r36s', 'far1'))):
                hs.append(Near(tmp, device, name, number, net.own[i], net.own[1 - i], wlan, net.space[i], name == ssh))
            host, guest = hs
            for h in hs:
                at_home(h, stranger)
            match['open_page'](host, True, over)
            host.at('Multiplayer', match['WAITS'])
            host.wait(lambda: ('tcp', number) in host.sockets(), "the match's port")
            settles(host, number, 'waits')
            in_match(host, number, stranger, 'waits')
            match['open_page'](guest, False, over)
            guest.at(*match['LIST'])
            settles(guest, number, 'looks')
            guest.tap('a')
            for h in hs:
                h.wait(lambda: h.state()['game'], 'the match')
                h.runs()
            for h in hs:
                in_match(h, number, stranger, 'plays')
            host.tap('menu', 'Game')
            host.seek('Quit')
            host.tap('a')
            for h in hs:
                h.wait(lambda: not h.state()['game'] and not h.state()['message'], 'the shelf')
            for h in hs:
                at_home(h, stranger)
        except BaseException:
            for h in hs:
                print(f'--- {h.name}, shown {h.shown.read_text().splitlines()[-8:]}', h.log.read_text(errors='replace')[-2500:],
                      sep='\n', file=sys.stderr)
            raise
        finally:
            for h in hs:
                h.close()
            third.kill()
            third.wait()


if __name__ == '__main__':
    if not air.alone():
        print('skipped: what a stranger reaches in a match, a Linux network namespace required')
        sys.exit()
    # SSH on one at a time: both launchers keep its files in this computer's /tmp
    for ssh, over in ('host', False), ('guest', True):
        one(ssh, over)
        print(f'a stranger near a match from {"a game" if over else "the shelf"}, SSH on the {ssh}: the match alone', flush=True)

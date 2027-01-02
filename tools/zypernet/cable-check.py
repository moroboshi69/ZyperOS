#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The Link Cable's way between two handhelds: ZyperNet's real program
(src/zypernet/cable.c) under the launcher's own code (launcher/linkway.c, in
cable-check.c), on loopback. Who meets whom, who is turned away, what each end
is told when the other one goes, and that nobody from another network comes in,
at the start or after the network changed. No game, no window, no LAN: the
networks are in a namespace of this check's own, so that part is Linux's.

Usage: cable-check.py zn-cable-check zypernet"""
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time

HERE = '127.0.0.1'
VERSION, HEAD, SIZE = 1, 8, 128


def port():
    with socket.socket() as s:
        s.bind((HERE, 0))
        return s.getsockname()[1]


def listens(number):
    with socket.socket() as s:
        return not s.connect_ex((HERE, number))


def hello(host, name=b'Brick 0C11', game=b'Tetris', version=VERSION):
    return struct.pack('4sBB2x24s96s', b'ZNLC', version, host, name, game)


class Side:
    """One handheld's launcher, and the program that it starts"""
    def __init__(self, own, number, host=None, name='Pixel 2 7F2A', game='Tetris DX', space=()):
        self.p = subprocess.Popen([*space, launcher, program, str(number), own, host or '-', name, game],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        self.said, self.at = [], []
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.p.stdout:
            self.at.append(time.monotonic())
            self.said.append(line.rstrip('\n'))

    def waits(self, what, seconds=20):
        """When it said so"""
        end = time.monotonic() + seconds
        while what not in self.said:
            assert time.monotonic() < end, (what, self.said)
            time.sleep(.005)
        return self.at[self.said.index(what)]

    def tell(self, line):
        self.p.stdin.write(line + '\n')
        self.p.stdin.flush()

    def programs(self):
        """Those that it has running"""
        out = subprocess.run(['ps', '-A', '-o', 'ppid=,stat='], capture_output=True, text=True).stdout.split('\n')
        return sum(1 for l in out if l.split()[:1] == [str(self.p.pid)] and 'Z' not in l.split()[1])

    def end(self):
        self.p.kill()
        self.p.wait()


class Raw:
    """Another device that reaches the host: the connection, and its own words"""
    def __init__(self, number, to=HERE, own=None):
        end = time.monotonic() + 20
        while True:
            self.s = socket.socket()
            try:
                if own:
                    self.s.bind((own, 0))
                self.s.connect((to, number))
                break
            except ConnectionRefusedError:      # the host is not there yet
                self.s.close()
                assert time.monotonic() < end, 'no host'
                time.sleep(.02)
        self.s.settimeout(20)

    def get(self, n):
        b = b''
        while len(b) < n and (k := self.s.recv(n - len(b))):
            b += k
        return b

    def turned_away(self):
        """Closed on it, and not a word said"""
        try:
            return self.s.recv(1) == b''
        except ConnectionResetError:
            return True

    def joins(self, **words):
        self.s.sendall(hello(0, **words))
        theirs = self.get(SIZE)
        self.s.sendall(b'Y')
        return theirs


class Sides(list):
    def __enter__(self):
        return self

    def add(self, *args, **more):
        self.append(Side(*args, **more))
        return self[-1]

    def __exit__(self, *_):
        for s in self:
            s.end()


def meet():
    """Both know each other, the two bytes go both ways, and no program stays"""
    number = port()
    with Sides() as all_:
        joiner = all_.add(HERE, number, HERE, 'Brick 0C11', 'Pok\tmon \u00e9dition ' + 90 * 'x')
        time.sleep(.3)              # Join first, as on the cable: it asks until the host is there
        host = all_.add(HERE, number)
        host.waits('linked Brick 0C11|Pok mon \u00e9dition ' + 78 * 'x')
        joiner.waits('linked Pixel 2 7F2A|Tetris DX')
        for a, b in ((host, joiner), (joiner, host)):
            a.tell('send ab')
            b.waits('got ab')
            b.said.remove('got ab')
        for s in (host, joiner):
            s.waits('there')
            end = time.monotonic() + 5
            while s.programs():
                assert time.monotonic() < end, 'a program stays'
                time.sleep(.02)
        assert not listens(number), 'a third one reached a linked host'
        # Quit here is known over there at once
        t = time.monotonic()
        joiner.tell('cut')
        assert host.waits('closed') - t < .5


def crash():
    """A launcher that dies lets the other one know, before the meeting and after"""
    number = port()
    with Sides() as all_:
        host, joiner = all_.add(HERE, number), all_.add(HERE, number, HERE)
        host.waits('linked Pixel 2 7F2A|Tetris DX')
        joiner.waits('there')
        t = time.monotonic()
        host.end()
        assert joiner.waits('closed') - t < .5
        # One that still waits: its program goes with it, and its port is free
        again = all_.add(HERE, number)
        Raw(number).s.close()
        again.end()
        end = time.monotonic() + 5
        while listens(number):
            assert time.monotonic() < end, 'the program outlived its launcher'
            time.sleep(.02)


def strangers():
    """Someone who says nothing, something else, half of it, or who hosts too
    takes no seat, and keeps the one who comes after it waiting for 5 s at most"""
    number = port()
    with Sides() as all_:
        host = all_.add(HERE, number)
        for words in (b'GET / HTTP/1.1\r\nHost: x\r\n\r\n' * 6, hello(1), b'\0' * SIZE):
            r = Raw(number)
            r.s.sendall(words)
            assert r.turned_away(), words
        half = Raw(number)
        half.s.sendall(hello(0)[:60])
        half.s.shutdown(socket.SHUT_WR)
        # The next one comes once the host has let this one go. It takes one
        # at a time, and macOS resets who finds another one still waiting.
        assert half.turned_away()
        # It has all of the joiner's words and never the last byte: not linked
        last = Raw(number)
        last.s.sendall(hello(0))
        assert last.get(SIZE) == hello(1, b'Pixel 2 7F2A', b'Tetris DX')
        last.s.close()
        silent = Raw(number)
        t = time.monotonic()
        joiner = all_.add(HERE, number, HERE, 'Brick 0C11')
        host.waits('linked Brick 0C11|Tetris DX')
        joiner.waits('there')
        assert 4.5 < time.monotonic() - t < 9 and silent.turned_away()


def versions():
    """Two versions are told apart on both sides, whoever asks"""
    number = port()
    with Sides() as all_:
        host = all_.add(HERE, number)
        r = Raw(number)
        r.s.sendall(hello(0, version=VERSION + 1))
        assert r.get(SIZE)[:5] == b'ZNLC' + bytes([VERSION])
        host.waits('version')
        with socket.create_server((HERE, number)) as door:
            joiner = all_.add(HERE, number, HERE)
            s, _ = door.accept()
            s.recv(SIZE, socket.MSG_WAITALL)
            s.sendall(hello(1, version=VERSION + 1))
            joiner.waits('version')
            s.close()


def refused():
    """No address but the handhelds' own, and nothing that is no cable's"""
    good = ['--cable', '1', '--label', 'x', '--title', 'y']
    for args in (['--host', '--bind', '192.168.1.5', *good], ['--host', '--bind', '0.0.0.0', *good],
                 ['--join', '--bind', '10.42.1.23', '--peer', '8.8.8.8', *good],
                 ['--join', '--bind', '10.42.1.23', *good]):
        assert subprocess.run([program, *args], stdin=subprocess.DEVNULL, capture_output=True,
                              timeout=20).returncode, args


def ip(*args, space=()):
    subprocess.run([*space, 'ip', *args], check=True)


def networks():
    """In a namespace of its own: the address and the network are looked at as
    each one comes and while linked, not once at the start"""
    own, near, far, number = '10.42.1.1', '10.42.1.23', '10.43.0.5', 56398
    ip('link', 'set', 'lo', 'up')
    # Each with a length of its own: one of the same network goes with the first
    for a in (own + '/24', near + '/25', far + '/24'):
        ip('address', 'add', a, 'dev', 'lo')

    def network(bits):
        ip('address', 'add', f'{own}/{bits}', 'dev', 'lo')
        ip('address', 'del', f'{own}/{24 if bits != 24 else 30}', 'dev', 'lo')

    with Sides() as all_:
        host = all_.add(own, number)
        assert Raw(number, own, far).turned_away(), 'another network'
        # The host's network gets smaller while it waits, and near is outside it
        network(30)
        assert Raw(number, own, near).turned_away(), 'outside the network as it is now'
        network(24)
        r = Raw(number, own, near)
        assert r.joins()[:4] == b'ZNLC'
        host.waits('there')
        network(30)
        host.waits('broken', 2)
        network(24)
        # An address that goes away ends a wait, and a link
        joiner = all_.add(near, number, own)
        time.sleep(.7)
        ip('address', 'del', near + '/25', 'dev', 'lo')
        joiner.waits('unmet', 3)
        ip('address', 'add', near + '/25', 'dev', 'lo')
        host, joiner = all_.add(own, number), all_.add(near, number, own)
        for s in (host, joiner):
            s.waits('there')
        ip('address', 'del', near + '/25', 'dev', 'lo')
        joiner.waits('broken', 2)


def silence():
    """A radio that is out of range says nothing: 6 s of that is a lost link,
    with and without bytes on their way, and 3 s of it is not"""
    other = subprocess.Popen(['unshare', '-n', 'sleep', '120'])
    space = ['nsenter', '-t', str(other.pid), '-n']
    try:
        end = time.monotonic() + 5
        while os.readlink(f'/proc/{other.pid}/ns/net') == os.readlink('/proc/self/ns/net'):
            assert time.monotonic() < end
            time.sleep(.01)
        ip('link', 'add', 'wlan0', 'type', 'veth', 'peer', 'name', 'far0')
        ip('link', 'add', 'air', 'type', 'bridge')
        ip('link', 'add', 'wlan1', 'type', 'veth', 'peer', 'name', 'far1', 'netns', str(other.pid))
        # wlan0 - far0 = air = wlan1 - far1: `air` down is out of range, and no
        # interface of either handheld says so
        ip('address', 'add', '10.42.9.1/24', 'dev', 'wlan0')
        for port_ in ('far0', 'wlan1'):
            ip('link', 'set', port_, 'master', 'air')
        for name in ('wlan0', 'far0', 'wlan1', 'air'):
            ip('link', 'set', name, 'up')
        ip('link', 'set', 'lo', 'up', space=space)
        ip('address', 'add', '10.42.9.2/24', 'dev', 'far1', space=space)
        ip('link', 'set', 'far1', 'up', space=space)
        for bytes_too in (False, True):
            with Sides() as all_:
                pair = [all_.add('10.42.9.1', 56398), all_.add('10.42.9.2', 56398, '10.42.9.1', space=space)]
                for s in pair:
                    s.waits('there')
                time.sleep(2.5)     # nothing but the kernels' own word, once a second
                assert all(s.said[1:] == ['there'] for s in pair), [s.said for s in pair]
                ip('link', 'set', 'air', 'down')
                if bytes_too:
                    pair[0].tell('send ab')
                for s in pair:
                    s.waits('quiet', 5)
                ip('link', 'set', 'air', 'up')
                t = time.monotonic()
                while any(s.said[-1] == 'quiet' for s in pair):
                    assert time.monotonic() - t < 3, [s.said for s in pair]
                    time.sleep(.01)
                if bytes_too:
                    pair[1].waits('got ab', 8)
                assert not any('lost' in s.said for s in pair)
                ip('link', 'set', 'air', 'down')
                t = time.monotonic()
                if bytes_too:
                    pair[0].tell('send cd')
                for s in pair:
                    assert 4.5 < s.waits('lost', 9) - t < 7.5
                ip('link', 'set', 'air', 'up')
    finally:
        other.kill()
        other.wait()


CASES = (meet, crash, strangers, versions, refused)
if __name__ == '__main__':
    inside = sys.argv[1] == '--inside'
    launcher, program = (str(Path(a).resolve()) for a in sys.argv[1 + inside:])
    if inside:
        networks()
        silence()
        sys.exit()
    for case in CASES:
        case()
    print('link cable: two handhelds meet, strangers and other versions do not, and each end is known at once')
    own = next((u for u in (['unshare', '--user', '--map-root-user', '--net'], ['sudo', '-n', 'unshare', '--net'])
                if shutil.which(u[0]) and not subprocess.run([*u, 'true'], capture_output=True).returncode), None) \
        if sys.platform == 'linux' and shutil.which('ip') else None
    if not own:
        print('skipped: the Link Cable on changing networks, a Linux network namespace required')
        sys.exit()
    sys.exit(subprocess.run([*own, sys.executable, '-B', __file__, '--inside', launcher, program]).returncode)

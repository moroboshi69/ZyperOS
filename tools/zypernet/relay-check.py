#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Loopback-only tests of room lifecycle, isolation and byte forwarding."""
from contextlib import ExitStack
import os
import socket
import subprocess
import sys
import threading
import unittest

import relay


def receive(peer, count):
    out = bytearray()
    while len(out) < count:
        part = peer.recv(count - len(out))
        if not part:
            raise EOFError('short stream')
        out.extend(part)
    return bytes(out)


class Rooms(unittest.TestCase):
    def setUp(self):
        self.relay = relay.Relay(port=0)
        self.stack = ExitStack()
        self.stop = threading.Event()
        self.failure = []
        self.thread = threading.Thread(target=self.serve)
        self.thread.start()

    def serve(self):
        try:
            while not self.stop.is_set():
                self.relay.step()
        except Exception as exc:
            self.failure.append(exc)

    def tearDown(self):
        self.stack.close()
        self.stop.set()
        self.thread.join(2)
        self.assertFalse(self.thread.is_alive())
        self.relay.close()
        if self.failure:
            raise self.failure[0]

    def connect(self):
        s = socket.create_connection(self.relay.listener.getsockname(), timeout=3)
        self.stack.callback(s.close)
        return s

    def host(self):
        s = self.connect()
        s.sendall(b'ZNR1 ')
        s.sendall(b'HOST\n')
        reply = receive(s, 14)
        self.assertRegex(reply, rb'^ROOM [0-9]{8}\n$')
        return s, reply[5:13]

    def join(self, code):
        s = self.connect()
        s.sendall(b'ZNR1 JOIN ' + code + b'\n')
        return s

    def pair(self):
        a, code = self.host()
        b = self.join(code)
        for p in (a, b):
            self.assertEqual(receive(p, 3), b'GO\n')
        return a, b, code

    def closed(self, s):
        try:
            self.assertEqual(s.recv(1), b'')
        except ConnectionResetError:
            pass

    def test_pair_and_reuse(self):
        a, b, code = self.pair()
        self.closed(self.join(code))
        a.sendall(b'\0\xff\x00\n')
        self.assertEqual(receive(b, 4), b'\0\xff\x00\n')
        b.sendall(b'back')
        self.assertEqual(receive(a, 4), b'back')
        b.close()
        self.closed(a)

    def test_parallel_rooms(self):
        a, b, _ = self.pair()
        c, d, _ = self.pair()
        a.sendall(b'a')
        c.sendall(b'c')
        self.assertEqual(receive(d, 1), b'c')
        self.assertEqual(receive(b, 1), b'a')

    def test_duplex_pressure(self):
        a, b, _ = self.pair()
        data = [os.urandom(8 * relay.BUFFER) for _ in (0, 1)]
        threads = [threading.Thread(target=s.sendall, args=(buf,)) for s, buf in zip((a, b), data)]
        for t in threads:
            t.start()
        for s, expected in zip((b, a), data):
            self.assertEqual(receive(s, len(expected)), expected)
        for t in threads:
            t.join(2)
            self.assertFalse(t.is_alive())

    def test_final_record(self):
        a, b, _ = self.pair()
        data = os.urandom(relay.BUFFER * 2)
        a.sendall(data)
        a.shutdown(socket.SHUT_WR)
        self.assertEqual(receive(b, len(data)), data)
        self.closed(b)

    def test_invalid(self):
        for bad in (b'ZNR1 JOIN 12345678\n', b'ZNR1 HOST\r\n', b'bad\n',
                    b'ZNR1 JOIN 0000000\n', b'ZNR1 JOIN 0123456X\n', b'x' * 100):
            s = self.connect()
            s.sendall(bad)
            self.closed(s)

    def test_expiry(self):
        old = relay.ROOM_SECONDS
        try:
            relay.ROOM_SECONDS = .15
            host, key = self.host()
            self.closed(host)
            self.closed(self.join(key))
        finally:
            relay.ROOM_SECONDS = old

    def test_cap(self):
        hosts = [self.host() for _ in range(relay.MAX_FROM_IP)]
        self.closed(self.connect())
        for host, _ in hosts:
            host.close()

    def test_cli(self):
        p = subprocess.Popen([sys.executable, '-B', relay.__file__, '--port', '0'],
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            ready = p.stdout.readline()
            self.assertRegex(ready, rb'^LISTENING [0-9]+\n$')
            with socket.create_connection(('127.0.0.1', int(ready.split()[1])), timeout=3) as s:
                s.sendall(b'ZNR1 HOST\n')
                self.assertRegex(receive(s, 14), rb'^ROOM [0-9]{8}\n$')
        finally:
            p.terminate()
            self.assertEqual(p.communicate(timeout=3), (b'', b''))


if __name__ == '__main__':
    unittest.main()

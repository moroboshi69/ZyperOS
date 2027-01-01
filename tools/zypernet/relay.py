#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ZyperNet private test relay. Run with Python 3.9 or later.

Only the initial ASCII room exchange is cleartext. After GO, the two
brokers establish and verify their own TLS channel through this process.
A room number selects a waiting host. Always compare the separate pairing
codes on the handhelds before you approve a game or a transfer.
"""
import argparse
import ipaddress
import secrets
import selectors
import socket
import time
from dataclasses import dataclass, field

READ, WRITE = selectors.EVENT_READ, selectors.EVENT_WRITE
HOST, JOIN = b'ZNR1 HOST\n', b'ZNR1 JOIN '
MAX_HEADER = len(JOIN) + 9
MAX_PEERS, MAX_ROOMS, MAX_FROM_IP = 64, 24, 8
BUFFER = 64 * 1024
HELLO_SECONDS, ROOM_SECONDS, IDLE_SECONDS, STALL_SECONDS = 5, 90, 180, 10


@dataclass(eq=False)
class Peer:
    sock: socket.socket
    address: str
    deadline: float
    header: bytearray = field(default_factory=bytearray)
    output: bytearray = field(default_factory=bytearray)
    room: bytes = b''
    other: 'Peer' = None
    write_by: float = 0
    closing: bool = False


class Relay:
    def __init__(self, bind='127.0.0.1', port=56397):
        address = ipaddress.ip_address(bind)
        self.listener = socket.socket(socket.AF_INET if address.version == 4 else socket.AF_INET6)
        self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.listener.bind((str(address), port))
        self.listener.listen(MAX_PEERS)
        self.listener.setblocking(False)
        self.peers, self.rooms = set(), {}
        self.events = selectors.DefaultSelector()
        self.events.register(self.listener, READ)

    def close(self):
        for p in list(self.peers):
            self.drop(p)
        self.listener.close()
        self.events.close()

    def drop(self, peer):
        for p in (peer, peer.other):
            if p not in self.peers:
                continue
            self.peers.remove(p)
            self.rooms.pop(p.room, None)
            p.other = None
            if p.sock in self.events.get_map():
                self.events.unregister(p.sock)
            p.sock.close()

    def accept(self):
        sock, addr = self.listener.accept()
        if len(self.peers) >= MAX_PEERS or sum(p.address == addr[0] for p in self.peers) >= MAX_FROM_IP:
            sock.close()
            return
        sock.setblocking(False)
        sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        p = Peer(sock, addr[0], time.monotonic() + HELLO_SECONDS)
        self.peers.add(p)
        self.events.register(sock, READ, p)

    def queue(self, p, data):
        if not p.output:
            p.write_by = time.monotonic() + STALL_SECONDS
        p.output.extend(data)

    def handshake(self, p, now):
        request = bytes(p.header)
        if request == HOST:
            if len(self.rooms) >= MAX_ROOMS:
                self.drop(p)
                return
            key = b'%08d' % secrets.randbelow(100000000)
            while key in self.rooms:
                key = b'%08d' % secrets.randbelow(100000000)
            p.room = key
            self.rooms[key] = p
            p.deadline = now + ROOM_SECONDS
            self.queue(p, b'ROOM ' + key + b'\n')
            return
        code = request[len(JOIN):-1]
        if not request.startswith(JOIN) or len(code) != 8 or not code.isdigit():
            self.drop(p)
            return
        host = self.rooms.pop(code, None)
        if not host or host.deadline <= now or host.output:
            if host:
                self.drop(host)
            self.drop(p)
            return
        host.room = b''
        host.other, p.other = p, host
        host.deadline = p.deadline = now + IDLE_SECONDS
        for peer in (host, p):
            peer.header.clear()
            self.queue(peer, b'GO\n')

    def forward(self, p, now):
        # Backpressure is directional. Stop reading while the destination
        # has a full buffer. Bound the time of a blocked write, too.
        to = p.other
        data = p.sock.recv(min(16384, BUFFER - len(to.output)))
        if not data:
            # The last TLS record may still be queued. Drain it before
            # closing the destination, even on a quick source shutdown.
            p.closing = to.closing = True
            p.output.clear()
            return
        p.deadline = to.deadline = now + IDLE_SECONDS
        self.queue(to, data)

    def update(self, p):
        events = WRITE if p.output else 0
        if not p.closing and (not p.other or len(p.other.output) < BUFFER):
            events |= READ
        if not events:
            if p.sock in self.events.get_map():
                self.events.unregister(p.sock)
        elif p.sock in self.events.get_map():
            self.events.modify(p.sock, events, p)
        else:
            self.events.register(p.sock, events, p)

    def step(self):
        now = time.monotonic()
        for p in list(self.peers):
            if now >= p.deadline or (p.output and now >= p.write_by):
                self.drop(p)
        for key, event in self.events.select(.25):
            p = key.data
            if p is None:
                try:
                    self.accept()
                except (BlockingIOError, ConnectionAbortedError):
                    pass
                continue
            if p not in self.peers:
                continue
            try:
                now = time.monotonic()
                if event & WRITE:
                    sent = p.sock.send(p.output)
                    if not sent:
                        self.drop(p)
                        continue
                    del p.output[:sent]
                    p.write_by = now + STALL_SECONDS
                if event & READ and not p.closing:
                    if p.other:
                        self.forward(p, now)
                    elif p.room:
                        self.drop(p)  # host left or spoke before GO
                    else:
                        data = p.sock.recv(MAX_HEADER + 1 - len(p.header))
                        p.header.extend(data)
                        if not data or len(p.header) > MAX_HEADER or b'\n' in p.header[:-1]:
                            self.drop(p)
                        elif p.header.endswith(b'\n'):
                            self.handshake(p, now)
                if p in self.peers and p.closing and not (p.output or p.other.output):
                    self.drop(p)
                if p in self.peers:
                    self.update(p)
                    if p.other:
                        self.update(p.other)
            except BlockingIOError:
                continue
            except OSError:
                self.drop(p)


def main():
    parser = argparse.ArgumentParser(description='ZyperNet private test relay')
    parser.add_argument('--bind', default='127.0.0.1', help='numeric listen address')
    parser.add_argument('--port', type=int, default=56397)
    args = parser.parse_args()
    relay = Relay(args.bind, args.port)
    try:
        print('LISTENING', relay.listener.getsockname()[1], flush=True)
        while True:
            relay.step()
    except KeyboardInterrupt:
        pass
    finally:
        relay.close()


if __name__ == '__main__':
    main()

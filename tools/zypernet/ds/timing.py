#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Two native Linux ARM64 DS consoles on the actual paired TCP transports.

Run sh tools/zypernet/ds/timing.sh --runs 3 --skew-ms 0 8 13 natural
from the repository root. Each JSON line is an independent three-second
trial. Positive skew starts the guest later. 'natural' starts the processes
without a shared deadline, guest first, like a browser waiting for its host.
Only start, release and measurement messages travel on the control sockets.
Each process records its own monotonic start. The observed delta may differ
from the target under scheduler load. No frame gets a synthetic reply.
"""
import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import platform
import select
import socket
import struct
import subprocess
import sys
import tempfile
import time

from rom import ASSOCIATION, cartridge

LOOP = '127.0.0.1'
RELAY = Path(__file__).resolve().parents[1] / 'relay.py'
FRAMES = 180
SLOTS = FRAMES - 5


def launch(stack, argv, **overrides):
    options = dict(stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
    options.update(overrides)
    proc = stack.enter_context(subprocess.Popen(argv, **options))

    def terminate():
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=3)

    stack.callback(terminate)
    return proc


def expect(p, prefix, *, skip=False):
    """Receive a bounded broker line without echoing pairing credentials."""
    end = time.monotonic() + 15
    while True:
        line = bytearray()
        while len(line) < 256:
            if not select.select([p.stdout], [], [], max(0, end - time.monotonic()))[0]:
                raise TimeoutError('waiting for ' + prefix)
            c = p.stdout.read(1)
            if not c:
                raise RuntimeError('broker closed before ' + prefix)
            if c == b'\n':
                break
            line.extend(c)
        else:
            raise RuntimeError('long broker response')
        word = line.decode()
        if skip and word == 'SKIP':
            continue
        if not word.startswith(prefix):
            raise RuntimeError(f'expected {prefix}, got {word.split(" ", 1)[0]}')
        return word[len(prefix):]


def port():
    # A direct room needs the same port available to TCP and UDP.
    for _ in range(64):
        with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
            tcp.bind((LOOP, 0))
            number = tcp.getsockname()[1]
            try:
                udp.bind(('', number))
            except OSError:
                continue
            return str(number)
    raise RuntimeError('no free local port')


def connect(stack, args, route, dirs, rom, cores):
    options = ['--bind', LOOP]
    if route == 'relay':
        relay = launch(stack, [sys.executable, '-B', RELAY, '--bind', LOOP, '--port', '0'])
        number = int(expect(relay, 'LISTENING '))
        options += ['--relay', f'{LOOP}:{number}']
    else:
        options += ['--peer', LOOP, '--port', port()]
    host = launch(stack, [args.broker, '--host', *options, '--dir', dirs[0], '--system', 'NDS',
                          '--rom', rom, '--core', args.core])
    expect(host, 'WAIT')
    if route == 'relay':
        invitation = expect(host, 'ROOM ')
        if len(invitation) != 8 or not invitation.isdigit():
            raise RuntimeError('bad room')
    guest = launch(stack, [args.broker, '--join', *options, '--dir', dirs[1], '--system', 'NDS',
                           '--rom', rom, '--cores', cores])
    expect(guest, 'WAIT')
    if route == 'relay':
        guest.stdin.write((invitation + '\n').encode())
    code = expect(host, 'PAIR ')
    if code != expect(guest, 'PAIR ') or len(code) != 8 or not code.isdigit():
        raise RuntimeError('pairing codes differ')
    for broker in (host, guest):
        broker.stdin.write(b'YES\n')
    expect(guest, 'TITLE ')
    for broker in (host, guest):
        expect(broker, 'LOBBY NDS')  # both started with the same game
    for broker in (host, guest):
        broker.stdin.write(b'YES\n')
    for broker in (host, guest):
        expect(broker, 'READY NDS', skip=True)
    return host, guest


def measure(stack, args, dirs, cores, skew):
    controls, procs = {}, {}
    env = dict(os.environ, LD_LIBRARY_PATH=str(cores))
    for seat in (1, 0):
        local, child = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        controls[seat] = stack.enter_context(local)
        local.settimeout(12)
        with child:
            d = dirs[seat]
            procs[seat] = launch(stack, [args.native, d / 'game.nds', d / 'play.sock', str(FRAMES),
                                         str(seat), str(child.fileno())], cwd=d, env=env,
                                 pass_fds=(child.fileno(),), stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
        if skew is None:
            local.sendall(struct.pack('=q', 0))
    for s in controls.values():
        if s.recv(8) != b'R':
            raise RuntimeError('native core did not initialize')
    def observed(seat):
        return struct.unpack('=q', controls[seat].recv(16))[0]

    results, starts = {}, {}
    if skew:
        # Anchor a requested phase difference to the earlier console's
        # measured start, not the time the controller issued a command.
        first = 0 if skew > 0 else 1
        controls[first].sendall(struct.pack('=q', 0))
        starts[first] = observed(first)
        target = starts[first] + abs(skew) * 1000
        controls[1-first].sendall(struct.pack('=q', target))
        starts[1-first] = observed(1-first)
    else:
        if skew == 0:
            target = time.monotonic_ns() // 1000 + 50000
            for s in controls.values():
                s.sendall(struct.pack('=q', target))
        starts = {seat: observed(seat) for seat in controls}
    for index, s in controls.items():
        fields = s.recv(160).split()
        if len(fields) != 8:
            raise RuntimeError(f'no measurements from seat {index}')
        seat, count, second, started, span, elapsed, p50, p95 = map(int, fields)
        if seat != index or started != starts[seat] or not 0 < span <= elapsed:
            raise RuntimeError('invalid timing record')
        # Frame zero runs immediately, so the span has 179 intervals.
        timing = dict(frames=FRAMES, elapsed_us=elapsed, fps=round((FRAMES - 1) * 1e6 / span, 3),
                      poll_to_video_us=dict(p50=p50, p95=p95))
        if not seat:
            results['host'] = dict(timing, success=count, missed=second, total=count + second)
        else:
            results['guest'] = dict(timing, commands=count, acks=second)
    # The guest's core stops first: the host's OFF is for the check below.
    controls[1].sendall(b'Q')
    if controls[1].recv(16) != b'S':
        raise RuntimeError('guest did not stop')
    controls[0].sendall(b'Q')
    # No fixed grace period. Observe the host's actual OFF through both
    # brokers before letting its local socket send EOF.
    if controls[1].recv(16) != b'OFF':
        raise RuntimeError('guest did not observe radio OFF')
    controls[0].sendall(b'F')
    for p in procs.values():
        if p.wait(timeout=8):
            raise RuntimeError('native core failed on exit')
    results['actual_guest_skew_us'] = starts[1] - starts[0]
    return results


def run(args, route, skew):
    with tempfile.TemporaryDirectory(prefix='zn-native-') as tmp, contextlib.ExitStack() as stack:
        root = Path(tmp)
        dirs = (root / 'host', root / 'guest')
        cores = root / 'cores'
        for d in (*dirs, cores):
            d.mkdir(mode=0o700)
        for alias in ('dsperate_libretro.so', 'dsperate_zypernet_libretro.so'):
            (cores / alias).symlink_to(args.core)
        rom = root / 'association.nds'
        # Precisely the homebrew and padding from web-check.py.
        rom.write_bytes(cartridge(ASSOCIATION) + bytes(131072))
        brokers = connect(stack, args, route, dirs, rom, cores)
        result = measure(stack, args, dirs, cores, skew)
        result['broker_exit'] = [p.wait(timeout=8) for p in brokers]
        return result


@contextlib.contextmanager
def pressure(workers):
    if not 0 <= workers <= 4:
        raise ValueError('expected 0..4 load workers')
    # Keep load in separate processes. No stalls or corrections are
    # injected into the emulator, the control socket or the transport.
    with contextlib.ExitStack() as stack:
        for _ in range(workers):
            launch(stack, [sys.executable, '-c', 'while True: pass'],
                   stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
        yield


def main():
    root = Path(__file__).resolve().parents[3]
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--broker', type=Path, default=root/'build-native/zypernet')
    cli.add_argument('--core', type=Path, default=root/'vendor/cores/dsperate_zypernet_libretro.so')
    cli.add_argument('--native', type=Path, default=root/'build-native/native')
    cli.add_argument('--routes', nargs='+', choices=('direct', 'relay'), default=['direct', 'relay'])
    cli.add_argument('--skew-ms', nargs='+', default=['0'], help='-40..40 ms or natural')
    cli.add_argument('--runs', type=int, default=1)
    cli.add_argument('--load-workers', type=int, default=0, help='competing CPU workers, 0..4')
    args = cli.parse_args()
    if not 0 <= args.load_workers <= 4:
        cli.error('--load-workers must be 0..4')
    if platform.system() != 'Linux' or platform.machine() not in ('aarch64', 'arm64'):
        cli.error('use timing.sh for the offline Linux ARM64 runner')
    if not 1 <= args.runs <= 100:
        cli.error('--runs must be 1..100')
    for name in ('broker', 'core', 'native'):
        setattr(args, name, getattr(args, name).resolve(strict=True))
    skew_values = []
    for value in args.skew_ms:
        if value == 'natural':
            skew_values.append(None)
        elif value.removeprefix('-').isdigit() and -40 <= int(value) <= 40:
            skew_values.append(int(value))
        else:
            cli.error('invalid guest skew')
    core_sha = hashlib.sha256(args.core.read_bytes()).hexdigest()
    with pressure(args.load_workers):
        for number in range(1, args.runs + 1):
            for skew in skew_values:
                for route in args.routes:
                    trial = run(args, route, skew)
                    print(json.dumps(dict(run=number, route=route, guest_skew_ms=skew if skew is not None else 'natural',
                                          core_sha256=core_sha, load_workers=args.load_workers, **trial)), flush=True)
                    if any(trial['broker_exit']):
                        raise RuntimeError('a broker exited with an error')
                    if trial['host']['total'] != SLOTS:
                        raise RuntimeError(f'fixture did not finish {SLOTS} slots')


if __name__ == '__main__':
    main()

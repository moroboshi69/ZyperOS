#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The game's own picture, sound and buttons to and from a browser
(src/zypernet/stream.c), on the host: make check-zypernet-web. guests.py has the
feed, the program and the browser. What it holds:

  - frames: none before the page asks; the first a KEY with its palette, 30 a
    second and more while each is acked, and never more than 2 waiting for an
    ack; a frame that is the last one again stays home
  - the status: the first guest is told it plays as player 2 with the NES's
    buttons, 509 (0x01FD), unless the share names others
  - the pad: what the guest holds reaches the share, the system's buttons
    only (the NES's, or zn-feed --buttons'), and is let go after a second
    of silence and when the guest leaves; the beat Diatom watches moves with
    a guest and without
  - a second browser is told every place is taken, and the first plays on
  - more players (zn-feed --players 3): two browsers are players 2 and 3,
    each with its own pad, its own frames from a KEY on and its bit in
    guests; a third is told it is taken; one that leaves frees its place,
    the lowest free one the next newcomer's
  - a guest that says nothing for 5 s with a frame unacked is gone (a phone
    out of range sends no FIN), and one that acks every frame stays
  - one quiet for a second gives its place to a newcomer from its own
    address at once (a phone that opened the page twice: the camera's own
    browser, then Safari), behind the PIN too; before that second, and one
    that acks, it plays on and the newcomer is told the game is full
  - a game that stands still (its menu open) for 2 s or 6 s drops nobody as
    it goes on, and gives nobody's place away: there was no frame to ack
  - a ping is answered, and a message the page never sends closes the guest
  - 'K', one byte: the next frame is a KEY with its palette, at once and
    even while the game's frames stand still (the handheld paused)
  - Nintendo 64: both axes and the quick taps, its picture to the pixel, and
    sound and buttons alone where the handheld gives no picture
  - the end: the share removed, or its magic cleared, and the guest hears
    the game ended; a SIGTERM or the launcher gone with the share still there
    (the second player turned off, the game goes on) is "stopped"; it exits 0
    within a second either way; no share at all, and it gives up after 5 s
  - with no guest it waits in poll() for a browser or its next beat: some 20
    wakeups a second, not 500 (a game nobody joins)
  - zn-feed --rgba: a fixture's frames, in order and round again, are the
    share's, and SIGTERM clears the magic and removes the file
"""
import json
import math
import os
import re
import signal
import struct
import subprocess
import sys
import time
import zlib

from guests import (AUDIO, BUTTONS_AT, DEMAND_AT, EOF, FEED, FLAGS_AT, HEAD, INPUT_AT, INTERVAL_AT, LATEST_AT, MAGIC,
                    PAD_MASK, PIN_ASK, FIRST, PLAYERS_AT, Picture, Rig, SESSION, SIZE, SLOT_AT, SLOT_BYTES, STICK_AT,
                    Share, TAKEN, VERSION, VIDEO, WAIT, WS, awake, check, play, run_all, wait_for)

TESTS, SLOW = [], []


def test(fn):
    TESTS.append(fn)
    return fn


def slow(fn):
    SLOW.append(fn)
    return fn


@test
def frames_flow_with_acks(tmp):
    with Rig(tmp) as r:
        ws = WS(r.port)
        st = ws.seated()
        check(st == FIRST, f'the first guest was told {st!r}')
        f = ws.frame()
        check(f is not None, 'no frame came')
        check(f[0] & 3 == 3, f'the first frame has flags {f[0]}, wanted KEY and PAL')
        check(f[1:3] == (256, 240), f'the first frame is {f[1]}x{f[2]}')
        last = f[3]
        ws.ack(last)
        # Acked, the frames keep coming: ten of them, waited for as long as
        # a loaded machine takes. How fast is its own, judged by the
        # feed's frame count over the time this side waited for each frame
        # after its ack, never over the time it took itself: a server that
        # sends at once costs the wait for the feed's next frame, one of
        # its frames a frame; one that waits on something it should not
        # (a 100 ms look) lets several go by each time. Over a fixed 3 s
        # this side's own slowness counted too, which on a loaded machine
        # is not its (2026-11-24).
        sh = r.mapped()
        got, waited = 1, 0
        end = time.monotonic() + WAIT
        while got < 10 and time.monotonic() < end:
            before = sh.frame
            f = ws.frame(end - time.monotonic())
            if f is None:
                break
            waited += sh.frame - before
            check(f[3] > last, f'frame {f[3]} came after {last}')
            last = f[3]
            ws.ack(last)
            got += 1
        sh.close()
        check(got >= 10 and waited <= 4 * (got - 1),
              f'{got} frames with every one acked, the feed making {waited} while each was waited for: '
              f'wanted 10, and no more than 4 of the feed\'s frames a frame')
        # Everything that came was acked: from here no more than 2 may come
        unacked = 0
        end = time.monotonic() + 0.6
        while (f := ws.frame(max(0, end - time.monotonic()))) is not None:
            unacked += 1
            last = f[3]
        check(unacked <= 2, f'{unacked} frames came without an ack, wanted 2 at most')
        # An ack is by the frame's number, so one that never was opens nothing
        ws.ack(last + 1000)
        check(ws.frame(0.3) is None, 'a frame came for an ack of none that was sent')
        ws.ack(last)
        check(ws.frame() is not None, 'frames did not start again after an ack')


@test
def sound(tmp):
    """'U': the game's sound to the guest that asked and to no other, whole
    and in order, as small as it is meant to be; the first piece says that
    it is the first; it stops when the guest says so, and frames go on"""
    with Rig(tmp, feed_args=['--sound', '32040', '--players', '3']) as r:
        a, b = WS(r.port), WS(r.port)
        a.seated(), b.seated()
        a.sound(True)
        pieces, frames, other = [], 0, 0
        end = time.monotonic() + WAIT
        while len(pieces) < 60 and time.monotonic() < end:
            m = a.until(2, end - time.monotonic())
            if m is None:
                break
            if m[0] == ord('U'):
                pieces.append(m)
            else:
                frames += 1
                a.ack(struct.unpack_from('<I', m, 6)[0])
            while (n := b.recv(0)) is not None and n[0] == 2:
                other += n[1][0] == ord('U')
                b.ack(struct.unpack_from('<I', n[1], 6)[0])
        check(len(pieces) >= 60, f'{len(pieces)} pieces of sound came, wanted 60')
        check(other == 0, 'the guest that did not ask was sent sound')
        check(frames >= 10, f'only {frames} frames came beside the sound')
        check(pieces[0][1] == 1, 'the first piece does not say that it is the first')
        # Each says its own start; whole, they are the tone the feed wrote.
        # A piece after one left out (a loaded machine) starts a stretch anew
        pcm, stretch, best = [], [], []
        for m in pieces:
            rate = struct.unpack_from('<H', m, 2)[0]
            check(rate == 32040, f'a piece at {rate} samples a second')
            check(len(m) <= 8 + 512, f'a piece of {len(m)} bytes')
            if m[1]:
                stretch = []
            stretch += adpcm(m)
            best = stretch if len(stretch) > len(best) else best
        # Samples of a sine: x[n+1] + x[n-1] = 2 cos(w) x[n]
        w = 2 * math.pi * 441 / 32040
        x = best[400:]
        check(len(x) > 2000, f'the longest whole stretch has {len(best)} samples')
        s = math.sqrt(sum(v * v for v in x) / len(x)) * math.sqrt(2)
        check(abs(s - 12000) < 400, f'the tone is {s:.0f} high, wanted 12000')
        ups = sum(1 for p, q in zip(x, x[1:]) if p < 0 <= q)
        check(abs(ups - len(x) * w / 2 / math.pi) <= 1.5, f'{ups} waves in {len(x)} samples: a piece is missing or twice there')
        a.sound(False)
        r.logged(r'(player 2: sound off)', WAIT)
        late, end = 0, time.monotonic() + WAIT
        got = 0
        while got < 20 and time.monotonic() < end:
            m = a.until(2, end - time.monotonic())
            if m is None:
                break
            if m[0] == ord('U'):
                late += got > 3
            else:
                got += 1
                a.ack(struct.unpack_from('<I', m, 6)[0])
        check(got >= 20 and not late, f'after it was turned off: {got} frames and {late} pieces of sound')
        # A page that changes it without end: the log, a file in /tmp, says
        # the first few and no more
        for i in range(200):
            b.sound(i % 2 == 0)
            time.sleep(0.002)
        b.pad(1)
        sh = r.mapped()
        check(wait_for(lambda: sh.pad_of(1) == 1, WAIT), f'the pad after it is {sh.pad_of(1):#06x}')
        sh.close()
        said = len(re.findall(r'player 3: sound', r.log.read_text(errors='replace')))
        check(1 <= said <= 6, f'the log has {said} lines of a sound changed 200 times')
    # A game with no sound yet: asked for, nothing comes, and frames do
    with Rig(tmp) as r:
        a = WS(r.port)
        a.seated()
        a.sound(True)
        for _ in range(10):
            m = a.until(2, WAIT)
            check(m is not None and m[0] == ord('F'), 'something else than a frame came from a game with no sound')
            a.ack(struct.unpack_from('<I', m, 6)[0])


STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
         157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
         1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493,
         10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]


def adpcm(m):
    """a piece's samples (src/zypernet/sound.h), this check's own reader"""
    p, i = struct.unpack_from('<h', m, 4)[0], m[6]
    out = []
    for byte in m[8:]:
        for c in (byte & 15, byte >> 4):
            st = STEPS[i]
            d = (st >> 3) + (st if c & 4 else 0) + (st >> 1 if c & 2 else 0) + (st >> 2 if c & 1 else 0)
            p = max(-32768, min(32767, p - d if c & 8 else p + d))
            i = max(0, min(88, i + (-1, -1, -1, -1, 2, 4, 6, 8)[c & 7]))
            out.append(p)
    return out

def exact(v):
    """a color a 5-6-5 pixel holds exactly, as R, G, B"""
    r, g, b = v >> 11 & 31, v >> 5 & 63, v & 31
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def moves_fixture(path):
    """six frames for the feed: three of a picture of two layers that scroll
    (60 colors), three with a color of its own in every pixel of the upper
    layer (thousands). Gives each frame as 0xRRGGBB."""
    frames = []
    with open(path, 'wb') as f:
        for n in range(6):
            px = []
            for y in range(240):
                step = n * (1 if y < 96 else 3)
                for x in range(256):
                    sx = x + step
                    if n >= 3 and y < 96:
                        px.append(exact((sx * 31 + y * 517) & 0xFFFF))
                    else:
                        px.append(exact(1000 + ((sx // 8) * 7 + (y // 8) * 13) % 60 * 997))
            f.write(b''.join(bytes(c + (255,)) for c in px))
            frames.append([r << 16 | g << 8 | b for r, g, b in px])
    return frames


@test
def frames_with_moves(tmp):
    """two layers that scroll, and more than 256 colors: frames with moves and
    WIDE ones come, each to the pixel what the feed drew"""
    fixture = tmp / 'moves.rgba'
    want = moves_fixture(fixture)
    with Rig(tmp, feed_args=['--fps', '5', '--rgba', str(fixture)]) as r:
        ws, pic = WS(r.port), Picture()
        check(ws.seated() == FIRST, 'the first guest was not told it is player 2')
        seen, wrong = set(), 0
        for _ in range(40):
            f = ws.frame(picture=pic)
            check(f is not None, 'frames with moves stopped for a guest that acks every one')
            if f is None:
                break
            ws.ack(f[3])
            seen.add((f[3] - 1) % 6)
            if (pic.w, pic.h) != (256, 240) or pic.colors() != want[(f[3] - 1) % 6]:
                wrong += 1
            if len(seen) == 6 and any(k & 8 for k in pic.flags) and any(k & 4 for k in pic.flags):
                break
        check(wrong == 0, f'{wrong} frames with moves were not the feed\'s to the pixel')
        check(len(seen) == 6, f'only the feed\'s frames {sorted(seen)} came, wanted all six')
        check(any(k & 8 for k in pic.flags), f'no frame with moves came: flags {sorted(pic.flags)}')
        check(any(k & 4 for k in pic.flags), f'no WIDE frame came: flags {sorted(pic.flags)}')
        check(not any(k & 1 and k & 8 for k in pic.flags), f'a KEY with moves: flags {sorted(pic.flags)}')
        ws.close()


def picture_off(ws):
    """Disable video and drain earlier frames through a WebSocket round trip."""
    ws.send(2, b'V' + bytes([0]))
    ws.send(9, b'barrier')
    while True:
        msg = ws.recv(WAIT)
        check(msg and msg[0] != EOF, 'no response to the picture switch')
        op, body = msg
        if op == 10 and body == b'barrier':
            return
        if op == 9:
            ws.send(10, body)
        else:
            check(op == 2 and body[:1] == b'F', f'unexpected message during V0: {body[:12]}')
            ws.ack(struct.unpack_from('<I', body, 6)[0])


@test
def n64_controls(tmp):
    mask = 0xFDFB
    with Rig(tmp, door='new', feed_args=['--buttons', hex(mask)]) as r:
        ws = WS(r.port)
        check(ws.status() == PIN_ASK, 'N64 skipped the PIN')
        ws.pin(r.pin)
        status = json.loads(ws.status()[1:])
        check(status.get('n64') == 1 and status['picture'] == 1 and status['buttons'] == mask,
              f'wrong N64 profile: {status}')
        sh = Share(r.share)
        try:
            # One read with a quick C tap and then a signed stick held.
            tap = b'J' + struct.pack('<Hhh', 0xffff, 0, 0)
            held = b'J' + struct.pack('<Hhh', 0x101, -14003, 30123)
            ws.s.sendall(ws.message(2, tap) + ws.message(2, held))
            check(wait_for(lambda: sh.pad == 0x101 and sh.word(INPUT_AT) == (mask << 16 | 0x101) and
                           struct.unpack_from('<hh', sh.m, STICK_AT) == (-14003, 30123), WAIT),
                  'lost or unmasked N64 controls')
            ws.send(2, b'J' + struct.pack('<Hhh', 0, -32768, -32768))
            check(wait_for(lambda: struct.unpack_from('<hh', sh.m, STICK_AT) == (-32767, -32767), WAIT),
                  'N64 axis endpoints exceeded the symmetric range')
            ws.pictures()
            check(ws.frame() is not None, 'the software N64 picture did not start')
            check(wait_for(lambda: not (sh.pad or sh.word(INPUT_AT) or sh.word(STICK_AT)), WAIT),
                  'silent N64 guest kept a button or stick held')
            ws.send(2, held)
            check(wait_for(lambda: sh.word(STICK_AT), WAIT), 'no second stick')
            ws.close()
            check(wait_for(lambda: not (sh.guests or sh.pad or sh.word(STICK_AT)), WAIT),
                  'departing N64 guest left a stick held')
        finally:
            sh.close()

    # No CPU picture available. Even an unexpected V1 cannot start video.
    path = tmp / 'pad-only'
    with path.open('wb') as f:
        f.truncate(SIZE + 16384 * 2)
        # A full slot ensures a stale picture would be observable.
        f.write(struct.pack('<2I16s4I', MAGIC, VERSION, SESSION.encode(), 0, 1, 2, mask))
        f.seek(SLOT_AT)
        f.write(struct.pack('<4I', 2, 256, 240, 1))
        f.seek(FLAGS_AT)
        f.write(struct.pack('<I', 1))
    with Rig(tmp, feed=False, share=path) as r:
        ws = WS(r.listening())
        status = json.loads(ws.status()[1:])
        check(status.get('picture') == 0 and status.get('sound') == 1, 'advertised unavailable video')
        ws.pictures()
        ws.send(2, held)
        sh = Share(path)
        try:
            check(wait_for(lambda: sh.pad == 0x101 and sh.word(INPUT_AT) == 0x01010101, WAIT),
                  'missing N64 controls')
            check(ws.until(2, 0.15) is None, 'picture despite unavailable video')
        finally:
            sh.close()
            ws.close()


@test
def n64_video_demand(tmp):
    """Capture feedback, lossless RGB, a blocked viewer and live fallback."""
    path = tmp / 'n64-picture'
    with path.open('wb') as f:
        f.truncate(SIZE + 16384 * 2)
        f.write(struct.pack('<2I16s4I', MAGIC, VERSION, SESSION.encode(), 0, 0, 2, 0xFDFB))
    # Every row exceeds a palette. These colors fit neither 16-bit profile.
    row = b''.join(bytes((x & 255, x >> 8, 19, 0)) for x in range(640))

    def publish(sh, frame):
        i = frame % 3
        start = HEAD + i * SLOT_BYTES
        at = SLOT_AT + i * 16
        struct.pack_into('<4I', sh.m, at, frame * 2 - 1, 640, 480, frame)
        raw = (row[:-4] + bytes((1, 2, frame, 0))) * 480
        sh.m[start:start + SLOT_BYTES] = raw
        struct.pack_into('<I', sh.m, at, frame * 2)
        struct.pack_into('<2I', sh.m, LATEST_AT, i, frame)
        return raw

    def receive(ws, frame, raw):
        f = ws.until(2, WAIT)
        check(f and f[:10] == struct.pack('<cBHHI', b'F', 17, 640, 480, frame),
              f'N64 frame {frame} lost resolution, RGB or frame number')
        rgb = zlib.decompress(f[10:], -15)
        check(rgb[0::3] == raw[2::4] and rgb[1::3] == raw[1::4] and rgb[2::3] == raw[0::4],
              f'N64 frame {frame} changed pixel values')

    with Rig(tmp, door='new', feed=False, share=path) as r:
        ws = WS(r.listening())
        sh = r.mapped(write=True)
        try:
            check(ws.status() == PIN_ASK, 'N64 did not ask for PIN')
            ws.pictures()               # nobody yet: it asks for nothing
            ws.pin(r.pin)
            check(json.loads(ws.status()[1:])['picture'] == 1 and sh.word(DEMAND_AT) == 0,
                  'video demand before a visible guest')
            ws.pictures()
            check(wait_for(lambda: sh.word(DEMAND_AT) == VIDEO, WAIT), 'no video demand')
            for n in (1, 2):
                receive(ws, n, publish(sh, n))
            check(wait_for(lambda: sh.word(INTERVAL_AT) == 0xffffffff, WAIT),
                  'capture continued with two pictures outstanding')
            # The guest still controls the game while the video window is full.
            ws.send(2, b'J' + struct.pack('<Hhh', 0x101, 41, -9))
            check(wait_for(lambda: sh.pad == 0x101, WAIT), 'video stalled the pad')
            ws.ack(2)
            check(wait_for(lambda: 0 < sh.word(INTERVAL_AT) < 0xffffffff, WAIT),
                  'no capture cadence after ACK')
            final = publish(sh, 3)
            receive(ws, 3, final)
            ws.ack(3)
            picture_off(ws)
            check(wait_for(lambda: sh.word(DEMAND_AT) == 0 and sh.word(INTERVAL_AT) == 0, WAIT),
                  'hidden page still demanded capture')
            ws.pictures()
            receive(ws, 3, final)       # paused game, fresh KEY
            ws.ack(3)
            struct.pack_into('<I', sh.m, FLAGS_AT, 1)  # renderer reports a failure
            status = json.loads(ws.status()[1:])
            check(status.get('picture') == 0 and status.get('sound') == 1 and sh.guests == 1,
                  'failed capture did not preserve the seat and sound')
            ws.pictures()
            publish(sh, 4)
            ws.send(2, b'J' + struct.pack('<Hhh', 8, 15, -9))
            check(wait_for(lambda: sh.pad == 8 and sh.word(DEMAND_AT) == 0, WAIT),
                  'capture failure stopped input or left stale demand')
            check(ws.until(2, 0.15) is None, 'failed capture let a stale frame through')
        finally:
            sh.close()
            ws.close()


@test
def starts_without_video(tmp):
    """no picture before the page asks for one, and then a whole one"""
    for door in ('open', 'new'):
        with Rig(tmp, door=door) as r:
            ws = WS(r.port)
            if door == 'new':
                check(ws.status() == PIN_ASK, 'a guest came in with no PIN')
                ws.pin(r.pin)
            check(ws.status() == FIRST, 'no place for the first guest')
            check(ws.until(2, 0.25) is None, 'a picture came before the page asked')
            ws.pictures()
            f = ws.frame()
            check(f and f[0] & 3 == 3, 'the first picture was not KEY and PAL')
            ws.close()


@test
def pad_and_sound_without_video(tmp):
    with Rig(tmp, feed_args=['--sound', '32040']) as r:
        ws, sh = WS(r.port), r.mapped()
        check(ws.seated() == FIRST, 'no ZyperNet capability')
        picture_off(ws)
        check(ws.until(2, 0.2) is None, 'video arrived after V0')
        check(sh.word(DEMAND_AT) == 0, 'the game should supply input only')
        # A down and up in one write, including bits the NES never sees.
        ws.s.sendall(ws.message(2, b'P' + bytes([255, 255])) + ws.message(2, b'P' + bytes(2)))
        check(wait_for(lambda: sh.pad == 0 and sh.word(INPUT_AT) == PAD_MASK << 16, WAIT),
              'lost or unmasked quick tap')
        ws.sound(1)
        audio = ws.until(2, WAIT)
        check(audio and audio[:1] == b'U' and sh.word(DEMAND_AT) == AUDIO, 'no audio with video off')
        ws.sound(0)
        check(wait_for(lambda: sh.word(DEMAND_AT) == 0, WAIT), 'no listener, still mixing audio')
        ws.close()
        check(wait_for(lambda: not sh.guests and not sh.word(INPUT_AT), WAIT), 'tap survived disconnect')
        sh.close()


@test
def guests_apart(tmp):
    with Rig(tmp, feed_args=['--players', '3', '--sound', '32040']) as r:
        sh = r.mapped()
        a = WS(r.port)
        check(a.status() == FIRST, 'first player missing')
        b = WS(r.port)
        check(b.status() == FIRST.replace('"player":2', '"player":3'), 'second player missing')
        for viewer, pad in ((a, b), (b, a)):
            viewer.send(2, b'V' + bytes([1]))
            pic = Picture()
            play(viewer, pic, 4)
            check(pic.is_the_feeds(), 'one guest changed the other picture')
            check(pad.until(2, 0.15) is None, 'other guest received an unwanted picture')
            picture_off(viewer)
        for ws in (a, b):
            ws.sound(1)
            check(ws.until(2, WAIT)[:1] == b'U', 'a listener got no audio')
        a.sound(0)
        a.send(9, b'check')
        check(a.until(10, WAIT) == b'check', 'no pong after U0')
        check(sh.word(DEMAND_AT) == AUDIO and b.until(2, WAIT)[:1] == b'U', 'one guest muted the other')
        b.close()
        check(wait_for(lambda: sh.word(DEMAND_AT) == 0 and sh.guests == 1, WAIT), 'last listener left')
        a.close()
        sh.close()


@test
def key_of_a_paused_game(tmp):
    with Rig(tmp, feed_args=['--frames', '1']) as r:
        ws = WS(r.port)
        check(ws.seated() == FIRST, 'not player 2')
        picture_off(ws)
        for request in ([1], [0, 1]):
            ws.s.sendall(b''.join(ws.message(2, b'V' + bytes([v])) for v in request))
            pic = Picture()
            f = ws.frame(picture=pic)
            check(f and f[0] & 3 == 3 and f[3] == 1 and pic.is_the_feeds(), 'missing paused KEY + PAL')
            ws.ack(f[3])
        ws.send(2, b'V' + bytes([2]))
        check(ws.closed_by_server(), 'invalid picture setting accepted')
        ws.close()


@test
def duplicates_stay_home(tmp):
    fixture = tmp / 'single.rgba'
    fixture.write_bytes(bytes([72, 96, 152, 255]) * 256 * 240)
    with Rig(tmp, feed_args=['--rgba', str(fixture)]) as r:
        ws, sh = WS(r.port), r.mapped()
        check(ws.seated() == FIRST, 'not player 2')
        picture_off(ws)
        ws.send(2, b'V' + bytes([1]))
        f = ws.frame()
        check(f and f[0] & 3 == 3, 'no KEY on activation')
        ws.ack(f[3])
        check(wait_for(lambda: sh.frame > f[3] + 5, WAIT), 'feed not running')
        check(ws.until(2, 0.15) is None, 'duplicate picture reached the wire')
        ws.close()
        sh.close()


@test
def pad_reaches_share(tmp):
    with Rig(tmp) as r:
        sh = r.mapped()
        # The beat moves: four times, waited for (its rate is idle_wakes_seldom's)
        b0 = sh.beat
        check(wait_for(lambda: sh.beat - b0 >= 4, WAIT), f'the beat moved {sh.beat - b0} with no guest')
        check(sh.guests == 0, f'guests is {sh.guests} with nobody there')
        ws = WS(r.port)
        check(ws.seated() == FIRST, 'not player 2')
        ws.pad(0x0101)
        check(wait_for(lambda: sh.pad == 0x0101, WAIT), f'pad is {sh.pad:#06x}, wanted 0x0101')
        check(sh.guests == 1, f'guests is {sh.guests} with player 2 there')
        ws.pad(0xFFFF)
        check(wait_for(lambda: sh.pad == PAD_MASK, WAIT), f'pad is {sh.pad:#06x} for 0xffff, wanted 0x01fd')
        b0 = sh.beat
        check(wait_for(lambda: sh.beat - b0 >= 4, WAIT), f'the beat moved {sh.beat - b0} with a guest')
        ws.close()
        sh.close()


@test
def pad_clears_on_silence(tmp):
    with Rig(tmp) as r:
        sh = r.mapped()
        ws = WS(r.port)
        check(ws.seated() == FIRST, 'not player 2')
        pressed = time.monotonic()
        ws.pad(0x0100)
        check(wait_for(lambda: sh.pad == 0x0100, WAIT), f'pad is {sh.pad:#06x}, wanted 0x0100')
        time.sleep(max(0, pressed + 0.6 - time.monotonic()))
        held, at = sh.pad, time.monotonic() - pressed
        # It lets go a second after it reads the press, which is after
        # `pressed`: a look a second or more after it (a loaded machine)
        # cannot tell held from let go, so it does not fail
        check(held == 0x0100 or at >= 1.0, f'the pad was let go {at:.2f} s after the press')
        check(wait_for(lambda: sh.pad == 0, WAIT), f'pad is {sh.pad:#06x} after {WAIT} s more of silence')
        took = time.monotonic() - pressed
        check(took >= 0.9, f'the pad was let go {took:.2f} s after the press, wanted a second')
        # The late side by its own clock, from when it read the press: let
        # go at the first pass a second after it, the pass before still
        # under a second. This side's look comes as late as a loaded machine
        # runs it, and so can its pass (2.9 s in a loaded run, 2026-12-10),
        # but the pass before is under a second all the same. A rule of 1.5 s
        # fails whenever it passed between the two.
        let = r.stamped(r"zypernet: player 2's pad let go at \d+ ms, (\d+) ms after its last "
                        r"\((-?\d+) at the pass before\)")
        check(len(let) == 1 and int(let[0][1]) < 1000 <= int(let[0][0]),
              f'ZyperNet let the pad go (after its last, at the pass before) {let} ms after it read the press, '
              f'wanted the first pass a second after it')
        check(sh.guests == 1, 'the guest was dropped for being quiet')

        # Its close: the pad goes with it, and player 2 is free again
        ws.pad(0x0100)
        check(wait_for(lambda: sh.pad == 0x0100, WAIT), 'the pad did not come back')
        ws.send(8, struct.pack('>H', 1000))
        check(ws.until(8, WAIT) is not None, 'the close was not answered with a close')
        check(ws.hung_up(), 'the server did not hang up after the close')
        check(wait_for(lambda: sh.pad == 0 and sh.guests == 0, WAIT),
              f'after a close pad {sh.pad:#06x} guests {sh.guests}, wanted 0 and 0')

        # A hang-up with no close: the same
        b = WS(r.port)
        check(b.seated() == FIRST, 'the next guest was not player 2')
        f = b.frame()
        check(f and f[0] & 3 == 3, 'the next guest\'s first frame was not KEY and PAL')
        b.pad(0x0040)
        check(wait_for(lambda: sh.pad == 0x0040 and sh.guests == 1, WAIT), 'the next guest\'s pad did not come')
        b.close()
        check(wait_for(lambda: sh.pad == 0 and sh.guests == 0, WAIT),
              f'after a hang-up pad {sh.pad:#06x} guests {sh.guests}, wanted 0 and 0')
        sh.close()


@test
def second_guest_is_taken(tmp):
    with Rig(tmp) as r:
        sh = r.mapped()
        a = WS(r.port)
        check(a.seated() == FIRST, 'the first guest was not player 2')
        with awake(a):
            b = WS(r.port)
            st = b.seated()
            check(st == TAKEN, f'the second guest was told {st!r}')
            check(b.closed_by_server(), 'the second guest was not closed')
        # Ten frames: the first plays on, waited for however busy the machine
        got, end = 0, time.monotonic() + WAIT
        while got < 10 and time.monotonic() < end:
            f = a.frame(end - time.monotonic())
            if f is None:
                break
            a.ack(f[3])
            got += 1
        check(got >= 10, f'the first guest had {got} frames in {WAIT} s after the second came')
        check(sh.guests == 1, f'guests is {sh.guests}')
        a.close()
        sh.close()


@test
def buttons_from_the_share(tmp):
    """a system with other buttons (zn-feed --buttons as Diatom's
    SETGUEST buttons=): the status names them, and the pad is them only"""
    with Rig(tmp, feed_args=['--buttons', '0x0F03']) as r:
        sh = r.mapped()
        ws = WS(r.port)
        st = ws.seated()
        check(st == 'S{"state":"playing","player":2,"buttons":3843,"sound":1}', f'the guest was told {st!r}')
        ws.pad(0xFFFF)
        check(wait_for(lambda: sh.pad == 0x0F03, WAIT), f'pad is {sh.pad:#06x} for 0xffff, wanted 0x0f03')
        ws.close()
        sh.close()


@test
def more_players(tmp):
    """a system for three (zn-feed --players 3): two browsers play at once,
    each its own port, pad, bit in guests and chain of frames"""
    with Rig(tmp, feed_args=['--players', '3']) as r:
        sh = r.mapped()
        a, pa = WS(r.port), Picture()
        check(a.seated() == FIRST, 'the first guest was not player 2')
        check(wait_for(lambda: sh.guests == 0b01, WAIT), f'guests is {sh.guests:#b}, wanted 0b1')
        play(a, pa, 10)
        b, pb = WS(r.port), Picture()
        st = b.seated()
        check(st == 'S{"state":"playing","player":3,"buttons":509,"sound":1}', f'the second guest was told {st!r}')
        check(wait_for(lambda: sh.guests == 0b11, WAIT), f'guests is {sh.guests:#b}, wanted 0b11')
        f = b.frame(picture=pb)
        check(f is not None and f[0] & 3 == 3, f'player 3\'s first frame has flags {f and f[0]}, wanted KEY and PAL')
        b.ack(f[3])
        for _ in range(20):
            play(a, pa, 1)
            play(b, pb, 1)
        check(pa.is_the_feeds(), f'player 2\'s frame {pa.n} unpacks to what the feed drew')
        check(pb.is_the_feeds(), f'player 3\'s frame {pb.n} unpacks to what the feed drew')

        with awake((a, pa), (b, pb)):
            c = WS(r.port)
            st = c.status()
            check(st == TAKEN, f'a third guest was told {st!r}')
            check(c.closed_by_server(), 'the third guest was not closed')
        check(sh.guests == 0b11, f'guests is {sh.guests:#b} after the third, wanted 0b11')

        a.pad(0x0101)
        b.pad(0x0040)
        check(wait_for(lambda: sh.pad_of(0) == 0x0101 and sh.pad_of(1) == 0x0040, WAIT),
              f'pads {sh.pad_of(0):#06x} {sh.pad_of(1):#06x}, wanted 0x0101 and 0x0040')
        check(sh.pad_of(2) == 0, f'pad[2] is {sh.pad_of(2):#06x} with no player 4')

        # Player 2 goes: its pad and its bit, nothing of player 3's
        a.close()
        b.pad(0x0040)
        check(wait_for(lambda: sh.guests == 0b10 and sh.pad_of(0) == 0, WAIT),
              f'after player 2 left guests {sh.guests:#b} pad[0] {sh.pad_of(0):#06x}, wanted 0b10 and 0')
        check(sh.pad_of(1) == 0x0040, f'player 3\'s pad is {sh.pad_of(1):#06x}, wanted 0x0040')
        # The lowest free place is the next newcomer's
        d, pd = WS(r.port), Picture()
        check(d.seated() == FIRST, 'the next guest was not player 2')
        check(wait_for(lambda: sh.guests == 0b11, WAIT), f'guests is {sh.guests:#b}, wanted 0b11')
        f = d.frame(picture=pd)
        check(f is not None and f[0] & 3 == 3, 'the new player 2\'s first frame was not KEY and PAL')
        d.ack(f[3])
        for _ in range(10):
            play(d, pd, 1)
            play(b, pb, 1)
        check(pd.is_the_feeds() and pb.is_the_feeds(), 'both unpack to what the feed drew')
        b.close()
        d.close()
        check(wait_for(lambda: sh.guests == 0 and sh.pad_of(1) == 0, WAIT),
              f'all gone: guests {sh.guests:#b} pad[1] {sh.pad_of(1):#06x}')
        sh.close()


@test
def ping_and_bad_messages(tmp):
    with Rig(tmp) as r:
        sh = r.mapped()
        ws = WS(r.port)
        check(ws.seated() == FIRST, 'not player 2')
        ws.send(9, b'hi')
        check(ws.until(10, WAIT) == b'hi', 'the ping had no pong')
        for bad in (b'Q12', b'A\x01\x02', b'P\x01', b'P\x01\x00\x00', b'KK', b'K\x00', b'N1234',
                    b'J' + bytes(6), b'V', b'V\x02', b'U\x02'):
            ws.pad(0x0001)
            check(wait_for(lambda: sh.pad == 1, WAIT), 'the pad did not come')
            ws.send(2, bad)
            check(ws.closed_by_server(), f'{bad!r} did not close the guest')
            check(wait_for(lambda: sh.pad == 0 and sh.guests == 0, WAIT),
                  f'after {bad!r} pad {sh.pad:#06x} guests {sh.guests}')
            ws = WS(r.port)
            check(ws.seated() == FIRST, f'no player 2 after {bad!r}')
        ws.send(1, b'P\x01\x00')
        check(ws.closed_by_server(), 'a text message did not close the guest')
        sh.close()


@test
def key_on_request(tmp):
    """'K': the page drew nothing for a while (Picture off, the tab hidden),
    so it has no frame to add a delta to and asks for a KEY. The next frame
    is one, with its palette, at once: here with the game's frames standing
    still (zn-feed --frames, as a paused game), so it is the newest frame
    sent again, not the codec's own KEY up to 2 s on"""
    with Rig(tmp, feed_args=['--frames', '20']) as r:
        ws, pic = WS(r.port), Picture()
        check(ws.seated() == FIRST, 'not player 2')
        # Every frame of the feed's 20, acked: the last one is known, so it
        # is waited for rather than a pause of 1.5 s taken for the end
        last = 0
        while last < 20:
            f = ws.frame(picture=pic)
            if f is None:
                break
            ws.ack(f[3])
            last = f[3]
        check(last == 20, f'the frames stopped at {last}, wanted the feed\'s 20')
        check(ws.frame(0.3) is None, 'a frame came with the feed stopped')
        ws.send(2, b'K')
        f = ws.frame(picture=pic)
        check(f is not None, 'no frame came after K')
        check(f[0] & 3 == 3 and f[3] == 20, f'after K the frame is {f}, wanted frame 20 as KEY and PAL')
        check(pic.is_the_feeds(), 'and it unpacks to what the feed drew')
        ws.ack(20)
        check(ws.frame(0.3) is None, 'K sent more than the one frame')
        # Asked again with frames flowing, as the page asks: from inside a
        # frame it has nothing to add to, before that frame's ack (play.js,
        # take() then frame()). That frame still holds one of its two
        # places in flight (GUEST_FLIGHT), so one other at most was on its
        # way before the K was read, and a KEY is among the next two. Sent
        # after the ack, as this did, both places could be filled first and
        # the KEY came third (2026-12-03, a CI runner on Ubuntu; 2 of 40
        # under load in a container, none of 40 asked as the page asks)
        ws.close()
    with Rig(tmp) as r:
        ws, pic = WS(r.port), Picture()
        check(ws.seated() == FIRST, 'not player 2')
        play(ws, pic, 4)
        f = ws.frame(picture=pic)
        check(f is not None, 'frames stopped for a guest that acks every one')
        ws.send(2, b'K')
        ws.ack(f[3])
        keys = []
        for _ in range(2):
            f = ws.frame(picture=pic)
            check(f is not None, 'frames stopped after K')
            ws.ack(f[3])
            keys.append(f[0] & 3 == 3)
        check(any(keys), f'no KEY and PAL among the two frames after K: {keys}')
        play(ws, pic, 5)
        check(pic.is_the_feeds(), 'and the frames after it unpack to what the feed drew')
        ws.close()


@test
def ended_when_share_goes(tmp):
    for how, want in (('removed', 'ended'), ('magic cleared', 'ended'),
                      ('SIGTERM', 'stopped'), ('removed, then SIGTERM', 'ended'),
                      ('launcher gone', 'stopped')):
        with Rig(tmp) as r:
            sh = r.mapped(write=True)
            ws = WS(r.port)
            check(ws.seated() == FIRST, 'not player 2')
            check(ws.frame() is not None, 'no frame came')
            ws.pad(0x0100)
            check(wait_for(lambda: sh.pad == 0x0100, WAIT), 'the pad did not come')
            t0 = time.monotonic()
            if how.startswith('removed'):
                os.unlink(r.share)
            elif how == 'magic cleared':
                struct.pack_into('<I', sh.m, 0, 0)
            if how == 'launcher gone':
                r.p.stdin.close()
            if how.endswith('SIGTERM'):
                r.p.send_signal(signal.SIGTERM)
            st = ws.seated()
            check(st == f'S{{"state":"{want}"}}', f'share {how}: the guest was told {st!r}, wanted {want}')
            check(ws.closed_by_server(), f'share {how}: the guest was not closed')
            try:
                rc = r.p.wait(timeout=WAIT)
            except subprocess.TimeoutExpired:
                rc = None
            check(rc == 0, f'share {how}: ZyperNet exited {rc}, wanted 0')
            # Within a second by its own clock: from the last look that
            # found the game going (a SIGTERM wakes it at once) to its end,
            # after its guests heard. The wall clock here counted this
            # side's own steps too, on a loaded machine (2026-11-24).
            end = r.stamps(r'zypernet: the game ended at (\d+) ms, (\d+) ms after the look before')
            end = [(int(at), int(look)) for at, look in end] or \
                [(int(at), 0) for at in r.stamps(r'zypernet: stopped at (\d+) ms')]
            gone = r.stamps(r'zypernet: gone at (\d+) ms')
            took = end[0][1] + int(gone[0]) - end[0][0] if len(end) == 1 and len(gone) == 1 else None
            check(took is not None and took < 1000,
                  f'share {how}: ZyperNet took {took} ms by its own clock to go, wanted under 1000 '
                  f'({time.monotonic() - t0:.2f} s here)')
            check(sh.pad == 0 and sh.guests == 0,
                  f'share {how}: ZyperNet left pad {sh.pad:#06x} guests {sh.guests}')
            sh.close()


@test
def feed_writes_buttons_and_players(tmp):
    """zn-feed's --buttons and --players, into the share as Diatom's
    SETGUEST writes them"""
    for args, want in (([], (PAD_MASK, 2)), (['--buttons', '0x0F03', '--players', '3'], (0x0F03, 3)),
                       (['--buttons', '0xF000', '--players', '9'], (PAD_MASK, 2))):
        share = tmp / 'share-header'
        feed = subprocess.Popen([str(FEED), '--share', str(share), '--frames', '1'] + args,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            check(wait_for(lambda: share.exists() and share.stat().st_size >= SIZE, WAIT), 'no share file')
            sh = Share(share)
            check(wait_for(lambda: sh.magic == MAGIC, WAIT), 'the share has no magic')
            got = (sh.word(BUTTONS_AT), sh.word(PLAYERS_AT))
            check(got == want, f'zn-feed {args}: buttons and players {got}, wanted {want}')
            sh.close()
        finally:
            feed.send_signal(signal.SIGTERM)
            feed.wait()


@test
def one_session(tmp):
    """its first line is the launcher's ID for it, and a share with another one,
    from a start that was given up, is waited past until its own comes"""
    share = tmp / 'share-old'
    old = subprocess.Popen([str(FEED), '--share', str(share), '--id', 'fedcba9876543210'],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    new = None
    try:
        check(wait_for(lambda: share.exists() and share.stat().st_size >= SIZE and Share(share).magic == MAGIC, WAIT),
              'no share file')
        with Rig(tmp, feed=False, share=share, session=SESSION) as r:
            check(wait_for(r.said, WAIT) == [f'SESSION {SESSION}'], f'it said {r.said()}')
            time.sleep(0.5)
            check(r.said() == [f'SESSION {SESSION}'], f'it took the share of another session: {r.said()}')
            old.send_signal(signal.SIGTERM)
            old.wait()
            new = subprocess.Popen([str(FEED), '--share', str(share), '--id', SESSION],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            ws = WS(r.listening())
            check(ws.seated() == FIRST, 'its own share has no player 2')
            ws.close()
    finally:
        for p in (old, new):
            if p and p.poll() is None:
                p.kill()
            if p:
                p.wait()


@test
def feed_replays_rgba(tmp):
    w, h, colors = 256, 240, [(200, 10, 30), (20, 180, 40), (5, 60, 250)]
    fixture = tmp / 'fixture.rgba'
    with open(fixture, 'wb') as f:
        for c in colors:
            f.write(bytes(c + (255,)) * (w * h))
    share = tmp / 'share-rgba'
    feed = subprocess.Popen([str(FEED), '--share', str(share), '--fps', '60', '--rgba', str(fixture),
                             '--frames', '5'], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        check(wait_for(lambda: share.exists() and share.stat().st_size >= SIZE, WAIT), 'no share file')
        sh = Share(share)
        check(wait_for(lambda: sh.magic == MAGIC and sh.frame == 5, WAIT), f'frame is {sh.frame}, wanted 5')
        time.sleep(0.1)
        check(sh.frame == 5, f'the feed went on past --frames 5 to {sh.frame}')
        for s in range(3):
            seq, sw, shh, n = sh.slot(s)
            check(seq % 2 == 0 and (sw, shh) == (w, h), f'slot {s}: seq {seq}, {sw}x{shh}')
            r, g, b = colors[(n - 1) % 3]
            for x, y in ((0, 0), (255, 239), (100, 50)):
                px = sh.pixel(s, x, y, w)
                check(px[:3] == bytes([b, g, r]), f'share frame {n} at {x},{y} is {list(px)}, '
                      f'wanted fixture frame {(n - 1) % 3} as XRGB8888')
        feed.send_signal(signal.SIGTERM)
        check(feed.wait(timeout=WAIT) == 0, 'the feed did not exit 0 on SIGTERM')
        check(sh.magic == 0, 'the feed left the magic set')
        check(not share.exists(), 'the feed left the share file')
        sh.close()
    finally:
        if feed.poll() is None:
            feed.kill()
        feed.wait()
        if feed.stderr:
            feed.stderr.close()


# The slow ones, 5 s or more each: started first, each in a thread of its own

@slow
def pad_only_guest_is_heard(tmp):
    with Rig(tmp) as r:
        ws, sh = WS(r.port), r.mapped()
        check(ws.seated() == FIRST, 'not player 2')
        picture_off(ws)
        end = time.monotonic() + 5.2
        while time.monotonic() < end:
            msg = ws.recv(WAIT)
            check(msg and msg[0] == 9, 'expected a WebSocket ping and no pictures')
            ws.send(10, msg[1])
        ws.pad(1)
        check(wait_for(lambda: sh.pad == 1, WAIT), 'live pad-only guest timed out')
        check(ws.hung_up(), 'silent pad-only guest never timed out')
        check(not sh.guests and not sh.pad, 'lost pad-only guest held the port')
        ws.close()
        sh.close()


@slow
def stalled_video(tmp):
    with Rig(tmp) as r:
        ws = WS(r.port)
        check(ws.seated() == FIRST, 'not player 2')
        picture_off(ws)
        ws.send(2, b'V' + bytes([1]))
        count = 0
        while True:
            msg = ws.recv(WAIT)
            check(msg, 'video stall never timed out')
            if msg[0] == EOF:
                break
            if msg[0] == 9:
                ws.send(10, msg[1])  # native pong even with a blocked decoder
            elif msg[0] == 2:
                count += 1
                check(count <= 2, 'too many stalled frames')
        check(count == 2 and r.stamps(r'zypernet: player 2 left .*without picture progress'),
              'pongs kept a stalled video client alive')
        ws.close()


@slow
def quiet_guest_is_dropped(tmp):
    """a phone out of range sends no FIN: 5 s of nothing with a frame unacked"""
    with Rig(tmp) as r:
        sh = r.mapped()
        t0 = time.monotonic()           # before its clock for the guest starts
        ws = WS(r.port)
        check(ws.seated() == FIRST, 'not player 2')
        check(ws.frame() is not None, 'no frame came')
        gone = wait_for(lambda: sh.guests == 0, WAIT, step=0.05)
        took = time.monotonic() - t0
        check(gone, f'a guest that said nothing for {WAIT} s is still player 2')
        # Never early, by this side's clock: load only makes it later. Both
        # sides by its own, as its log says them: since when it was silent
        # (the first frame it did not answer), the drop 5000 ms or more after
        # that and the pass before under 5000. This side's look comes as late
        # as a loaded machine runs it (7.3 s, 2026-11-24), and so can its
        # pass (6.3 s, 2026-12-10), but the pass before is under 5000 all the
        # same. A 6 s rule fails whenever it passed between the two.
        check(took >= 4.9, f'the quiet guest was dropped after {took:.1f} s, wanted 5')
        went = r.stamped(r'zypernet: player 2 left at (\d+) ms \(the pass before at (-?\d+) ms\): '
                         r'5 s silent after ping, since (\d+) ms')
        silent, before = ((int(went[0][0]) - int(went[0][2]), int(went[0][1]) - int(went[0][2]))
                          if went else (None, None))
        check(silent is not None and before < 5000 <= silent,
              f'ZyperNet dropped the quiet guest after {silent} ms of silence, {before} at the pass before, '
              f'by its own clock ({went}), wanted the first pass 5000 after it began')
        check(ws.hung_up(), 'the quiet guest\'s socket was not closed')
        b = WS(r.port)
        check(b.seated() == FIRST, 'the next guest was not player 2')
        b.close()
        sh.close()


def asleep_gives_its_place(tmp, door, come):
    with Rig(tmp, door=door) as r:
        sh = r.mapped()
        old = come(r)
        check(old.seated() == FIRST, 'the first page was not player 2')
        f = old.frame()
        check(f is not None, 'no frame came to the first page')
        old.ack(f[3])
        old.pad(0x0100)
        # Asleep: more than a second with nothing said, less than the 5 s it
        # would go by itself (the log's line says which of the two it was)
        time.sleep(1.5)
        new, pic = come(r), Picture()
        st = new.seated()
        log = r.log.read_text(errors='replace')
        check(st == FIRST, f'the page opened again was told {st!r}: {log!r}')
        check('asleep, and its phone opened the page again' in log,
              f'the first page did not go for being asleep: {log!r}')
        check(old.hung_up(), 'the page asleep kept its socket')
        check(sh.guests == 1 and sh.pad == 0, f'guests {sh.guests}, pad {sh.pad:#06x}: wanted 1 and nothing held')
        f = new.frame(picture=pic)
        check(f is not None and f[0] & 3 == 3, 'its first frame was not KEY and PAL')
        new.ack(f[3])
        play(new, pic, 10)
        # The first page awake again asks for a place: the new one plays on
        with awake((new, pic)):
            back = come(r)
            st = back.status()
            check(st == TAKEN, f'the first page, awake again, was told {st!r}')
            check(back.closed_by_server(), 'it was not closed')
        check('told it is taken' in r.log.read_text(errors='replace'), 'the log does not say that one was turned away')
        check(sh.guests == 1, f'guests is {sh.guests}')
        new.close()
        sh.close()


@slow
def page_opened_twice(tmp):
    """the camera's browser joined and sleeps, then Safari opens the page"""
    asleep_gives_its_place(tmp, 'open', lambda r: WS(r.port))


@slow
def page_opened_twice_with_the_pin(tmp):
    def come(r):
        ws = WS(r.port)
        check(ws.status() == PIN_ASK, 'the PIN was not asked for')
        ws.pin(r.pin)
        return ws
    asleep_gives_its_place(tmp, 'new', come)


def still_then_on(tmp, seconds, second_page):
    """the game stands still for `seconds`, its menu open: no frame to ack, so
    the page says nothing, and it is not silent for that when the game goes on"""
    with Rig(tmp) as r:
        a, pic = WS(r.port), Picture()
        check(a.seated() == FIRST, 'not player 2')
        play(a, pic, 5)
        # 0.3 s to an ack, so the second page comes while the first frame
        # after the pause still waits for its own
        with awake((a, pic), takes=0.3):
            time.sleep(0.5)
            r.feed.send_signal(signal.SIGSTOP)
            time.sleep(seconds)
            r.feed.send_signal(signal.SIGCONT)
            if second_page:
                time.sleep(0.05)
                b = WS(r.port)
                st = b.seated()
                check(st == TAKEN, f'a second page as the game goes on was told {st!r}')
                check(b.closed_by_server(), 'the second page was not closed')
            time.sleep(1)
        play(a, pic, 10)
        left = r.stamps(r'zypernet: player 2 left .*')
        check(not left, f'the game stood still for {seconds} s, and its player went: {left}')
        a.close()


@slow
def still_game_and_a_second_page(tmp):
    still_then_on(tmp, 2, True)


@slow
def still_game_keeps_its_player(tmp):
    still_then_on(tmp, 6, False)


@slow
def acking_guest_stays(tmp):
    with Rig(tmp) as r:
        sh = r.mapped()
        ws = WS(r.port)
        check(ws.seated() == FIRST, 'not player 2')
        end = time.monotonic() + 6.0
        while time.monotonic() < end:
            f = ws.frame()
            check(f is not None, 'frames stopped for a guest that acks every one')
            ws.ack(f[3])
        check(sh.guests == 1, 'a guest that acks every frame was dropped')
        ws.close()
        sh.close()


@slow
def pad_only_wakes_seldom(tmp):
    """A quiet pad still wakes for buttons or HTTP, without polling for video."""
    with Rig(tmp) as r:
        sh, ws = r.mapped(), WS(r.port)
        check(ws.status() == FIRST, 'no pad-only guest')
        start = sh.beat
        end = time.monotonic() + WAIT
        while sh.beat - start < 40:
            check(time.monotonic() < end, 'pad-only beat stopped')
            msg = ws.recv(WAIT)
            check(msg and msg[0] == 9, 'expected a quiet pad and a ping')
            ws.send(10, msg[1])
        ws.pad(1)
        check(wait_for(lambda: sh.pad == 1, WAIT), 'input did not wake the server')
        check(r.get('/play/')[0] == 200, 'HTTP did not wake the server')
        ws.close()
        check(wait_for(lambda: not sh.guests, WAIT), 'no disconnect after quiet pad')
        r.p.send_signal(signal.SIGTERM)
        _, status, ru = os.wait4(r.p.pid, 0)
        secs = time.monotonic() - r.started
        woke = ru.ru_nvcsw + ru.ru_nivcsw
        check(os.WIFEXITED(status) and os.WEXITSTATUS(status) == 0, f'ZyperNet ended with {status}')
        check(woke < 120 * secs, f'ZyperNet woke {woke} times in {secs:.1f} s for a pad-only guest')
        sh.close()


@slow
def idle_wakes_seldom(tmp):
    """with no guest it waits in poll() for a browser, its next beat (50 ms)
    or its next look at the share (100 ms), not a 2 ms nap: some 20 wakeups a
    second for a game nobody joins, not 500. Its context
    switches count them (macOS counts every one as involuntary)."""
    with Rig(tmp) as r:
        sh = r.mapped()
        time.sleep(0.3)
        # Some 2 s of beats, waited for, not slept for: a loaded machine
        # runs it late and moved it fewer times in a fixed 2 s
        # (2026-11-24). The wakeups are counted over however long it took.
        b0 = sh.beat
        wait_for(lambda: sh.beat - b0 >= 40, WAIT, step=0.05)
        beats = sh.beat - b0
        # Still at once for a browser
        s, _, _ = r.get('/play/')
        r.p.send_signal(signal.SIGTERM)
        _, status, ru = os.wait4(r.p.pid, 0)
        secs = time.monotonic() - r.started
        woke = ru.ru_nvcsw + ru.ru_nivcsw
        check(beats >= 40, f'the beat moved {beats} times in {WAIT} s with nobody there, wanted 40')
        check(s == 200, f'GET /play/ after the idle wait was {s}')
        check(os.WIFEXITED(status) and os.WEXITSTATUS(status) == 0, f'ZyperNet ended with {status}')
        check(woke < 120 * secs, f'ZyperNet woke {woke} times in {secs:.1f} s with nobody there, '
              f'wanted some 20 a second')
        sh.close()


@slow
def no_share_gives_up(tmp):
    with Rig(tmp, feed=False, share=tmp / 'never') as r:
        t0 = r.started                  # before its own 5 s began
        try:
            rc = r.p.wait(timeout=WAIT)
        except subprocess.TimeoutExpired:
            rc = None
        took = time.monotonic() - t0
        check(rc == 1, f'ZyperNet with no share exited {rc}, wanted 1')
        # Never early by this side's clock, which began before its: load
        # only makes it later. The late side by its own, as its log says
        # it: 7.3 s here was a loaded machine, not a rule (2026-11-24). A
        # second over is its 20 ms nap and a late wakeup; a 6 s rule fails.
        check(took >= 4.9, f'ZyperNet gave up on the share after {took:.1f} s, wanted 5')
        at = r.stamps(r'zypernet: no share at .* after 5 s, at (\d+) ms')
        check(len(at) == 1 and 5000 <= int(at[0]) < 6000,
              f'ZyperNet gave up on the share at {at} ms by its own clock, wanted 5000')


if __name__ == '__main__':
    sys.exit(run_all('zypernet stream', TESTS, SLOW))

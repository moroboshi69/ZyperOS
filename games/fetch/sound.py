#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The ROM's sound effects.

    sound.py OUT BRR [--wav DIR]

What ZyperOS already has comes from design/sounds/bubble, as a small bubble
is how the toys come. What it has not is made here: the two dogs' barks, a
bubble's burst, a toy at home, the gold one, a landing, and the day that was
too short. The music is in D minor, so what rings here rings in that.

BRR is tools/brr.c, built. OUT gets effects.brr and what src/spc.asm and
src/main.c read of it: sounds.inc, dir.inc, sounds.h.
"""
import math
import struct
import subprocess
import sys
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
RATE = 16000
AT = 0x0B00            # in the sound chip's memory, after src/spc.asm's rings
END = 0xFFC0


def noise(seed):
    """White noise, the same on every run"""
    x = seed
    while True:
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        yield x / 2147483648.0 - 1.0


def band(x, hz, q, rate=RATE):
    """Through a band-pass (the RBJ cookbook's, 0 dB at its peak); hz may be a function of time"""
    out, x1, x2, y1, y2 = [], 0.0, 0.0, 0.0, 0.0
    for i, v in enumerate(x):
        w = 2 * math.pi * (hz(i / rate) if callable(hz) else hz) / rate
        a = math.sin(w) / (2 * q)
        y = (a * v - a * x2 + 2 * math.cos(w) * y1 - (1 - a) * y2) / (1 + a)
        x2, x1, y2, y1 = x1, v, y1, y
        out.append(y)
    return out


def ramp(points):
    """A line through (seconds, value), smooth at each"""
    def at(t):
        if t <= points[0][0]:
            return points[0][1]
        for (t0, v0), (t1, v1) in zip(points, points[1:]):
            if t < t1:
                u = (t - t0) / (t1 - t0)
                return v0 + (v1 - v0) * u * u * (3 - 2 * u)
        return points[-1][1]
    return at


def third(x):
    """48000 samples a second as 16000"""
    taps = [(math.sin(math.pi * 0.31 * k) / (math.pi * k) if k else 0.31) * (0.54 + 0.46 * math.cos(math.pi * k / 25)) for k in range(-24, 25)]
    return [sum(h * x[i + k] for k, h in zip(range(-24, 25), taps) if 0 <= i + k < len(x)) for i in range(0, len(x), 3)]


def bark(seconds, pitch, loud, mouth, rasp, seed):
    """A dog's voice: the folds, as a train of pulses whose pitch goes up and
    down again in one bark and is never quite even, with breath in it, through
    a mouth that opens and shuts (each of `mouth` a resonance: its hertz over
    time, its q, how much of it)"""
    fine = 3 * RATE                                  # so the buzz has room, and folds nothing back
    f, e, air = ramp(pitch), ramp(loud), noise(seed)
    folds, phase, wobble, breath = [], 0.0, 0.0, 0.0
    for i in range(int(seconds * fine)):
        t = i / fine
        r = next(air)
        wobble += (r - wobble) * 0.006
        breath += (r - breath) * 0.5
        phase += f(t) * (1 + 0.9 * wobble) / fine
        p = phase % 1.0
        # They open slowly and shut at once
        pulse = (1 - math.cos(math.pi * p / 0.42)) / 2 if p < 0.42 else math.cos(math.pi * (p - 0.42) / 0.22) if p < 0.53 else 0.0
        much = 1 - rasp * (int(phase) & 1)           # every other pulse less: a growl under it
        folds.append((pulse * much + 0.05 * breath * (0.3 + pulse)) * e(t))
    edges = [b - a for a, b in zip([0.0] + folds, folds)]
    top = max(map(abs, edges))
    edges = [v / top for v in edges]
    out = [0.12 * v for v in edges]
    for hz, q, much in mouth:
        for i, v in enumerate(band(edges, ramp(hz), q, fine)):
            out[i] += much * v
    top = max(map(abs, out))
    return third([math.tanh(2.2 * v / top) for v in out])


def tone(seconds, hz, parts, rise=0.002, fall=6.0):
    """A struck thing: each of `parts` a multiple of the pitch, how much, how much quicker it goes"""
    f = ramp(hz) if isinstance(hz, list) else (lambda t: hz)
    out, phase, n = [], 0.0, int(seconds * RATE)
    for i in range(n):
        t = i / RATE
        phase += f(t) / RATE
        v = sum(much * math.sin(2 * math.pi * k * phase) * math.exp(-fall * quick * t) for k, much, quick in parts if k * f(t) < 7600)
        out.append(v * min(1.0, t / rise) * min(1.0, (n - i) / (0.01 * RATE)))
    return out


def add(*sounds):
    """Each (seconds, how much, samples), together"""
    out = [0.0] * max(int(t * RATE) + len(s) for t, _, s in sounds)
    for t, much, s in sounds:
        for i, v in enumerate(s):
            out[int(t * RATE) + i] += much * v
    return out


def ours(name):
    """One of ZyperOS's own, as a third as many samples"""
    with wave.open(str(ROOT / "design/sounds/bubble" / (name + ".wav"))) as w:
        assert (w.getframerate(), w.getnchannels(), w.getsampwidth()) == (48000, 1, 2)
        x = struct.unpack(f"<{w.getnframes()}h", w.readframes(w.getnframes()))
    return third(x)


def yap(low, seed, seconds=0.21):
    """Zyper's own voice, a miniature schnauzer's with a deep one: `low` is its
    pitch at the top. What makes it a dog and not a horn: no two beats of the
    folds are alike in length or strength; they stumble into every other beat
    at the start and the end, where the voice breaks; the breath goes through
    them with each beat; the mouth snaps open and closes slowly, so the sound
    goes from "o" to "a" to "u"; and air is left when the voice is done"""
    fine = 3 * RATE
    air = noise(seed)
    pitch = ramp([(0, 0.62 * low), (0.022, 0.97 * low), (0.05, low), (0.10, 0.88 * low), (0.15, 0.66 * low), (seconds, 0.5 * low)])
    loud = ramp([(0, 0), (0.006, 0.9), (0.03, 1), (0.085, 0.8), (0.14, 0.30), (0.175, 0.05), (seconds, 0)])
    rough = ramp([(0, 0.55), (0.03, 0.22), (0.09, 0.18), (0.15, 0.6), (seconds, 0.7)])
    breath = ramp([(0, 0), (0.004, 1.0), (0.02, 0.45), (0.10, 0.40), (0.15, 0.55), (0.18, 0.35), (seconds, 0)])
    n = int(seconds * fine)
    flow, gate, at, beat = [0.0] * n, [0.0] * n, 0.0, 0
    while at < n:
        t = at / fine
        long = fine / (pitch(t) * (1 + 0.045 * next(air)))
        much = loud(t) * (1 + 0.22 * next(air)) * (1 - rough(t) * (beat & 1))
        opens, shuts = 0.46 + 0.05 * next(air), 0.13
        for i in range(int(at), min(n, int(at + long) + 1)):
            p = (i - at) / long
            v = (1 - math.cos(math.pi * p / opens)) / 2 if p < opens else math.cos(math.pi * (p - opens) / (2 * shuts)) if p < opens + shuts else 0.0
            if p >= 0:
                flow[i], gate[i] = v * much, v
        at += long
        beat += 1
    buzz = [b - a for a, b in zip([0.0] + flow, flow)]
    top = max(map(abs, buzz))
    hiss, was = [], 0.0
    for i in range(n):
        was += (next(air) - was) * 0.6
        hiss.append(was * breath(i / fine) * (0.25 + 0.75 * gate[i]))
    # Hertz over the bark, its q, its part of the buzz and of the breath; by
    # turns the other way up, as the resonances of one throat are
    throat = (([(0, 520), (0.03, 980), (0.09, 900), (0.17, 560)], 4.5, 1.0, 0.30),
              ([(0, 1250), (0.03, 1850), (0.09, 1700), (0.17, 1200)], 6, -0.75, 0.55),
              ([(0, 2700), (0.03, 3150), (0.17, 2700)], 6, 0.85, 0.8),
              ([(0, 4300), (0.17, 4100)], 5, -0.55, 0.8))
    out = [0.25 * f * loud(i / fine) for i, f in enumerate(flow)]
    middle = sum(out) / n
    out = [v - middle * loud(i / fine) for i, v in enumerate(out)]
    for hz, q, voiced, blown in throat:
        for i, v in enumerate(band([voiced * b / top + 0.18 * blown * h for b, h in zip(buzz, hiss)], ramp(hz), q, fine)):
            out[i] += v
    top = max(map(abs, out))
    # The ground gives a little of it back
    late = int(0.011 * fine)
    out = [v + (0.16 * out[i - late] if i >= late else 0) for i, v in enumerate(out)]
    return third([math.tanh(2.0 * v / top) for v in out])


D5, F5, A4 = 587.33, 698.46, 440.0
BELL = ((1, 1.0, 1.0), (2, 0.35, 1.6), (3, 0.16, 2.6), (5.4, 0.07, 5.0))


def halved(x):
    """8000 samples a second, for what has nothing above 3500 Hz: half the memory"""
    taps = [(math.sin(math.pi * 0.46 * k) / (math.pi * k) if k else 0.46) * (0.54 + 0.46 * math.cos(math.pi * k / 17)) for k in range(-16, 17)]
    return [sum(h * x[i + k] for k, h in zip(range(-16, 17), taps) if 0 <= i + k < len(x)) for i in range(0, len(x), 2)], 8000


def sounds():
    """name, its loudness (127 is the most), its samples (and how many a second, when not 16000)"""
    air = noise(0x2F6E2B1)
    burst = [next(air) for _ in range(int(0.045 * RATE))]
    burst = [v * math.exp(-i / (0.007 * RATE)) for i, v in enumerate(band(burst, 3200, 0.8))]
    thud = [next(air) for _ in range(int(0.07 * RATE))]
    thud = [v * math.exp(-i / (0.018 * RATE)) for i, v in enumerate(band(thud, 420, 0.9))]
    return (
        # Two of Zyper's, by turns: the same one again would be a machine's
        ("bark_zyper", 96, yap(470, 0x9E3779B9)),
        ("bark_zyper2", 96, yap(440, 0x51D7348D, 0.23)),
        # A golden retriever's: a round woof from the chest
        ("bark_friend", 104, bark(0.26, [(0, 150), (0.045, 330), (0.11, 270), (0.25, 120)],
                                  [(0, 0), (0.014, 1), (0.12, 0.8), (0.255, 0)],
                                  [([(0, 420), (0.07, 820), (0.22, 400)], 3, 1.0), ([(0, 1000), (0.07, 1450), (0.22, 950)], 4, 0.6), ([(0, 2500)], 5, 0.22)],
                                  0.35, 0x7F4A7C15)),
        ("pop", 95, add((0, 0.55, burst), (0, 1.0, tone(0.085, [(0, 520), (0.05, 1500)], ((1, 1.0, 1.0),), 0.001, 34)))),
        # At the pitch of the scale that src/main.c climbs, from D
        ("home", 72, tone(0.42, D5, BELL, 0.002, 8.5)),
        ("gold", 72, add(*((0.055 * k, 0.8 - 0.08 * k, tone(0.40, D5 * 2 ** (s / 12), BELL, 0.002, 9)) for k, s in enumerate((0, 3, 7, 12, 15))))),
        ("land", 60, add((0, 0.8, thud), (0, 0.7, tone(0.07, [(0, 150), (0.05, 70)], ((1, 1.0, 1.0),), 0.002, 40)))),
        # The day done: the scale's own chord, up
        ("done", 88, halved(add(*((t, 0.62, tone(0.62 if k == 4 else 0.34, F5 * 2 ** (s / 12), BELL, 0.002, 5.0 if k == 4 else 8))
                            for k, (t, s) in enumerate(((0, 0), (0.10, 4), (0.20, 7), (0.30, 4), (0.40, 12))))))),
        # The night was first: two soft steps down
        ("late", 80, halved(add((0, 0.8, tone(0.34, A4, ((1, 1.0, 1.0), (2, 0.25, 1.5)), 0.012, 6)), (0.24, 0.8, tone(0.60, A4 * 2 ** (-7 / 12), ((1, 1.0, 1.0), (2, 0.25, 1.5)), 0.012, 4.5))))),
        ("jump", 58, halved(ours("whoosh"))),
        ("snore", 34, halved(ours("snore"))),
        ("tick", 36, ours("move")),
    )


def main():
    out, brr = Path(sys.argv[1]), sys.argv[2]
    out.mkdir(parents=True, exist_ok=True)
    at, blob, places, volumes, lows, names = AT, b"", [], [0], [0], []
    for name, loud, x in sounds():
        x, rate = x if isinstance(x, tuple) else (x, RATE)
        top = max(map(abs, x))
        raw = struct.pack(f"<{len(x)}h", *(round(v / top * 26000) for v in x))
        if "--wav" in sys.argv:
            d = Path(sys.argv[sys.argv.index("--wav") + 1])
            d.mkdir(parents=True, exist_ok=True)
            with wave.open(str(d / (name + ".wav")), "wb") as w:
                w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
                w.writeframes(raw)
        (out / "one.raw").write_bytes(raw)
        subprocess.run([brr, "effect", str(out / "one.raw"), str(out / "one.brr")], check=True)
        data = (out / "one.brr").read_bytes()
        places.append(at + len(blob))
        blob += data
        volumes.append(loud)
        lows.append(12 if rate == RATE else 0)
        names.append(name)
    (out / "one.raw").unlink()
    (out / "one.brr").unlink()
    if max(volumes) > 127:
        raise SystemExit("sound: louder than 127 is the other way up")
    if AT + len(blob) > END or len(blob) > 0x7FF0:
        raise SystemExit(f"sound: {len(blob)} bytes of effects are too many")
    (out / "effects.brr").write_bytes(blob)
    made = "GENERATED by games/fetch/sound.py: edit that, never this."
    (out / "sounds.inc").write_text(f"; {made}\nvolumes:\n\t.db {', '.join(map(str, volumes))}\nlows:\n\t.db {', '.join(map(str, lows))}\n")
    (out / "dir.inc").write_text(f"; {made}\n" + "".join(f"\t.dw {p}, {p}\n" for p in places))
    (out / "sounds.h").write_text(f"/* {made} */\n#ifndef FETCH_SOUNDS_H\n#define FETCH_SOUNDS_H\n" +
                                  "".join(f"#define SND_{n.upper()} {i + 1}\n" for i, n in enumerate(names)) + "#endif\n")
    print(f"sound: {len(names)} effects, {len(blob)} bytes of the sound chip's {END - AT}")


if __name__ == "__main__":
    main()

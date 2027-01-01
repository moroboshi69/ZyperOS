#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""zycast against a receiver that is none (tools/zycast-fake.py), on the
loopback: a whole session, and the ways one ends.

  - connect, the app started, the OFFER answered, pictures and sound, a
    packet that is lost and sent again, a whole picture on the receiver's
    word, the stop: the receiver has every frame, each made from the one
    before it, and the first one opens as H.264 with the OFFER's key
  - the same with a receiver that does not say what it lost: the row on lost
    packets must see that none came again
  - a receiver that says PING without a pause: the pictures go on
  - a receiver that cannot mirror, one that refuses the OFFER, one that
    sends what is no message, one that takes only the sound, one on which
    somebody starts something else, one that freezes (15 s), one that goes
    away: zycast ends by itself and says why
  - its state's file while it runs: "sound 1" only where sound really goes
    out (not for a TV that takes the picture alone), with no 0 between, and
    "beat" going up each second, for a stream of sound alone too
  - the launcher that started it goes away (the pipe it holds ends): it ends
    within three seconds and says so
  - Stop while the TV still starts: at once here, and the TV is told as soon
    as it named its session, but never when that is a newer share's
  - the log says each step, what the TV takes and how it ended, and no address
  - beside another viewer of the capture, a TV that is not there, one that
    refuses and one that goes away: the other viewer's pictures go on
  - a state's file that a newer share has written is left as it is
  - with the capture itself (build-native/zycap-fake) and no sign of a share on
    its panel: the TV has the card, the state says "watching", which is what the
    handheld puts its sign up for, and no picture goes; with the sign they go

No real receiver is touched. Skips without build-native/zycast."""
import os, signal, subprocess, sys, time

import scratch

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "build-native", "zycast")
FAKE = os.path.join(ROOT, "tools", "zycast-fake.py")
CAPTURE = os.path.join(ROOT, "build-native", "zycap-fake")
fails = 0

def check(ok, what):
    global fails
    if not ok:
        fails += 1
        print("FAIL", what)

def fake(*args):
    p = subprocess.Popen([sys.executable, FAKE, *args], stdout=subprocess.PIPE, text=True)
    return p, int(p.stdout.readline().split()[1])

def run(port, seconds, *more, trace=None):
    """zycast for `seconds`, then SIGTERM (None: until it ends by itself); its stdout"""
    z = subprocess.Popen([BIN, "--tv", "127.0.0.1", "--port", str(port), "--test", "--fps", "30", *more], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        if seconds is None:
            out, err = z.communicate(timeout=30)
        else:
            time.sleep(seconds); z.send_signal(signal.SIGTERM)
            out, err = z.communicate(timeout=5)
    except subprocess.TimeoutExpired:
        z.kill(); out, err = z.communicate()
        check(False, "zycast ends in time")
    if trace is not None: trace.extend(err.splitlines())
    return out

def states(port, seconds, *more):
    """The state's file read ten times a second while zycast runs, as dicts"""
    path = os.path.join(scratch.folder("zycast-check-"), "state")
    z = subprocess.Popen([BIN, "--tv", "127.0.0.1", "--port", str(port), "--test", "--fps", "30", "--state", path, *more],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    seen, end = [], time.time() + seconds
    while time.time() < end:
        time.sleep(0.1)
        if os.path.exists(path): seen.append(dict(l.split(" ", 1) for l in open(path).read().splitlines()))
    z.send_signal(signal.SIGTERM)
    try: z.wait(timeout=5)
    except subprocess.TimeoutExpired: z.kill(); check(False, "zycast ends in time")
    return seen

def signed(sign_after):
    """Six seconds of a share over the capture: the state's words, and the stream's numbers.
    The sign is up from `sign_after` seconds on, or never (None)"""
    tmp = scratch.folder("zycast-check-")
    sock, sign, state = (os.path.join(tmp, x) for x in ("s", "sign", "state"))
    # --show: no program that draws is here to say that its screen may be seen
    cap = subprocess.Popen([CAPTURE, "--sock", sock, "--show"], stderr=subprocess.DEVNULL,
                           env=dict(os.environ, ZYCAP_FAKE_SIGN=sign, ZYCAP_FAKE_FMT="nv12"))
    f, port = fake()
    z = subprocess.Popen([BIN, "--tv", "127.0.0.1", "--port", str(port), "--cap", sock, "--fps", "30", "--state", state],
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    words, t0 = [], time.time()
    while time.time() - t0 < 6:
        time.sleep(0.1)
        if sign_after is not None and time.time() - t0 >= sign_after and not os.path.exists(sign): open(sign, "w").write("share")
        if os.path.exists(state): words.append(dict(l.split(" ", 1) for l in open(state).read().splitlines())["state"])
    z.send_signal(signal.SIGTERM)
    try: z.communicate(timeout=5)
    except subprocess.TimeoutExpired: z.kill(); z.communicate(); check(False, "zycast ends in time")
    time.sleep(0.3)
    log = heard(f)
    cap.terminate(); cap.wait(timeout=5)
    s = numbers(log)
    return words, s

def beside():
    """One reader of the capture whose viewer watches, and beside it a TV that is not there, one that refuses and one that
    goes away while it plays: the first one's pictures go on through all three (zystream reads by the same source.c)"""
    tmp = scratch.folder("zycast-check-")
    sock, sign = os.path.join(tmp, "s"), os.path.join(tmp, "sign")
    with open(sign, "w") as s: s.write("share")
    cap = subprocess.Popen([CAPTURE, "--sock", sock, "--show"], stderr=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                           env=dict(os.environ, ZYCAP_FAKE_SIGN=sign, ZYCAP_FAKE_FMT="nv12"))
    time.sleep(0.5)
    one = lambda port: subprocess.Popen([BIN, "--tv", "127.0.0.1", "--port", str(port), "--cap", sock, "--fps", "30"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    good, port = fake()
    first = one(port)
    time.sleep(2)
    for args, why in ((None, "ENDED"), (("--no-answer",), "ENDED refused"), ((), "ENDED closed")):
        f, port = fake(*args) if args is not None else (None, 1)
        z = one(port)
        time.sleep(2)
        if args == (): f.kill()
        try: out = z.communicate(timeout=20)[0]
        except subprocess.TimeoutExpired: z.kill(); out = "never ended"
        if f: f.kill()
        check(why in out, "a TV beside another viewer: %r wanted, %r" % (why, out))
        check(first.poll() is None and cap.poll() is None, "%s: the other viewer and the capture go on" % why)
    # counted after the last of them, and again two seconds later: what came before does not hide one that stands still
    good.send_signal(signal.SIGUSR1)
    time.sleep(2)
    good.send_signal(signal.SIGUSR1)
    time.sleep(0.3)
    first.terminate()
    out = first.communicate(timeout=5)[0]
    log = heard(good)
    s = numbers(log)
    now = [dict(kv.split("=") for kv in l.split()[1:]) for l in log.splitlines() if l.startswith("NOW ")]
    more = {k: int(now[1][k]) - int(now[0][k]) for k in ("picture", "sound")} if len(now) == 2 else {}
    check(more.get("sound", 0) >= 50 and more.get("picture", 0) >= 1, "the other viewer's picture and sound still come after the last one: %r" % more)
    if os.environ.get("ZYCAST_CHECK_SAY"): print("beside: in two seconds after the last fault", more, s)
    check(out.strip().endswith("ENDED stopped") and int(s.get("sound", 0)) >= 300 and int(s.get("picture", 0)) >= 6 and s.get("chain") == "ok",
          "the other viewer had its picture and sound all the while: %r %s" % (out, s))
    cap.terminate(); cap.wait(timeout=5)

def heard(p):
    p.terminate()
    return p.communicate(timeout=5)[0]

def numbers(log):
    """The receiver's STREAM line as a dict, empty when it said none"""
    return dict(kv.split("=") for kv in ([l for l in log.splitlines() if l.startswith("STREAM")] or ["STREAM"])[-1].split()[1:])

def adaptive():
    # Video receipts stall, while the TV keeps reading and acknowledging
    # audio. The original capture, dimensions and encoder survive both changes.
    f, port = fake("--hold-video", "2.4")
    trace = []
    out = run(port, 7, trace=trace)
    try:
        s = numbers(f.communicate(timeout=5)[0])
    except subprocess.TimeoutExpired:
        f.kill(); f.communicate()
        check(False, "the measured session did not end")
        return
    rates = [l for l in trace if l.startswith("zycast: picture rate ")]
    check(rates == ["zycast: picture rate 15 fps", "zycast: picture rate 30 fps"],
          "the video rate follows sustained backlog and recovery: %r" % rates)
    check(int(s.get("paced", 0)) >= 30, "the TV received the slower cadence: %r" % s)
    check("WATCHING 640 480" in out and s.get("first") == "h264" and s.get("chain") == "ok",
          "the same stream from first picture to recovery: %r %r" % (out, s))
    check(int(s.get("sound", 0)) >= 250 and int(s.get("picture", 0)) >= 90 and s.get("whole") == "1",
          "sound goes on at its own rate and the encoder never restarts: %r" % s)


def main():
    if not os.access(BIN, os.X_OK):
        print("zycast-check.py: skipped (no build-native/zycast)")
        return 0
    adaptive()
    # a whole session, with every 40th picture packet that is needed lost once, and one PLI
    f, port = fake("--lose", "40", "--pli-at", "30")
    state = os.path.join(scratch.folder("zycast-check-"), "state")
    out = run(port, 4, "--state", state)
    time.sleep(0.3)
    log = heard(f)
    text = open(state).read() if os.path.exists(state) else ""
    check("state ended\n" in text and "why stopped\n" in text and "slow 0\n" in text and "sound 0\n" in text and "\nbeat " in text and text.startswith("pid "), "the state's file after the end: %r" % text)
    check("CONNECTED" in out and "WATCHING" in out and out.strip().endswith("ENDED stopped"), "the sender's lines: %r" % out)
    for word in ("CONNECT sender-0 receiver-0", "receiver LAUNCH", "CONNECT sender-0 web-1", "cast.webrtc OFFER sender-0 web-1", "receiver STOP"):
        check(word in log, "the receiver heard %s" % word)
    s = numbers(log)
    check(int(s.get("picture", 0)) >= 30, "pictures came: %s" % s)
    check(int(s.get("sound", 0)) >= 50, "sound came: %s" % s)
    check(int(s.get("lost", 0)) >= 1 and int(s.get("again", 0)) >= 1 and s.get("late") == "0", "each lost packet was sent again: %s" % s)
    check(int(s.get("whole", 0)) >= 2, "a whole picture came on the receiver's word: %s" % s)
    check(s.get("chain") == "ok", "each frame is made from the one before it")
    check(s.get("first") == "h264", "the first picture opens as H.264 with the OFFER's key: %s" % s)
    # the row on lost packets against itself: a sender that is not told of them sends none again, and it must see that
    f, port = fake("--lose", "40", "--name-none")
    run(port, 3)
    time.sleep(0.3)
    s = numbers(heard(f))
    check(int(s.get("lost", 0)) >= 1 and int(s.get("late", 0)) >= 1, "a packet that is never sent again is seen: %s" % s)
    # a receiver that talks without end: pictures still go, and SIGTERM still ends it
    f, port = fake("--flood")
    out = run(port, 3)
    time.sleep(0.3)
    log = heard(f)
    s = numbers(log)
    check("WATCHING" in out and out.strip().endswith("ENDED stopped"), "a receiver that floods the channel: the sender goes on until it is told to end: %r" % out)
    check(int(s.get("picture", 0)) >= 10, "and its pictures went all the while: %s" % s)
    # the state's file, for the handheld's speaker (src/speakerquiet.h)
    for args, more, sound in (((), (), "1"), (("--picture-only",), (), "0"), (("--sound-only",), ("--sound-only-ok",), "1")):
        f, port = fake(*args)
        seen = states(port, 5, *more)
        heard(f)
        what = " ".join(args) or "a TV that takes both"
        on = [s for s in seen if s["state"] == "watching"]
        sounds = "".join(s["sound"] for s in on)
        beats = [int(s["beat"]) for s in seen]
        check(on and sounds.lstrip("0") == sounds.replace("0", "") and sounds.endswith(sound), "%s: sound %s, and it does not flicker: %r" % (what, sound, sounds))
        check(all(s["sound"] == "0" for s in seen if s["state"] == "connecting"), "%s: no sound before the TV took it" % what)
        check(beats == sorted(beats) and beats and beats[-1] - beats[0] >= 3, "%s: the beat goes up each second: %r" % (what, beats))
    # the ways it ends
    for args, why in ((("--refuse", "0F5096E8"), "ENDED cannot"), (("--no-answer",), "ENDED refused"), (("--junk",), "ENDED closed"),
                      (("--sound-only",), "ENDED sound-only"), (("--takeover", "1.5"), "ENDED taken"),
                      (("--deaf",), "ENDED silent")):
        f, port = fake(*args)
        out = run(port, None)
        heard(f)
        check(out.strip().endswith(why), "%s: %r" % (" ".join(args), out))
    f, port = fake()
    z = subprocess.Popen([BIN, "--tv", "127.0.0.1", "--port", str(port), "--test"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    time.sleep(2); f.kill()
    try:
        out, _ = z.communicate(timeout=20)
        check(out.strip().endswith("ENDED closed"), "a receiver that goes away: %r" % out)
    except subprocess.TimeoutExpired:
        z.kill(); check(False, "zycast ends when the receiver goes away")
    # the launcher's end of the pipe is held here: while it is open the share goes on, and it ends when it is closed
    f, port = fake()
    ours, held = os.pipe()
    state = os.path.join(scratch.folder("zycast-check-"), "state")
    z = subprocess.Popen([BIN, "--tv", "127.0.0.1", "--port", str(port), "--test", "--state", state, "--launcher-fd", str(ours)],
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, pass_fds=(ours,))
    os.close(ours)
    time.sleep(2)
    check(z.poll() is None, "it goes on while the launcher lives")
    os.close(held)
    try:
        out, _ = z.communicate(timeout=3)
        check("WATCHING" in out and out.strip().endswith("ENDED launcher"), "the launcher is gone: %r" % out)
        check("why launcher\n" in open(state).read(), "and its state's file says so")
    except subprocess.TimeoutExpired:
        z.kill(); check(False, "zycast ends when the launcher is gone")
    heard(f)
    # told to end while a newer share has the state's file: its goodbye does not write over it
    f, port = fake()
    z = subprocess.Popen([BIN, "--tv", "127.0.0.1", "--port", str(port), "--test", "--state", state], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(2)
    newer = "pid 999999\nstate connecting\nwhy -\n"
    with open(state + ".new", "w") as s: s.write(newer)
    os.replace(state + ".new", state)
    z.send_signal(signal.SIGTERM)
    try: z.wait(timeout=5)
    except subprocess.TimeoutExpired: z.kill(); check(False, "zycast ends in time")
    check(open(state).read() == newer, "a newer share's state is left as it is")
    heard(f)
    # the share's sign. The source has a new picture twice a second and one that stands still each second;
    # the card is one picture, given once
    if os.access(CAPTURE, os.X_OK):
        words, s = signed(None)
        check("watching" in words and words[-1] == "watching", "no sign: the TV is watching all the same: %r" % words[-3:])
        check(s.get("picture") == "1" and int(s.get("sound", 0)) >= 50, "no sign: the TV has the card and silence, and no picture: %s" % s)
        beside()
        words, s = signed(3)
        check("watching" in words[:28], "it watches before the sign is up, which waits for that: %r" % words[:28])
        check(int(s.get("picture", 0)) >= 4, "with the sign its pictures go: %s" % s)
    else:
        check(False, "no build-native/zycap-fake")
    # Stop while the TV still starts its app, which it names two seconds later: zycast is gone at once, and the TV
    # is told to stop all the same. With a newer share's state in the file it is not: the session would be that one's
    for newer in (False, True):
        f, port = fake("--late", "2")
        state = os.path.join(scratch.folder("zycast-check-"), "state")
        z = subprocess.Popen([BIN, "--tv", "127.0.0.1", "--port", str(port), "--test", "--state", state], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1)
        t0 = time.monotonic()
        z.send_signal(signal.SIGTERM)
        try: z.wait(timeout=5)
        except subprocess.TimeoutExpired: z.kill()
        check(time.monotonic() - t0 < 1, "a TV that wakes: Stop is done at once, %.1f s" % (time.monotonic() - t0))
        check("why stopped\n" in open(state).read(), "and its state's file says so")
        if newer:
            with open(state + ".new", "w") as s: s.write("pid 999999\nstate connecting\nwhy -\n")
            os.replace(state + ".new", state)
        time.sleep(2.5)
        log = heard(f)
        check(("receiver STOP" in log) != newer, "%s: %r" % ("a newer share's session is left alone" if newer else "the TV is told to stop once it named its session", log[-300:]))
    # what the log says of a TV: each step, what it takes, how it ended. No address
    f, port = fake()
    z = subprocess.Popen([BIN, "--tv", "127.0.0.1", "--port", str(port), "--test"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    time.sleep(3)
    z.terminate()
    log = z.communicate(timeout=5)[0]
    heard(f)
    for words in ("zycast: connect: done in", "zycast: start its app: done in", "zycast: agree on the stream: done in",
                  "zycast: the TV takes picture=1 sound=1", "zycast: ended (stopped) at: play"):
        check(words in log, "the log says %r: %r" % (words, log))
    check("127.0.0.1" not in log and str(port) not in log and "fake-session" not in log, "and no address: %r" % log)
    # nobody listens at all
    out = run(1, None)
    check("ENDED" in out and "WATCHING" not in out, "no receiver: %r" % out)
    if fails:
        print("zycast-check.py: %d failed" % fails)
        return 1
    print("zycast-check.py: ok")
    return 0

sys.exit(main())

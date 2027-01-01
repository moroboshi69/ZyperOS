#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A Cast receiver that is none: the control channel of one, on the loopback,
for the Cast sender's checks and for work with no TV. It never touches a real
receiver and asks nothing of the network.

    zycast-fake.py [--port N] [--refuse APPID] [--silent] [--junk] [--lose N]
                   [--name-none] [--pli-at N] [--no-answer]
                   [--sound-only] [--picture-only] [--deaf] [--takeover S] [--flood]
                   [--late S]

TLS on 127.0.0.1 (a certificate of its own making, as a receiver has), and on
it the channel's messages (src/zycast/castmsg.h): it answers CONNECT with
nothing, PING with PONG, GET_STATUS and LAUNCH with a RECEIVER_STATUS that
has the app, a session and a transport ("web-1"), STOP with a status that has
none, and prints a line for each message it reads ("HEARD ns type from to").
To the mirroring's OFFER it says an ANSWER with a UDP port of its own, and is
then the stream's receiver too: it puts the packets together into frames,
says every 50 ms what it has and what it misses (a report, and the "CAST"
feedback with its checkpoint and lost packets), and at the end prints

    STREAM picture=N sound=M whole=K lost=D again=R late=L chain=ok|broken first=...

"lost" counts packets that it still needed and did not take, "again" those of
them that came once more, and "late" those that it named as missing in
LATE_WORDS messages, with a newer picture from the sender after each: a packet
lost just before the end, or a computer that stood still, is not late. It says
STREAM at SIGTERM too, whatever it was doing. At SIGUSR1 it says what came so
far, and goes on:

    NOW picture=N sound=M

"first" is the first picture's frame opened with the OFFER's key (openssl
enc): "h264" when it starts with a start code and the stream's parameters.
Another conversation's words it prints whole ("SAID ...").

  --refuse APPID   LAUNCH of that app gets LAUNCH_ERROR
  --silent         no PONG: a receiver that went away
  --junk           after CONNECT it sends frames no receiver sends: a length
                   of zero, one too long, a record cut short, random bytes
  --lose N         of the picture packets it still needs, the Nth is not taken
                   the first time it comes (and each N more): it is asked for
                   again. A packet that it has already, which a sender may
                   send again unasked, is not counted
  --name-none      it does not say which packets it misses: none comes again
  --pli-at N       after N pictures it asks once for a whole new one
  --no-answer      the OFFER gets an error
  --sound-only     the ANSWER takes the sound and not the picture (a speaker)
  --picture-only   the ANSWER takes the picture and not the sound
  --deaf           it says nothing about the stream: a receiver that froze
  --flood          from the OFFER on it says PING without a pause, for as
                   long as the channel takes it. The heartbeat's lines are
                   not printed then
  --late S         the app starts, and its session is named S seconds later:
                   a TV that was asleep
  --takeover S     S seconds after the OFFER its status names another app:
                   somebody started something else on the TV

"READY port" on stdout when it listens."""
import argparse, json, os, signal, socket, ssl, struct, subprocess, sys, threading, time

import scratch

# The sender may wait a round trip before it sends a packet again, which it
# holds to the 200 ms of the OFFER, and the packet has as long to come: 400 ms,
# at a message each 50 ms
LATE_WORDS = 8

def varint(n):
    out = b""
    while n >= 0x80:
        out += bytes([n & 0x7f | 0x80]); n >>= 7
    return out + bytes([n])

def field(num, data):
    return bytes([num << 3 | 2]) + varint(len(data)) + data

def frame(src, dst, ns, text):
    body = b"\x08\x00" + field(2, src.encode()) + field(3, dst.encode()) + field(4, ns.encode()) + b"\x28\x00" + field(6, text.encode())
    return struct.pack(">I", len(body)) + body

def read_record(b):
    at, out = 0, {}
    while at < len(b):
        key = b[at]; at += 1
        if key & 7 == 0:
            v = shift = 0
            while True:
                c = b[at]; at += 1; v |= (c & 0x7f) << shift; shift += 7
                if not c & 0x80: break
            out[key >> 3] = v
        elif key & 7 == 2:
            n = shift = 0
            while True:
                c = b[at]; at += 1; n |= (c & 0x7f) << shift; shift += 7
                if not c & 0x80: break
            out[key >> 3] = b[at:at + n]; at += n
        else:
            raise ValueError("a kind no message has")
    return out

def recv_all(c, n):
    d = b""
    while len(d) < n:
        part = c.recv(n - len(d))
        if not part: return None
        d += part
    return d

class Stream:
    """The stream's receiver: one UDP socket, the OFFER's streams by their numbers"""
    live = None              # the one that runs, for SIGUSR1
    def __init__(self, offer, lose, pli_at, sound_only=False, deaf=False, picture_only=False, name_none=False, hold_video=0):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("127.0.0.1", 0)); self.sock.settimeout(0.05)
        self.port = self.sock.getsockname()[1]
        self.lose, self.pli_at, self.stop = lose, pli_at, False
        self.by = {}
        self.deaf = deaf
        self.release_video = time.monotonic() + hold_video
        self.last_video_ts, self.paced = None, 0
        for st in offer["offer"]["supportedStreams"]:
            if sound_only and st["type"] == "video_source": continue
            if picture_only and st["type"] != "video_source": continue
            self.by[st["ssrc"]] = {"video": st["type"] == "video_source", "key": st["aesKey"], "mask": st["aesIvMask"], "mine": st["ssrc"] + 1,
                                   "frames": {}, "top": -1, "cp": -1, "sr": None, "seen": 0, "whole": 0, "chain": True}
        self.lost = self.again = self.late = self.needed = 0
        self.name_none = name_none
        self.pli_sent = False
        self.peer = None
        self.missing = {}        # a lost packet: in how many messages it was named
        self.top_said = -1
        Stream.live = self
        self.t = threading.Thread(target=self.run, daemon=True); self.t.start()

    def answer(self, seq):
        idx = [0 if not v["video"] else 1 for v in self.by.values()]
        return json.dumps({"type": "ANSWER", "seqNum": seq, "result": "ok", "answer": {"udpPort": self.port, "sendIndexes": idx, "ssrcs": [v["mine"] for v in self.by.values()]}})

    def take(self, d):
        if len(d) == 28 and d[1] == 200:
            st = self.by.get(struct.unpack(">I", d[4:8])[0])
            if st: st["sr"] = (struct.unpack(">I", d[10:14])[0], time.monotonic())
            return
        if len(d) < 19 or d[0] != 0x80: return
        st = self.by.get(struct.unpack(">I", d[8:12])[0])
        if not st: return
        key, low, piece, last, ref = bool(d[12] & 0x80), d[13], struct.unpack(">H", d[14:16])[0], struct.unpack(">H", d[16:18])[0], d[18]
        fid = low if st["top"] < 0 else st["top"] + ((low - st["top"] + 128) & 0xff) - 128
        if st["video"]:
            if fid <= st["cp"] or piece in st["frames"].get(fid, {"pieces": {}})["pieces"]: return
            self.needed += 1
            if (fid, piece) in self.missing:
                self.again += 1; del self.missing[(fid, piece)]
            elif self.lose and self.needed % self.lose == 0:
                self.missing[(fid, piece)] = 0; self.lost += 1
                return
        if fid <= st["cp"]: return
        f = st["frames"].setdefault(fid, {"last": last, "pieces": {}, "key": key})
        if piece not in f["pieces"]:
            f["pieces"][piece] = d[19:]
            if len(f["pieces"]) == last + 1:
                st["seen"] += 1; st["whole"] += key
                if st["video"]:
                    ts = struct.unpack(">I", d[4:8])[0]
                    # 15 fps at 90 kHz. Measure source timestamps, not test CPU time.
                    if self.last_video_ts is not None and 6000 <= (ts - self.last_video_ts) % 2**32 < 9000:
                        self.paced += 1
                    self.last_video_ts = ts
                if (ref != (fid & 0xff)) if key else (ref != ((fid - 1) & 0xff)): st["chain"] = False
                if fid == 0: st["first"] = b"".join(f["pieces"][i] for i in range(last + 1))
        st["top"] = max(st["top"], fid)
        while st["cp"] + 1 in st["frames"] and len(st["frames"][st["cp"] + 1]["pieces"]) == st["frames"][st["cp"] + 1]["last"] + 1:
            st["cp"] += 1
            if st["cp"] > 0: st["frames"].pop(st["cp"] - 1, None)

    def say(self):
        for ssrc, st in self.by.items():
            lsr = dlsr = 0
            if st["sr"]: lsr, dlsr = st["sr"][0], int((time.monotonic() - st["sr"][1]) * 65536)
            out = struct.pack(">BBHII", 0x81, 201, 7, st["mine"], ssrc) + struct.pack(">IIIII", 0, 0, 0, lsr, dlsr)
            losses = b""
            for fid in range(st["cp"] + 1, st["top"] + 1):
                f = st["frames"].get(fid)
                if f is None: losses += struct.pack(">BHB", fid & 0xff, 0xffff, 0); continue
                for piece in range(f["last"] + 1):
                    if piece not in f["pieces"]: losses += struct.pack(">BHB", fid & 0xff, piece, 0)
            losses = b"" if self.name_none else losses[:4 * 60]
            if st["video"] and st["top"] > self.top_said:
                self.top_said = st["top"]
                for k in self.missing:
                    if k[0] > st["top"]: continue
                    self.missing[k] += 1
                    self.late += self.missing[k] == LATE_WORDS
            # Hold only video checkpoints. Audio and RTCP timing remain live.
            cp = -1 if st["video"] and time.monotonic() < self.release_video else st["cp"]
            out += struct.pack(">BBHII", 0x8f, 206, 4 + len(losses) // 4, st["mine"], ssrc) + b"CAST" + struct.pack(">BBH", cp & 0xff, len(losses) // 4, 200) + losses
            if st["video"] and self.pli_at and not self.pli_sent and st["seen"] >= self.pli_at:
                self.pli_sent = True
                out += struct.pack(">BBHII", 0x81, 206, 2, st["mine"], ssrc)
            self.sock.sendto(out, self.peer)

    def run(self):
        said = time.monotonic()
        while not self.stop:
            try:
                d, who = self.sock.recvfrom(2048)
                self.peer = who
                self.take(d)
            except socket.timeout:
                pass
            if self.peer and not self.deaf and time.monotonic() - said >= 0.05:
                said = time.monotonic(); self.say()

    def now(self):
        seen = lambda video: sum(s["seen"] for s in self.by.values() if s["video"] == video)
        os.write(1, b"NOW picture=%d sound=%d\n" % (seen(True), seen(False)))     # not print: a signal can come inside one

    def end(self):
        self.stop = True; self.t.join(1)
        v = [s for s in self.by.values() if s["video"]]; a = [s for s in self.by.values() if not s["video"]]
        first = "none"
        if v and "first" in v[0]:
            iv = bytes(x ^ y for x, y in zip(bytes(16), bytes.fromhex(v[0]["mask"])))
            r = subprocess.run(["openssl", "enc", "-d", "-aes-128-ctr", "-K", v[0]["key"], "-iv", iv.hex()], input=v[0]["first"], capture_output=True)
            first = "h264" if r.stdout[:4] == b"\0\0\0\1" and r.stdout[4] & 0x1f == 7 else "not-h264"
        print("STREAM picture=%d sound=%d whole=%d lost=%d again=%d late=%d chain=%s first=%s paced=%d" % (
            v[0]["seen"] if v else 0, a[0]["seen"] if a else 0, v[0]["whole"] if v else 0, self.lost, self.again, self.late,
            "ok" if all(s["chain"] for s in self.by.values()) else "broken", first, self.paced), flush=True)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=0)
    ap.add_argument("--refuse", default="")
    ap.add_argument("--silent", action="store_true")
    ap.add_argument("--junk", action="store_true")
    ap.add_argument("--lose", type=int, default=0)
    ap.add_argument("--name-none", action="store_true")
    ap.add_argument("--pli-at", type=int, default=0)
    ap.add_argument("--hold-video", type=float, default=0)
    ap.add_argument("--no-answer", action="store_true")
    ap.add_argument("--sound-only", action="store_true")
    ap.add_argument("--picture-only", action="store_true")
    ap.add_argument("--deaf", action="store_true")
    ap.add_argument("--takeover", type=float, default=0)
    ap.add_argument("--flood", action="store_true")
    ap.add_argument("--late", type=float, default=0)
    a = ap.parse_args()
    # A way out like any other: the stream's line is said on it
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    signal.signal(signal.SIGUSR1, lambda *_: Stream.live and Stream.live.now())
    tmp = scratch.folder("zycast-fake-")
    key, crt = os.path.join(tmp, "k.pem"), os.path.join(tmp, "c.pem")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", crt, "-days", "2", "-subj", "/CN=fake receiver"],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(crt, key)
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("127.0.0.1", a.port)); s.listen(4)
    print("READY %d" % s.getsockname()[1], flush=True)
    while True:
        raw, _ = s.accept()
        try:
            c = ctx.wrap_socket(raw, server_side=True)
        except (ssl.SSLError, OSError) as e:
            print("NO-TLS %s" % e, flush=True); continue
        app = None
        stream = None
        def status(req):
            apps = [{"appId": app, "displayName": "Fake", "sessionId": "fake-session-1", "transportId": "web-1", "statusText": ""}] if app else []
            return json.dumps({"type": "RECEIVER_STATUS", "requestId": req, "status": {"applications": apps, "volume": {"level": 1.0, "muted": False}}})
        try:
            while True:
                head = recv_all(c, 4)
                if head is None: break
                n = struct.unpack(">I", head)[0]
                if n == 0 or n > 65536: print("BAD-LENGTH %d" % n, flush=True); break
                body = recv_all(c, n)
                if body is None: break
                m = read_record(body)
                src, dst, ns = m.get(2, b"").decode(), m.get(3, b"").decode(), m.get(4, b"").decode()
                text = m.get(6, b"").decode("utf-8", "replace")
                try: j = json.loads(text)
                except ValueError: j = {}
                kind = j.get("type", "?")
                if not (a.flood and ns.endswith("tp.heartbeat")): print("HEARD %s %s %s %s" % (ns, kind, src, dst), flush=True)
                if ns.endswith("tp.connection"):
                    if kind == "CONNECT" and a.junk:
                        c.sendall(frame(dst, src, ns, "x")[:9])
                        c.sendall(os.urandom(300)); c.sendall(struct.pack(">I", 0)); c.sendall(struct.pack(">I", 1 << 30))
                    if kind == "CLOSE" and dst == "receiver-0": break
                elif ns.endswith("tp.heartbeat"):
                    if kind == "PING" and not a.silent: c.sendall(frame(dst, src, ns, '{"type":"PONG"}'))
                elif ns.endswith("cast.receiver"):
                    req = j.get("requestId", 0)
                    if kind == "LAUNCH":
                        if j.get("appId") == a.refuse:
                            c.sendall(frame(dst, src, ns, json.dumps({"type": "LAUNCH_ERROR", "reason": "NOT_FOUND", "requestId": req}))); continue
                        app = j.get("appId")
                        if a.late:
                            def named(c=c, dst=dst, src=src, ns=ns, req=req):
                                try: c.sendall(frame(dst, src, ns, status(req)))
                                except (OSError, ValueError): pass
                            threading.Timer(a.late, named).start(); continue
                    if kind == "STOP":
                        app = None
                        if stream: stream.end(); stream = None
                    if kind in ("LAUNCH", "STOP", "GET_STATUS"): c.sendall(frame(dst, src, ns, status(req)))
                elif ns.endswith("cast.webrtc") and kind == "OFFER":
                    if a.no_answer:
                        c.sendall(frame(dst, src, ns, json.dumps({"type": "ANSWER", "seqNum": j.get("seqNum"), "result": "error", "error": {"code": 1, "description": "no"}})))
                    else:
                        stream = Stream(j, a.lose, a.pli_at, a.sound_only, a.deaf, a.picture_only, a.name_none, a.hold_video)
                        c.sendall(frame(dst, src, ns, stream.answer(j.get("seqNum"))))
                        if a.flood:
                            def flood(c=c):
                                ping = frame("receiver-0", "sender-0", "urn:x-cast:com.google.cast.tp.heartbeat", '{"type":"PING"}') * 200
                                try:
                                    while True: c.sendall(ping)
                                except (OSError, ValueError): pass
                            threading.Thread(target=flood, daemon=True).start()
                        if a.takeover:
                            def other(c=c):
                                nonlocal app
                                app = "CC1AD845"
                                try: c.sendall(frame("receiver-0", "*", "urn:x-cast:com.google.cast.receiver", status(0)))
                                except OSError: pass
                            threading.Timer(a.takeover, other).start()
                else:
                    print("SAID %s" % text, flush=True)
        except (OSError, ValueError, IndexError) as e:
            print("ENDED %s" % e, flush=True)
        finally:
            if stream: stream.end()
            try: c.close()
            except OSError: pass
            print("GONE", flush=True)
        if a.hold_video: return  # one measured session

main()

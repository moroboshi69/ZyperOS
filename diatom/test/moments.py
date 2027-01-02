#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A screenshot the game can be played from, end to end against the stub core
(rewindplay.py): SELECT+Y's picture has the game's state in it; RUN moment= is a
practice run from there, which changes nothing of the game's own but the slot
the player saves to; and a picture the core does not read is refused.

    python3 test/moments.py
"""
import os, struct, zlib

from rewindplay import NOW, Play, TMP, check, ended, older, read

SHOTS = f"shots={TMP}/m/shots/Game\thotkeys=shot:y"
OF = "clipof=GB/Game.gb"
def pics(): return sorted(f"{TMP}/m/shots/{f}" for f in os.listdir(f"{TMP}/m/shots") if f.endswith(".png"))
def chunks(path):
    b, at, out = open(path, "rb").read(), 8, {}
    while at < len(b):
        n, kind = struct.unpack(">I4s", b[at:at + 8])
        out[kind.decode()] = b[at + 8:at + 8 + n]
        check("each chunk is whole", zlib.crc32(b[at + 4:at + 8 + n]) == struct.unpack(">I", b[at + 8 + n:at + 12 + n])[0], kind)
        at += 12 + n
    return out

older("m")
os.makedirs(f"{TMP}/m/shots", exist_ok=True)
p = Play("m", 900, "296:select;300:select+y;304:;", f"{SHOTS}\t{OF}", save=f"850:{NOW}")
got = pics()
check("SELECT+Y saves one picture", len(got) == 1, (got, p.said[-300:], p.text[-400:]))
if len(got) != 1: ended("moments")
PIC, c = got[0], chunks(got[0])
said = dict(l.split("=", 1) for l in c.get("zyMt", b"").decode().splitlines())
check("with the game's state and what it is of", "zySt" in c and said.get("rom") == "GB/Game.gb" and said.get("core") and said.get("file"), (list(c), said))
at = p.ran[-1]
check("the game was left later, with its save", at >= 890 and p.battery == [NOW] and p.state, (at, p.battery))

MINE = {f: read(f"{TMP}/m/{f}") for f in ("game.srm", "game.auto.state", "game.auto.rew")}
def untouched(): return all(read(f"{TMP}/m/{f}") == b for f, b in MINE.items())
def from_picture(pic, *then, script="", words=""):
    """A practice run from it, in a folder of its own for its saves"""
    os.makedirs(f"{TMP}/m/nobody", exist_ok=True)
    return Play("m", -1, script, f"{SHOTS}\t{OF}\tmoment={pic}\tsaves={TMP}/m/nobody\texit_state=\t{words}", then=then)
says = lambda what: lambda p, ran, out: what in p.heard

# From the picture: its frame, and nothing of the game's own is changed
p = from_picture(PIC, (lambda p, ran, out: len(ran) > 120, b"STOP\n"), (says(b"EXIT"), b""))
start = next((b for a, b in zip(p.ran, p.ran[1:]) if b < a or b > a + 50), None)
check("the game starts at the picture's frame", "clip_refused" not in p.said and start is not None and 298 <= start <= 306, (start, p.ran[:8], p.said[-300:], p.text[-500:]))
check("and the player's own save and place are as they were", untouched())

# MENU is the practice run's menu; a save from there goes into the slot asked for, and is a save like any
SLOT = f"{TMP}/m/game.1.state"
p = from_picture(PIC, (says(b"PAUSED\tfor=played"), f"SAVE\tpath={SLOT}\nRESUME\n".encode()), (says(b"SAVED"), b"STOP\n"), (says(b"EXIT"), b""), script="100:menu;104:;")
check("MENU asks for the practice run's menu", "PAUSED\tfor=played" in p.said, p.said[-300:])
check("Save puts it in the slot, and nowhere else", os.path.exists(SLOT) and untouched(), p.said[-300:])
p = Play("m", -1, "", f"resume={SLOT}", then=[(lambda p, ran, out: len(ran) > 60, b"STOP\n")])
check("and the game goes on from that save", p.ran and 380 <= p.ran[0] <= 420, (p.ran[:4], p.text[-300:]))

# A screenshot in a practice run is a picture alone: the run is nobody's
was = pics()
p = from_picture(PIC, (says(b"SHOT\tpath="), b"STOP\n"), (says(b"EXIT"), b""), script="100:select;104:select+y;108:;")
new = [f for f in pics() if f not in was]
check("a screenshot in it is a picture alone", len(new) == 1 and "zySt" not in chunks(new[0]), (new, p.said[-300:]))

# Refused, and said why; nothing runs on
def refused(what, pic, why, **env):
    os.environ.update(env)
    a = from_picture(pic, (says(b"clip_refused"), b"STOP\n"), (says(b"EXIT"), b""))
    for k in env: del os.environ[k]
    check(f"{what}: refused", f"why={why}" in a.said, (a.ran[:5], a.said[-300:], a.text[-400:]))
MINE = {f: read(f"{TMP}/m/{f}") for f in MINE}
cut = f"{TMP}/m/cut.png"
b = open(PIC, "rb").read()
open(cut, "wb").write(b[:len(b) // 2])
refused("a picture cut short", cut, "broken")
refused("a picture that is gone", f"{TMP}/m/none.png", "broken")
refused("one of another version of the core", PIC, "version", STUBCORE_VERSION="2")
check("and the game's own is as it was after all of them", untouched())

# Of a game that says nothing of itself: a picture alone
was = pics()
p = Play("m", -1, "296:select;300:select+y;304:;", SHOTS, then=[(says(b"SHOT\tpath="), b"STOP\n")])
new = [f for f in pics() if f not in was]
check("without a name for the game, the picture is a picture", len(new) == 1 and "zySt" not in chunks(new[0]), new)
ended("moments")

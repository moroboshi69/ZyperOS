"""A clip, end to end against the stub core (rewindplay.py): X in a rewind
saves one, and it is shown frame for frame as it was played, stood at, looped,
trimmed, made a video of and played on from; the game's own save, state and
tape are as they were after all of it.

    python3 test/clips.py
"""
import glob, os, re, shutil, struct, subprocess, zlib

from rewindplay import NOW, OLD, ROOT, STUB, Play, TMP, check, ended, older

H = "select+l2"
def chunks(path):
    b, at, out = open(path, "rb").read(), 8, {}
    check(f"{os.path.basename(path)[-24:]} is a PNG", b[:8] == b"\x89PNG\r\n\x1a\n", b[:8])
    while at < len(b):
        n, kind = struct.unpack(">I4s", b[at:at + 8])
        body = b[at + 8:at + 8 + n]
        if zlib.crc32(kind + body) != struct.unpack(">I", b[at + 8 + n:at + 12 + n])[0]: check("each chunk is whole", False, kind)
        out[kind.decode()] = body
        at += 12 + n
    return out
def lines(c): return dict(l.split("=", 1) for l in c["zyMt"].decode().splitlines())
def files(folder, kind): return sorted(glob.glob(f"{TMP}/{folder}/shots/*.{kind}"))
def own(folder): return {e: open(f"{TMP}/{folder}/game.{e}", "rb").read() for e in ("srm", "auto.state", "auto.rew") if os.path.exists(f"{TMP}/{folder}/game.{e}")}

SHOTS = f"shots={TMP}/a/shots/Game"
older("a")
p = Play("a", 900, f"700:select;703:{H};715:{H}+x;718:{H};730:;", f"{SHOTS}\tclipof=GB/Game = 1.gb", save="850:77")
got = files("a", "clip")
check("X in a rewind saves one clip, and says so", len(got) == 1 and f"CLIP\tpath={got[0]}" in p.said, (got, p.said[-400:]))
check("and no video", not files("a", "mp4") and not files("a", "png"), os.listdir(f"{TMP}/a/shots"))
if len(got) != 1: ended("clips")
CLIP, c = got[0], chunks(got[0])
said = lines(c)
frames, end = int(said["frames"]), None
check("it says what it is of", said["rom"] == "GB/Game = 1.gb" and said["v"] == "1" and said["core"] and said["fps"], said)
check("up to where the rewind began, all there was", 690 <= frames <= 706, said)
MINE = own("a")
played = p.ran

def show(script, frames, words="", then=(), **k):
    return Play("a", frames, script, f"{SHOTS}\t{words}", clip=CLIP, then=then, most=12, **k)
def says(what): return lambda p, ran, out: what in p.heard

# Shown from its start to its end, once; then it stands
p = show("", -1, then=[(lambda p, ran, out: len(ran) >= frames, b"PAUSE\n"), (says(b"PAUSED"), b"STOP\n")])
check("it is shown from the first frame to the last", "clip_refused" not in p.said and p.given[-frames:] is not None and len(p.ran) >= frames, (len(p.ran), p.said[-300:], p.text[-500:]))
run = p.ran[-frames - 3:]
check("every one of them, in their order", [f for f in range(1, frames)] == sorted(set(p.ran) & set(range(1, frames))), run[:20])
check("nothing of the game's own is touched", own("a") == MINE and p.battery == [NOW], p.battery)

# B is back, L1 and R1 the ones beside it, where there is one
p = show("20:b;24:;", -1, then=[(says(b"EXIT"), b"")])
check("B ends it, and says back", "CLIP\tgo=back" in p.said and "EXIT" in p.said, p.said[-300:])
p = show("20:r1;24:;40:l1;44:;", -1, "clipnav=1", then=[(says(b"EXIT"), b"")])
check("R1 with none after it is nothing, and L1 is the one before", "go=prev" in p.said and "go=next" not in p.said, p.said[-300:])

# Some seconds in, L1 is the clip's own start, as a film's is; there again, the one before
p = show("240:l1;244:;300:l1;304:;", -1, "clipnav=1", then=[(says(b"EXIT"), b"")])
check("L1 after some seconds is the clip's start, and there it is the one before", p.said.count("go=prev") == 1 and p.ran.count(5) >= 2 and len(p.ran) >= 295, (len(p.ran), p.said[-300:]))

# Paced as the game is: its sound all heard, also after a rewind, whose sound
# is not heard again; and a game too slow for the power it began with gets more
p = show("200:l2;320:;", -1, then=[(lambda p, ran, out: len(ran) >= frames + 100, b"STOP\n")])
check("none of its sound is refused, a rewind in it", "audio dropped 0 frame" in p.text, [l for l in p.text.splitlines() if "dropped" in l])
os.environ["STUBCORE_FRAME_US"] = "18000"
p = show("", -1, "power=medium", then=[(lambda p, ran, out: len(ran) >= 400, b"STOP\n")])
del os.environ["STUBCORE_FRAME_US"]
check("a clip that is late gets more power", "power up to full after a late frame" in p.text, p.text[-500:])

# A film's controls, from the launcher's parts: up as the clip starts, off some
# seconds after the last key, there again at the next, and none with VHS Effect
# on, whose controls are in the picture. No game has them, nor asks for any
PARTS, UP = f"{TMP}/a/parts.dtcf", "desktop: a clip's controls "
subprocess.run([f"{ROOT}/build/desktop/clipfoot-test", "--sample", PARTS, "1024", "768"], check=True)
over = lambda p: re.findall(re.escape(UP) + r"(\w+)", p.text)
p = show("300:a;304:;", -1, f"clipvhs=0\tclipfoot={PARTS}", then=[(lambda p, ran, out: open(out).read().count(UP) == 3, b"STOP\n"), (says(b"EXIT"), b"")])
check("a film's controls are up, go, and are back at a key", over(p)[:3] == ["on", "off", "on"], (over(p), p.text[-500:]))
p = show("", -1, f"clipvhs=1\tclipfoot={PARTS}", then=[(lambda p, ran, out: len(ran) >= 250, b"STOP\n"), (says(b"EXIT"), b"")])
check("none of them with VHS Effect on", not over(p), over(p))
p = Play("foot", 400, f"100:select;103:{H};200:;", f"{SHOTS}\tclipfoot={PARTS}")
check("and none over a game", not over(p), over(p))
src = {f: open(f).read() for f in glob.glob(f"{ROOT}/src/*.c")}
check("nor can it have: only a clip's loop has them", [os.path.basename(f) for f, s in src.items() if "diatom_port_controls(" in s] == ["clipfoot.c"], list(src)[:3])

# The menu, and what it asks for
def menu(first, *rest, script="100:x;104:;", frames=-1, words="", **k):
    """X pressed; `first` said to it, then each of `rest`, (when, line)"""
    return show(script, frames, words, then=[(says(b"PAUSED\tfor=clip"), first + b"RESUME\n"), *rest], **k)
was = len(files("a", "png"))
p = menu(b"SETCLIP\tdo=frame\n", (says(b"key=shot\tpath="), b"STOP\n"), (says(b"EXIT"), b""))
new = files("a", "png")
check("Save Frame to Screenshots is a screenshot", len(new) == was + 1 and "zyRw" not in chunks(new[-1]), (new, p.said[-300:]))
check("and the menu had the clip's picture", "PREVIEW" in p.said, p.said[-300:])

# MENU is Help, which is the launcher's
p = show("100:menu;104:;200:b;204:;", -1, then=[(says(b"PAUSED\tfor=help"), b"RESUME\n"), (says(b"EXIT"), b"")])
check("MENU asks for Help, and the clip goes on", "PAUSED\tfor=help" in p.said and "for=clip" not in p.said and "go=back" in p.said, p.said[-300:])

# Loop and Trim. It opens on a clip that stands: Up is the start, Down the end,
# X saves the part. The start is the frame itself, not the kept state before it:
# three frames on, the clip is three frames shorter
saved = lambda p, ran, out: p.heard.count(b"CLIP\tpath=") == 1
def trim(script):
    before = files("a", "clip")
    p = menu(b"SETCLIP\tdo=cut\n", (saved, b"STOP\n"), (says(b"EXIT"), b""), script=script)
    return p, [f for f in files("a", "clip") if f not in before]
p, new = trim("100:x;104:;140:up;144:;150:r2;200:;210:down;214:;220:x;224:;")
check("Save New Clip saves another clip, and leaves the one it is of", len(new) == 1 and os.path.exists(CLIP), (new, p.said[-300:], p.text[-600:]))
q, more = trim("100:x;104:;120:right;123:;126:right;129:;132:right;135:;140:up;144:;150:left;153:;156:left;159:;162:left;165:;168:r2;218:;230:down;234:;240:x;244:;")
check("and so does one from three frames on", len(more) == 1, (more, q.text[-600:]))
if new and more:
    t, u = lines(chunks(new[0])), lines(chunks(more[0]))
    check("of the part, of the same game", 60 <= int(t["frames"]) < frames and t["rom"] == said["rom"], t)
    check("from the very frame", int(t["frames"]) - int(u["frames"]) == 3, (t, u))
    for f in (new[0], more[0]):
        q = Play("a", -1, "", SHOTS, clip=f, most=12, then=[(lambda p, ran, out: len(ran) >= 60, b"STOP\n"), (says(b"EXIT"), b"")])
        check("and it is one that is shown", "clip_refused" not in q.said and "shown from 0.0 s" in q.text, (q.said[-300:], q.text[-300:]))
# Two in one second: the second has a name of its own, and the first stays
before = files("a", "clip")
p = menu(b"SETCLIP\tdo=cut\n", (lambda p, ran, out: p.heard.count(b"CLIP\tpath=") == 2, b"STOP\n"), (says(b"EXIT"), b""),
         script="100:x;104:;120:down;124:;130:r2;160:;164:down;168:;172:x;176:;200:r1;203:;206:down;210:;214:x;218:;")
check("two saved one after the other are two files", len(files("a", "clip")) == len(before) + 2 and set(before) <= set(files("a", "clip")), (files("a", "clip"), p.said[-400:]))
was = len(files("a", "clip"))
p = menu(b"SETCLIP\tdo=cut\n", (says(b"EXIT"), b""), script="100:x;104:;140:up;144:;150:down;154:;160:x;164:;170:b;174:;190:b;194:;")
check("an end at the start is none, and X then saves from the start to the clip's end", len(files("a", "clip")) == was + 1 and "go=back" in p.said, (files("a", "clip"), p.said[-300:]))
p = menu(b"SETCLIP\tdo=cut\n", (says(b"EXIT"), b""), script="100:x;104:;140:x;144:;160:b;164:;180:b;184:;")
check("all of it is the clip there is: nothing to save", len(files("a", "clip")) == was + 1 and "go=back" in p.said, p.said[-300:])

# A loop of all of it, and of a part; B stops it, and B again is back
p = menu(b"SETCLIP\tdo=cut\n", (lambda p, ran, out: len(ran) > 2 * frames, b"STOP\n"), (says(b"EXIT"), b""), script="100:x;104:;120:a;124:;")
check("Loop Whole Clip goes round", len(p.ran) > 2 * frames, len(p.ran))
p = menu(b"SETCLIP\tdo=cut\n", (lambda p, ran, out: len(ran) > 900, b"STOP\n"), (says(b"EXIT"), b""),
         script="100:x;104:;120:up;124:;130:r1;133:;136:r1;139:;142:r1;145:;150:down;154:;160:a;164:;")
part = p.ran[-400:]
# From the kept state before its start, which is run unseen each time round
check("a part goes round, and nothing past it is run", max(part) - min(part) <= 3 * 60 + 60 and part.count(part[0]) >= 2, (min(part), max(part)))
p = menu(b"SETCLIP\tdo=cut\n", (says(b"EXIT"), b""), script="100:x;104:;120:a;124:;200:b;204:;240:b;244:;")
check("B stops the loop, and B again is back", p.said.count("go=back") == 1, p.said[-300:])

# Played on from: the game takes the pad, and saves to a folder of its own
p = menu(b"SETCLIP\tdo=here\n", (lambda p, ran, out: max(ran or [0]) > frames + 200, b"STOP\n"), (says(b"EXIT"), b""), save="800:99")
check("Play from Here goes on past its end", max(p.ran) > frames + 150, max(p.ran))
check("and none of that is the game's", own("a") == MINE and p.battery == [NOW], p.battery)

# MENU there is a menu of its own, and the clip again when that is asked for.
# The state its Save asks for is written, and is all of the run that is kept
kept = f"{TMP}/a/game.3.state"
twice = lambda p, ran, out: p.heard.count(b"PAUSED\tfor=played") == 2
p = menu(b"SETCLIP\tdo=here\n", (says(b"PAUSED\tfor=played"), f"SAVE\tpath={kept}\tpreview={kept[:-6]}.bmp\nRESUME\n".encode()),
         (twice, b"SETCLIP\tdo=back\nRESUME\n"), (says(b"CLIP\tgo=back"), b""), (says(b"EXIT"), b""),
         script="100:x;104:;300:menu;304:;500:menu;504:;620:b;624:;")
check("MENU in it asks for its own menu", p.said.count("PAUSED\tfor=played") == 2, p.said[-400:])
check("its Save writes the slot", "SAVED\tpath=" in p.said and os.path.getsize(kept) > 0, p.said[-400:])
for f in glob.glob(f"{TMP}/a/game.3.*"): os.unlink(f)
check("the clip is back, and B leaves it", "CLIP\tgo=back" in p.said, p.said[-300:])
check("the resume point and the save are the game's still", own("a") == MINE)

# A video of it, only when asked for
enc = f"{ROOT}/build/desktop/fakerec"
if os.path.exists(enc):
    p = menu(b"SETCLIP\tdo=video\n", (says(b".mp4"), b"STOP\n"), (says(b"EXIT"), b""), words=f"clipenc={enc}")
    check("Export as Video makes one, and the clip stays", len(files("a", "mp4")) == 1 and os.path.exists(CLIP), (p.said[-300:], p.text[-900:]))

    # One of several, asked for before it is shown
    n = len(files("a", "mp4"))
    p = show("", -1, f"clipenc={enc}\tclipeach=3/12", then=[(says(b"EXIT"), b"")])
    check("one of several is made a video of, and the next asked for", len(files("a", "mp4")) == n + 1 and "CLIP\tgo=next" in p.said, p.said[-300:])
    p = show("4:b;400:;", -1, f"clipenc={enc}\tclipeach=3/12", then=[(says(b"EXIT"), b"")])
    check("B ends them all, and leaves no video", len(files("a", "mp4")) == n + 1 and "CLIP\tgo=back" in p.said, p.said[-300:])
p = show("", -1, "clipenc=/nowhere\tclipeach=1/1", then=[(says(b"EXIT"), b"")])
check("and one that cannot be made says so", "CLIP\tgo=failed" in p.said, p.said[-300:])

# Not to be shown: another core's, one that is spoilt, and with no folder for its saves
p = Play("a", -1, "", SHOTS, clip=CLIP, own="Handy", most=12, then=[(says(b"clip_refused"), b"")])
check("a clip another core made says so", "why=version" in p.said or "why=saves" in p.said, p.said[-300:])
bad = f"{TMP}/a/spoilt.clip"
open(bad, "wb").write(open(CLIP, "rb").read()[:-3000])
p = Play("a", -1, "", SHOTS, clip=bad, most=12, then=[(says(b"clip_refused"), b"")])
check("and one cut short", "why=broken" in p.said, p.said[-300:])
check("the game's own save, state and tape are as they were", own("a") == MINE)

# A core whose clips do not play as the game was played, or that nobody
# measured, has none: its file's sum says which it is (src/clipcores.h), as the
# card's index has it. The stub has each name below, and the sum beside it
rows = re.findall(r'\{ "(\w+)", +"([0-9a-f]{64})", (true|false) +\}', open(f"{ROOT}/src/clipcores.h").read())
plays, not_so = (next((r for r in rows if r[2] == k), ("none", "", k)) for k in ("true", "false"))
check("there are cores of both kinds", plays[1] and not_so[1], rows)
for name, sum_, want, what in ((plays[0], plays[1], 1, "a core that was measured has clips"), (not_so[0], not_so[1], 0, "one that plays them otherwise has none, and says so"),
                               (plays[0], "0" * 64, 0, "nor has another build of the first"), ("added", None, 0, "nor one that was added by hand")):
    z = f"{TMP}/b{want}{sum_ and sum_[:4]}/ZyperOS"
    os.makedirs(f"{z}/cores", exist_ok=True)
    so = shutil.copy(STUB, f"{z}/cores/{name}_libretro.so")
    with open(f"{z}/.files", "w") as f:
        f.write(f"{'1' * 64} 456 res/web/index.html\n" + (f"{sum_} {os.path.getsize(so)} cores/{name}_libretro.so\n" if sum_ else ""))
    folder = os.path.relpath(os.path.dirname(z), TMP)
    p = Play(folder, 400, f"200:select;203:{H};215:{H}+x;218:{H};230:;", f"shots={TMP}/{folder}/shots/Game\tclipof=GB/game.gb", core=so)
    got = files(folder, "clip")
    check(what, len(got) == want and ("no clip: this core" in p.text) == (not want) and (f"CLIP\tpath=" in p.said) == bool(want), (name, got, p.text[-400:]))

# The game resumed after all that, as if nothing had been
p = Play("a", 60, words=f"resume={TMP}/a/game.auto.state")
check("the game goes on from where it was", min(p.ran[5:] or [0]) >= played[-1] - 5 and p.battery == [NOW], (p.ran[:8], played[-1], p.battery))

ended("clips")

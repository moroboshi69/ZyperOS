"""Where a rewind stops, end to end against the stub core (rewindplay.py):

  - with a Link Cable in (the core's gambatte_gb_link_mode, which the launcher
    sets however two games are linked) nothing goes back or slows down, from
    the first turn of the link to its last, and no tape of it is kept
  - Last Time On... with nobody there: Auto Off counts, a press that answers
    its line skips nothing, and played through it waits 30 seconds and is then
    the game's menu
  - the practice mark: Undo Load's state is on the card before the game goes
    back to it, a game that saved since stays, and a mark is gone with the
    tape it was on

Needs build/desktop and SKIPS without it, as rewindsaves.py does.

    python3 test/rewindlimits.py
"""
import os

from rewindplay import NOW, OLD, Play, RESUME, TMP, check, ended, fresh, last, older, read

H = "select+l2"
on = lambda p: [l.split("slow motion ")[1] for l in p.text.splitlines() if "slow motion " in l and "Link" not in l]
def goes_on(p):
    """The frame the game went on from the last time it was anywhere else"""
    n = len(p.ran) - 1
    while n > 0 and p.ran[n - 1] == p.ran[n] - 1: n -= 1
    return p.ran[n] if p.ran else -1
def straight(ran): return ran == list(range(ran[0], ran[0] + len(ran))) if ran else False

# ---- a Link Cable
def mode(v): return f"SETOPT\tkey=gambatte_gb_link_mode\tvalue={v}\n".encode()
def ran_on(n): return lambda s, r, o: len(r) > n
# held by the chord, held by L2 alone, and tapped
KEYS = f"400:select;403:{H};523:;600:l2;690:;760:select;763:{H};769:;"
for v in ("Network Server", "Network Client"):
    name = v.split()[1].lower()
    p = Play(name, 900, KEYS, "alone=l2", link=True, then=((ran_on(200), mode(v)),))
    check(f"linked ({v}), a held Rewind, L2 alone and a tap leave the game as it is",
          "OPTSET" in p.said and straight(p.ran) and not p.given and "rewind held" not in p.text and not on(p),
          (p.said[-200:], p.given[:4], on(p), p.text[-500:]))
    check("and each time the screen says why", p.text.count("with a Link Cable in") == 3, p.text[-500:])
    check("left so, no tape is beside its state", p.state and p.rew is None, (bool(p.state), bool(p.rew)))
p = Play("slowlink", 700, f"200:select;203:{H};209:;", link=True, then=((ran_on(320), mode("Network Server")),))
check("slow motion that was on ends as the link begins", on(p) == ["0.5x", "off"], (on(p), p.text[-500:]))
p = Play("unlink", 1300, f"900:select;903:{H};1023:;", link=True,
         then=((ran_on(200), mode("Network Client")), (ran_on(700), mode("Not Connected"))))
check("the cable out, a rewind goes back again, and never to a moment of the link",
      "landed in" in p.text and p.given and int(p.given[-1]) >= 690, (p.given[-3:], p.text[-500:]))

# ---- Last Time On... with nobody there
a = fresh("shown")
tape = {f: read(f"{TMP}/shown/{f}") for f in ("game.srm", "game.auto.state", "game.auto.rew", "game.gb")}
def again(folder):
    os.makedirs(f"{TMP}/{folder}", exist_ok=True)
    when = os.stat(f"{TMP}/shown/game.auto.state").st_mtime
    for f, b in tape.items():
        open(f"{TMP}/{folder}/{f}", "wb").write(b)
        os.utime(f"{TMP}/{folder}/{f}", (when, when))
    return RESUME(folder)
said = lambda w: lambda s, r, o: w in s.heard
p = Play("away", 0, words=again("away"), then=((lambda s, r, o: r, b"SETIDLE\tms=3000\twarn=1000\n"), (said(b"IDLE"), b"")))
check("nobody there: Auto Off warns and counts to its end", "ALONE" in p.said and "\nIDLE" in p.said, p.said[-300:])
SKIP = "150:a;156:"
p = Play("skip", 0, SKIP, again("skip"), then=((lambda s, r, o: "last time on: skipped" in open(o).read(), b""),))
skipped = len(p.given)
p = Play("line", 0, SKIP + ";200:a;206:", again("line"),
         then=((lambda s, r, o: r, b"SETIDLE\tms=60000\twarn=58000\n"), (lambda s, r, o: "last time on: skipped" in open(o).read(), b"")))
check("a press that answers Auto Off's line skips nothing, the next one does", "ALONE" in p.said and len(p.given) > skipped + 2,
      (skipped, len(p.given), p.said[-200:]))
p = Play("waits", 0, words=again("waits"), then=((said(b"PAUSED"), b"RESUME\n"), (lambda s, r, o: r and r[-1] > last(a) + 200, b"")))
check("played through, and nobody comes: the game's menu", "nobody there for 30 s" in p.text and "PAUSED" in p.said, (p.said[-300:], p.text[-400:]))
check("and from there the game goes on where it was left", last(p) > last(a) + 200 and p.battery == [NOW], (last(a), last(p), p.battery))

# ---- the practice mark
MARK = f"300:select;303:{H};310:{H}+a;313:{H};320:;"
BACK = f"500:select;503:{H};510:{H}+b;513:;"
def at_mark(s, r, o): return "back at the mark" in open(o).read()
older("mark")
p = Play("mark", 0, MARK + BACK, then=((at_mark, f"LOAD\tpath={TMP}/mark/game.undo.state\n".encode()), (said(b"LOADED"), b""), (ran_on(700), b"")))
top = max(p.ran[:next((i for i in range(1, len(p.ran)) if p.ran[i] < p.ran[i - 1] - 100), len(p.ran))], default=-1)
check("B goes back to the mark, and Undo Load's state is on the card", "back at the mark" in p.text and read(f"{TMP}/mark/game.undo.state") and
      "SAVED" in p.said, (p.said[-300:], p.text[-400:]))
check("which is the game as it was before", "LOADED" in p.said and any(p.ran[i + 1] == top + 1 and p.ran[i] < top - 50 for i in range(len(p.ran) - 1)),
      (top, p.said[-200:], p.text[-300:]))
older("since")
p = Play("since", 0, MARK + BACK, save=f"400:{NOW}",
         then=((lambda s, r, o: at_mark(s, r, o) or "saved since the mark" in open(o).read(), b"FLUSH\n"),), cut=b"FLUSHED")
check("the game saved since the mark: it stays, and so does its save on the card",
      "FLUSHED" in p.said and p.battery == [NOW] and "back at the mark" not in p.text, (p.battery, p.text[-300:]))
p = Play("still", 700, MARK + BACK, save=f"400:{NOW}")
check("and the game goes on from where it was", "back at the mark" not in p.text and goes_on(p) > 440, (goes_on(p), p.text[-300:]))
p = Play("gone", 900, MARK + BACK.replace("50", "70").replace("51", "71"), "rewind=2")
check("a mark that left the tape is none", "rewind held" in p.text and "back at the mark" not in p.text, p.text[-400:])
p = Play("before", 800, f"{MARK}500:select;503:{H};703:;740:select;743:{H};750:{H}+b;753:;")
check("nor is one that a rewind went to before", p.text.count("rewind held") == 3 and "back at the mark" not in p.text and
      min(p.ran[p.ran.index(400):]) < 290, (p.text.count("rewind held"), min(p.ran[p.ran.index(400):]), p.text[-500:]))
older("nocard")
os.makedirs(f"{TMP}/nocard/game.undo.state/full")
p = Play("nocard", 700, MARK + BACK)
check("a card that does not take Undo Load's state: the game stays", "code=save_failed" in p.said and
      "back at the mark" not in p.text and goes_on(p) > 440, (p.said[-300:], goes_on(p), p.text[-400:]))

ended("rewindlimits")

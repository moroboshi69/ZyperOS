"""A game's saves under a rewind and Last Time On..., end to end against the
stub core with battery RAM (STUBCORE_SAVE): the core runs another moment for a
while, and what the card has must be the player's all the time.

  - the lid shut in the middle of a replay, or of a rewind standing at an
    older picture, puts the game's own battery save on the card, not that
    moment's
  - a core whose states leave the battery RAM out has it as it was after a
    replay, and not with a save made twice
  - the state that ends a replay refused, played through or skipped: the state
    the game began from goes in again, and the game goes on from there
  - refused as well: the state on the card, and the battery save, stay as they
    are, and the end says the position was not kept; a state of the player's
    own loaded meanwhile is a place to keep again
  - a resume that was refused has no replay
  - a rewind that does not land goes back to where it began; that refused too,
    the game begins anew, and the state on the card and the battery save stay

Needs build/desktop (diatom and stubcore.so) and SKIPS without it, as
check-hotkeys does. SDL's dummy drivers: no window, no sound.

    python3 test/rewindsaves.py
"""
import os

from rewindplay import NOW, OLD, Play, RESUME, TMP, check, ended, fresh, last, older, read

def lost(p): return "code=state_failed" in p.said
def begins(p):
    """The frame the game would have run next as its replay began: a few are run after a resume, before it"""
    n = 0
    while n + 1 < len(p.ran) and p.ran[n + 1] == p.ran[n] + 1: n += 1
    return p.ran[n] + 1 if p.ran else -1
# A replay played through stands there until a button is pressed
THROUGH = "1200:a;1206:"

# What a replay asks of the core, counted: the resume, each cell, the end
a = fresh("plain")
left = last(a)
tape = {f: read(f"{TMP}/plain/{f}") for f in ("game.srm", "game.auto.state", "game.auto.rew", "game.gb")}
def again(folder):
    """The same card once more"""
    os.makedirs(f"{TMP}/{folder}", exist_ok=True)
    for f, b in tape.items(): open(f"{TMP}/{folder}/{f}", "wb").write(b)
    when = os.stat(f"{TMP}/plain/game.auto.state").st_mtime
    for f in tape: os.utime(f"{TMP}/{folder}/{f}", (when, when))
    return RESUME(folder)

p = Play("dry", 0, THROUGH, again("dry"), then=((lambda s, r, o: "last time on: played" in open(o).read(), b""),))
whole, went = len(p.given), begins(p)
check("a replay ends where the game went on from its state", "last time on: played" in p.text and p.given[:1] == [str(left + 1)] and
      p.given[-1] == str(went) and went - left < 10, (left, went, p.given[:3], p.given[-3:], p.text[-600:]))
SKIP = "150:a;156:"
p = Play("dryskip", 0, SKIP, again("dryskip"), then=((lambda s, r, o: "last time on: skipped" in open(o).read(), b""),))
skipped = len(p.given)
check("and skipped it does too", "last time on: skipped" in p.text and p.given[-1] == str(went) and 2 < skipped < whole,
      (skipped, whole, went, p.given[-3:]))

# The lid in the middle, and the battery empty after it
p = Play("lid", 0, words=again("lid"), then=((lambda s, r, o: 100 < len(r), b"FLUSH\n"),), cut=b"FLUSHED")
check("the lid shut in a replay: the card has the game's own save", "FLUSHED" in p.said and 100 < len(p.ran) < 590 and p.battery == [NOW],
      (p.said[-60:], len(p.ran), p.battery))

a = fresh("apart", apart=True)
p = Play("apart", 900, THROUGH, RESUME("apart"), apart=True, save=f"850:{NOW}")
check("a core that keeps the battery RAM out of its states has it once", "last time on: played" in p.text and p.battery == [OLD + NOW], p.battery)

# The end refused
begun = left + 1
for name, script, n in (("played", THROUGH, whole), ("skipped", SKIP, skipped)):
    p = Play(name, 1000, script, again(name), refuse=str(n))
    after = p.ran[len(p.ran) - 1 - p.ran[::-1].index(begun):] if begun in p.ran else []
    check(f"{name}, its end refused: on from the state it began from",
          f"last time on: {name}" in p.text and p.given[n - 1:n + 1] == ["refused", p.given[0]] and len(after) > 300 and
          after == list(range(begun, begun + len(after))) and not lost(p) and p.battery == [NOW],
          (p.given[-3:], p.ran[-3:], p.battery, p.text[-700:]))
    p = Play(name + "2", 1000, script, again(name + "2"), refuse=f"{n},{n + 1}")
    check(f"{name}, and that refused: the state on the card stays, and the game's save",
          p.given[n - 1:n + 1] == ["refused", "refused"] and p.state == tape["game.auto.state"] and p.battery == [NOW] and lost(p),
          (p.given[-3:], p.state == tape["game.auto.state"], p.battery, lost(p), p.text[-900:]))
    check("the next start is that state, with no tape that does not go in", p.rew is None)
q = Play("played2", 1000, words=RESUME("played2"))
check("and it goes on from it", q.given == [p.given[0]] and last(q) > left and not lost(q), (q.given, last(q)))

p = Play("middle", 1000, THROUGH, again("middle"), refuse="5")
check("a state refused in the middle of a replay ends it there, and the game goes on from its end",
      p.given[4] == "refused" and p.given[5:] == [str(went)] and last(p) > left and p.battery == [NOW] and not lost(p),
      (p.given[:8], last(p), p.battery, p.text[-600:]))

p = Play("own", 1000, THROUGH, again("own"), refuse=f"{whole},{whole + 1}",
         then=((lambda s, r, o: "neither" in open(o).read() and r and r[-1] > 60, f"SAVE\tpath={TMP}/own/game.1.state\n".encode()),
               (lambda s, r, o: os.path.exists(f"{TMP}/own/game.1.state"), f"LOAD\tpath={TMP}/own/game.1.state\n".encode())))
check("a state the player loads then is a place to keep", "LOADED" in p.said and p.state != tape["game.auto.state"] and not lost(p),
      (p.said[-400:], p.text[-600:]))

p = Play("refused", 600, words=again("refused"), refuse="1")
check("a resume refused has no replay", "REFUSED" in p.said and "last time on" not in p.text and p.ran[0] == 0,
      (p.ran[:2], p.text[-600:]))

# A rewind held
H = "select+l2"
HELD = f"900:select;903:{H};1023:"
p = Play("held", 1100, HELD, save=f"850:{NOW}")
n = len(p.given)
check("a rewind lands", "landed in" in p.text and n >= 1, (p.given, p.text[-600:]))
p = Play("held1", 1100, HELD, save=f"850:{NOW}", refuse=str(n))
back = p.ran.index(max(p.ran[:910])) if p.ran else 0
check("one that does not goes on from where it began", "FAILED" in p.text and p.ran == list(range(p.ran[0], p.ran[0] + len(p.ran))) and
      p.battery == [NOW] and not lost(p), (p.given, p.ran[895:915], p.battery, p.text[-600:]))
again("held2")
p = Play("held2", 1100, HELD, save=f"850:{NOW}", refuse=f"{n},{n + 1}")
check("and that refused, the game begins anew, and the state on the card and the game's save stay",
      p.state == tape["game.auto.state"] and p.rew == tape["game.auto.rew"] and lost(p) and p.battery == [NOW] and p.ran.count(0) == 2,
      (p.given, p.ran.count(0), p.rew == tape["game.auto.rew"], p.state == tape["game.auto.state"], lost(p), p.battery, p.text[-600:]))

# Standing at an older picture, which is run for: left and right step to one
STEP = f"900:select;903:{H};1003:{H}+left;1006:{H};1012:{H}+left;1015:{H};"
older("still")
p = Play("still", 0, STEP, save=f"850:{NOW}", then=((lambda s, r, o: len(r) > 905 and r[-1] < 850, b"FLUSH\n"),), cut=b"FLUSHED")
check("the lid shut over an older picture: the card has the game's own save", "FLUSHED" in p.said and p.ran[-1] < 850 and p.battery == [NOW],
      (p.said[-60:], p.ran[-3:], p.battery, p.text[-300:]))

ended("rewindsaves")

"""A rewind mark where the core keeps the game's own save to itself, end to end
against the stub core (rewindplay.py): Handy, Beetle NeoPop, PokeMini and
others hold it in their states, write it to a file of their own and show Diatom
none of it, so a return past a save would put the older one on the card with
nothing to say so. There is no mark there, nor on a core ZyperOS did not ship
that shows no save; there is one everywhere else.

Needs build/desktop and SKIPS without it, as rewindsaves.py does.

    python3 test/rewindkept.py
"""
import os, shutil

from rewindplay import NOW, OLD, Play, STUB, TMP, check, ended, older

H = "select+l2"
MARK = f"300:select;303:{H};310:{H}+a;313:{H};320:;"
BACK = f"500:select;503:{H};510:{H}+b;513:;"
def goes_on(p):
    """The frame the game went on from the last time it was anywhere else"""
    n = len(p.ran) - 1
    while n > 0 and p.ran[n - 1] == p.ran[n] - 1: n -= 1
    return p.ran[n] if p.ran else -1

def kept(folder, name="", core=None):
    os.makedirs(f"{TMP}/{folder}", exist_ok=True)
    open(f"{TMP}/{folder}/game.own", "wb").write(bytes([OLD]) * 64)
    return Play(folder, 700, MARK + BACK, save=f"400:{NOW}", own=name, **({"core": core} if core else {}))
def saves(p): return sorted(set(p.own or b""))
for name in ("Handy", "Beetle NeoPop", "PokeMini", "FinalBurn Neo", "MAME 2003-Plus", "blueMSX", "Opera", "fake-08"):
    p = kept(name.replace(" ", "-"), name)
    check(f"{name}: the game saved, and that save is the one on the card after a Rewind and B", saves(p) == [NOW] and
          "back at the mark" not in p.text, (saves(p), p.text[-300:]))
    if name != "Handy": continue
    check("A and B each say why, and the game goes on from where it was", p.text.count("own save is not to be seen") == 2 and
          goes_on(p) > 440, (p.text.count("own save is not to be seen"), goes_on(p), p.text[-300:]))
# A core somebody added, in a card whose list of files does not have it
added = f"{TMP}/card/cores/added_libretro.so"
os.makedirs(os.path.dirname(added))
shutil.copy(STUB, added)
open(f"{TMP}/card/.files", "w").write(f"{'0' * 64} 1 cores/other_libretro.so\n")
p = kept("added", "one-more", added)
check("a core ZyperOS did not ship, with no save to be seen: the same", saves(p) == [NOW] and "back at the mark" not in p.text,
      (saves(p), p.text[-300:]))
older("added2")
p = Play("added2", 700, MARK + BACK, core=added)
check("and one that shows its save has its mark", "back at the mark" in p.text, p.text[-400:])
p = kept("nosave", "FCEUmm")
check("a shipped core whose game shows no save has its mark too", "back at the mark" in p.text, p.text[-400:])

ended("rewindkept")

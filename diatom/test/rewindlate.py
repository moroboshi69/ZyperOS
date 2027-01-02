"""Last Time On... on a handheld that cannot keep its 2x, end to end against the
stub core (rewindplay.py): each frame costs the test clock what it would take,
and what the speaker is handed is written down. Its sound is made as it is
heard, so a late turn once left a gap in it, dozens a second, heard as a crunch:

  - in time, a little late and far too late, no gap is in it
  - the 440 Hz tone of the game is heard higher, as a tape sped up is

Needs build/desktop and SKIPS without it, as rewindsaves.py does.
  - its picture has the game's own shape
  - it runs at the top clocks, as fast forward does, and the game after it at
    its own power level again

    python3 test/rewindlate.py
"""
import array, os

from rewindplay import Play, RESUME, TMP, check, ended, fresh, read

RATE = 48000
fresh("kept")
KEPT = {f: read(f"{TMP}/kept/{f}") for f in ("game.srm", "game.auto.state", "game.auto.rew", "game.gb")}

def heard(name, us):
    """(gaps, hertz) of the recap's sound, with `us` of work a frame"""
    os.makedirs(f"{TMP}/{name}")
    for f, b in KEPT.items(): open(f"{TMP}/{name}/{f}", "wb").write(b)
    sound = f"{TMP}/{name}.pcm"
    os.environ.update(STUBCORE_FRAME_US=str(us), DIATOM_TEST_PLAYED=sound)
    p = Play(name, 0, words=RESUME(name), then=((lambda s, r, o: "last time on: played" in open(o).read(), b""),))
    for k in ("STUBCORE_FRAME_US", "DIATOM_TEST_PLAYED"): del os.environ[k]
    left = array.array("h", read(sound) or b"")[::2]
    # From the first sound to where it ends for good: a silence of over a
    # tenth of a second is the tape's end
    at = next((i for i, v in enumerate(left) if abs(v) > 500), len(left))
    gaps = ups = run = 0
    last, end = 0, at
    for i in range(at, len(left)):
        v = left[i]
        if v == 0: run += 1
        else:
            if run > RATE // 10: break
            # A tone is at nothing for a sample, never for eight
            gaps += run >= 8
            run, end = 0, i
        ups += last < 0 <= v
        last = v
    secs = (end - at) / RATE
    print(f"         {name}: {secs:.1f} s, {gaps} gaps, {ups / secs if secs else 0:.0f} Hz")
    return p, gaps, ups / secs if secs else 0, secs

for name, us, low, high in (("intime", 3000, 850, 910), ("late", 10000, 690, 880), ("toolate", 14000, 480, 880)):
    p, gaps, hz, secs = heard(name, us)
    check(f"{us / 1000:g} ms a frame: played with no gap in its sound", "last time on: played" in p.text and secs > 4 and not gaps, (gaps, secs, p.text[-400:]))
    check("and higher than the game's own", low < hz < high, hz)

# What the ports' clock files say while it plays, and once the game is back:
# the GPU's ceiling by its first byte, as test/power.py reads it
name, clocks, seen = "power", f"{TMP}/clocks", []
os.makedirs(clocks); os.makedirs(f"{TMP}/{name}")
for f, b in KEPT.items(): open(f"{TMP}/{name}/{f}", "wb").write(b)

def clock(s, r, o):
    now = tuple((read(f"{clocks}/{f}") or b"").decode()[:1] for f in ("gpu_max_freq", "cpu_hold", "gpu_hold"))
    if now != (seen[-1] if seen else None): seen.append(now)
    return now

TOP, OWN, MENU = ("0", "1", "1"), ("3", "0", "0"), ("0", "0", "0")
for f in ("ram_max_freq", "gpu_max_freq"): open(f"{clocks}/{f}", "w").write("-")
os.environ["DIATOM_POWER_DIR"] = clocks
Play(name, -1, words=RESUME(name) + "\tpower=medium", then=(
    # With nobody there it ends in the menu, which has the top clocks too
    (lambda *a: clock(*a) == MENU and TOP in seen, b"RESUME\n"),
    (lambda *a: clock(*a) == OWN and TOP in seen, b"STOP\n")))
del os.environ["DIATOM_POWER_DIR"]
check("it plays at the top clocks", TOP in seen, seen)
check("and the game is at its own power level after it", TOP in seen and OWN in seen[seen.index(TOP):], seen)

# A core that says a boot's geometry first (the Genesis's, the SuperGrafx's):
# the recap has the shape of the game itself, not the boot's
os.makedirs(f"{TMP}/shape")
for f, b in KEPT.items(): open(f"{TMP}/shape/{f}", "wb").write(b)
os.environ["STUBCORE_BOOT_WIDTH"] = "352"
p = Play("shape", 0, words=RESUME("shape"), then=((lambda s, r, o: "last time on: played" in open(o).read(), b""),))
del os.environ["STUBCORE_BOOT_WIDTH"]
text = p.text[p.text.find("last time on: "):]
check("its picture has the game's shape, not the one at the load",
      "geometry settled 352x" in text and text.index("geometry settled") < text.index("last time on: played"), text[-600:])

ended("rewindlate")

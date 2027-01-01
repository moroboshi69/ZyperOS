#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Does every core's list of options fit (make check-coreopt-max)?

    python3 tools/coreopt-max-check.py [CORES]     vendor/cores without it

Diatom and Core Settings hold CORE_OPTIONS_MAX (src/coreoptmax.h) options of a
core and drop the rest, so a core that declares more loses its last ones. Each
core in the folder is opened in tools/p8fx-gl.Dockerfile's Linux and asked
(tools/coreopts-count.c). This fails when one declares more, does not open, or
declares nothing and is not in WITH_A_GAME.

Those declare their options only with a game: for them the option names in the
file are counted. FBNeo's also grow with a game's own switches and the cheats
and patches a player adds, which nothing here can count, so it must keep ROOM
free. Skips, saying so, with no cores or no Docker.
"""
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IMAGE = "zyperos-p8fx-gl"
# core: what its option names start with
WITH_A_GAME = {"fbneo": b"fbneo-", "fceumm": b"fceumm_", "mame2003_plus": b"mame2003-plus_"}
ROOM = {"fbneo": 128}
RUN = ("cc -Wall -o /tmp/count /zyperos/tools/coreopts-count.c -ldl || exit 1; "
       "for f in /cores/*_libretro.so; do "
       "echo \"$(basename \"$f\" _libretro.so)|$(/tmp/count \"$f\" 2>/dev/null </dev/null | tail -n 1)\"; done")


def main(argv):
    text = (ROOT / "src/coreoptmax.h").read_text()
    most = int(re.search(r"#define CORE_OPTIONS_MAX (\d+)", text).group(1))
    cores = Path(argv[0] if argv else ROOT / "vendor/cores").resolve()
    files = sorted(cores.glob("*_libretro.so"))
    if not files:
        print(f"check-coreopt-max: skipped, no cores in {cores}")
        return 0
    if not shutil.which("docker") or subprocess.run(["docker", "info"], capture_output=True).returncode:
        print("check-coreopt-max: skipped, no Docker")
        return 0
    if subprocess.run(["docker", "image", "inspect", IMAGE], capture_output=True).returncode:
        print(f"check-coreopt-max: building {IMAGE} (tools/p8fx-gl.Dockerfile, once)")
        subprocess.run(["docker", "build", "-q", "--platform", "linux/arm64", "-t", IMAGE, "-f",
                        str(ROOT / "tools/p8fx-gl.Dockerfile"), str(ROOT / "tools")], check=True)
    out = subprocess.run(["docker", "run", "--rm", "--platform", "linux/arm64", "-v", f"{ROOT}:/zyperos:ro",
                          "-v", f"{cores}:/cores:ro", IMAGE, "sh", "-c", RUN],
                         capture_output=True, text=True, errors="replace")
    said = dict(l.split("|", 1) for l in out.stdout.splitlines() if "|" in l)
    fails, counts = 0, []
    for f in files:
        core = f.name[:-len("_libretro.so")]
        got = said.get(core, "")
        if got.isdigit():
            n = int(got)
        elif got == "none" and core in WITH_A_GAME:
            n = len(set(re.findall(rb"(?<=\0)" + WITH_A_GAME[core] + rb"[A-Za-z0-9_-]+(?=\0)", f.read_bytes())))
            if not n:
                got = "none, and no option name in the file"
        else:
            n = 0
        if not n and got != "0":
            why = "no options declared: with a game only? (WITH_A_GAME)" if got == "none" else got or "it ended early"
            print(f"  FAIL {core}: {why}")
            fails += 1
            continue
        if n + ROOM.get(core, 0) > most:
            print(f"  FAIL {core}: {n} options{f', {ROOM[core]} kept free' if core in ROOM else ''}, "
                  f"and room for {most} (CORE_OPTIONS_MAX, src/coreoptmax.h)")
            fails += 1
        counts.append((n, core))
    if out.returncode:
        print("  FAIL the count did not run:\n" + out.stderr[-2000:])
        fails += 1
    top = ", ".join(f"{c} {n}" for n, c in sorted(counts, reverse=True)[:4])
    print(f"check-coreopt-max: {len(files)} cores, room for {most} options each, most: {top}; {fails} failed")
    return 1 if fails else 0


sys.exit(main(sys.argv[1:]))

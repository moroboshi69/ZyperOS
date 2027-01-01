#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run the pinned Linux ARM64 cores on the loopback in an offline container."""
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]


def main():
    image = os.getenv("ZYPERNET_IMAGE")
    if not image:
        sys.exit("Set ZYPERNET_IMAGE to a local ARM64 Ubuntu CI image. See tools/zypernet/README.md.")
    worktrees = subprocess.check_output(["git", "worktree", "list", "--porcelain"], cwd=ROOT, text=True)
    vendor = Path(os.environ.get("ZYPEROS_VENDOR", Path(worktrees.splitlines()[0][9:]) / "vendor"))
    pins = (ROOT / "mk/fetch-vendor.sh").read_text()
    args = ["docker", "run", "--pull=never", "--rm", "--network=none", "--read-only",
            "--user=1000:1000", "--tmpfs=/tmp:rw,exec,nosuid", "-w", "/code"]
    for name in ("tools/zypernet", "tools/gblink-rom.py", "tools/n64-drawtest.py", "tools/zycap-gpu-check.c",
                 "res/web/play/ds-view.js", "src", "diatom/src", "diatom/include", "diatom/port", "diatom/Makefile",
                 "diatom/vendor", "diatom/test", "mk/zypernet.mk", "mk/zypernet-host.mk",
                 "mk/checks/check-zypernet-seats.mk", "mk/checks/check-zypernet.mk"):
        args.extend(["-v", f"{ROOT / name}:/code/{name}:ro"])
    for core in ("fceumm", "snes9x2010"):
        binary = vendor.resolve() / "cores" / f"{core}_libretro.so"
        pin = re.search(rf"^fetch_core\s+{core}\s+([0-9a-f]{{64}})\b", pins, re.M)
        if not pin or not binary.is_file() or hashlib.sha256(binary.read_bytes()).hexdigest() != pin[1]:
            sys.exit(f"Need the pinned core from mk/fetch-vendor.sh at {binary}")
        args.extend(["-v", f"{binary}:/cores/{core}_libretro.so:ro"])
    n64 = Path(os.environ.get("ZYPERNET_N64", vendor / "cores/parallel_n64_libretro.so")).resolve()
    expected = re.search(r"^SHA=([0-9a-f]{64})$", (ROOT / 'mk/build-parallel-n64.sh').read_text(), re.M)
    if not expected or not n64.is_file() or hashlib.sha256(n64.read_bytes()).hexdigest() != expected[1]:
        sys.exit(f"Need the pinned core from mk/build-parallel-n64.sh at {n64}. Set ZYPERNET_N64 to override the path.")
    args.extend(["-v", f"{n64}:/cores/parallel_n64_libretro.so:ro"])
    adapter = Path(os.environ.get("ZYPERNET_MGBA", vendor / "cores/mgba_zypernet_libretro.so")).resolve()
    expected = re.search(r"^SHA=([0-9a-f]{64})$", (ROOT / 'mk/build-mgba-zypernet.sh').read_text(), re.M)
    if not expected or not adapter.is_file() or hashlib.sha256(adapter.read_bytes()).hexdigest() != expected[1]:
        sys.exit(f"Build the linked core with mk/build-mgba-zypernet.sh at {adapter}")
    args.extend(["-v", f"{adapter}:/cores/mgba_zypernet_libretro.so:ro"])
    # The game of one player that a match of two Game Boys comes after
    alone = Path(os.environ.get("ZYPERNET_MGBA_ALONE", vendor / "cores/mgba_libretro.so")).resolve()
    expected = re.search(r"^SHA=([0-9a-f]{64})\b", (ROOT / 'mk/build-mgba-bridge.sh').read_text(), re.M)
    if not expected or not alone.is_file() or hashlib.sha256(alone.read_bytes()).hexdigest() != expected[1]:
        sys.exit(f"Build the single player's core with mk/build-mgba-bridge.sh at {alone}")
    args.extend(["-v", f"{alone}:/cores/mgba_libretro.so:ro"])
    ds = Path(os.environ.get("ZYPERNET_DS", vendor / "cores/dsperate_zypernet_libretro.so")).resolve()
    expected = re.search(r"^SHA=([0-9a-f]{64})$", (ROOT / "mk/build-dsperate-zypernet.sh").read_text(), re.M)
    if not expected or not ds.is_file() or hashlib.sha256(ds.read_bytes()).hexdigest() != expected[1]:
        sys.exit(f"Build the DS wireless core with mk/build-dsperate-zypernet.sh at {ds}")
    args.extend(["-v", f"{ds}:/cores/dsperate_zypernet_libretro.so:ro"])
    # Optional real detector coverage alongside the normal stub cases.
    # Only mount the two named files, never the rest of the vendor tree.
    if "ZYPERNET_HINT_CORES" in os.environ:
        folder = Path(os.environ["ZYPERNET_HINT_CORES"]).resolve()
        for name, script in (("mgba", "build-mgba-bridge.sh"), ("dsperate", "build-dsperate.sh")):
            library = folder / f"{name}_libretro.so"
            expected = re.search(r"^SHA=([0-9a-f]{64})\b", (ROOT / "mk" / script).read_text(), re.M)
            if not expected or not library.is_file() or hashlib.sha256(library.read_bytes()).hexdigest() != expected[1]:
                sys.exit(f"Need {library} from mk/{script} for the live multiplayer hint tests")
            args.extend(["-v", f"{library}:/ordinary/{library.name}:ro"])
        args.extend(["-e", "ZN_SIGNAL_CORES=/ordinary"])
    result = subprocess.run(args + ["--entrypoint=/bin/sh", image, "-ec", """
        make -f mk/zypernet-host.mk -f mk/checks/check-zypernet-seats.mk -f mk/checks/check-zypernet.mk \\
             --eval='FORCE:' ZN_OUT=/tmp check-zypernet zypernet-lab
        python3 tools/zypernet/roms.py /tmp/roms
        python3 tools/zypernet/check.py /tmp/zypernet-lab /cores/fceumm_libretro.so /cores/snes9x2010_libretro.so /tmp/roms /cores/parallel_n64_libretro.so
        make -s -C diatom -j6 BUILD=/tmp/diatom ZN_CORES=/cores check-zypernet-cores check-zypernet
        python3 -B diatom/test/n64local.py /tmp/diatom/zn-probe /cores
        make -s -C diatom -j4 BUILD=/tmp/diatom ZN_CORES=/cores check-zypernet-radio check-zypernet-ds
    """])
    sys.exit(result.returncode)


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""pm-zips: a port's zip put into Roms/Ports goes where PortMaster installs it.

    python3 -I pm-zips.py /mnt/SDCARD/Roms/Ports [FOLDER OF THE INSTALLED PORTS]

The Ports shelf has scripts, so a zip beside them did nothing and said
nothing. PortMaster installs every zip it finds in PortMaster/autoinstall as
it starts, says how each went, and removes the ones that worked; one that it
refuses stays there, and is tried and refused again at each start. So only a
zip it accepts goes there (its harbourmaster/captain.py, the same in the
stable release and in 2026.12.16-1557): a script and a folder at the top, and
no path that leaves the folder. What stays where it is:

  - any other zip: half copied, a game's data, a port packed one folder too
    deep;
  - one of a port that is there already, or with a file that is, which
    PortMaster would write over;
  - all of them while an install of pm-drop.py's that was cut off waits to be
    started again;
  - PortMaster's own and its runtimes' (PortMaster.zip, runtimes*.zip), which
    it does more with than install, and may delete;
  - one whose name is taken in autoinstall.

A rename on the same card, never a copy. What cannot be done is left undone,
with no word. launch.sh runs this before PortMaster starts, when there is a
zip.
"""
import os
import sys
import zipfile

NOTE = ".zyperos-port-install"            # pm-drop.py's


def scripts(path):
    """The scripts at the top of a zip PortMaster accepts, else none"""
    try:
        with zipfile.ZipFile(path) as z:
            names = z.namelist()
    except (OSError, ValueError, NotImplementedError, zipfile.BadZipFile):
        return []
    if any(n.startswith(("/", "../")) or "/../" in n for n in names):
        return []
    tops = {n.split("/")[0].lower() for n in names if "/" in n}
    if not tops or "portmaster" in tops:
        return []
    return [n for n in names if "/" not in n and n.lower().endswith(".sh")]


def over(path, folder):
    """Whether a file of the zip's folders is there"""
    with zipfile.ZipFile(path) as z:
        return any("/" in n and not n.endswith("/") and os.path.lexists(os.path.join(folder, n)) for n in z.namelist())


def main():
    ports, *others = [p for p in sys.argv[1:] if p]
    to = os.path.join(ports, "PortMaster", "autoinstall")
    there = set()
    if any(os.path.lexists(os.path.join(d, NOTE)) for d in [ports] + others):
        return
    for folder in [ports] + others:
        try:
            there.update(n.lower() for n in os.listdir(folder))
        except OSError:
            pass
    for name in sorted(os.listdir(ports)):
        low, path = name.lower(), os.path.join(ports, name)
        if not low.endswith(".zip") or low == "portmaster.zip" or low.startswith("runtimes"):
            continue
        if os.path.islink(path) or not os.path.isfile(path):
            continue
        found = scripts(path)
        # Its stable release looks for ".zip" alone, in small letters
        new = os.path.join(to, name[:-4] + ".zip")
        if not found or any(s.lower() in there for s in found) or os.path.lexists(new):
            continue
        if any(over(path, d) for d in [ports] + others):
            continue
        try:
            os.makedirs(to, exist_ok=True)
            os.rename(path, new)
        except OSError:
            continue
        print("port: %s to PortMaster's autoinstall" % name, flush=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError):
        pass

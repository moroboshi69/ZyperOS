#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compare an external portkeys ELF with the standby libraries in an existing MBR/SquashFS card image; read only."""
import argparse
import hashlib
import json
import os
import posixpath
import re
import struct
import subprocess
import sys
import stat
import tempfile
from pathlib import Path


def run(args):
    return subprocess.check_output(args, stderr=subprocess.PIPE)


def first_root(image):
    with image.open("rb") as stream:
        mbr = stream.read(512)
        if len(mbr) != 512 or mbr[510:] != b"\x55\xaa":
            raise ValueError("missing MBR")
        offset, count = struct.unpack_from("<II", mbr, 446 + 16 + 8)
        offset *= 512
        if not count or offset < 512 or offset + count * 512 > os.fstat(stream.fileno()).st_size:
            raise ValueError("invalid root A partition bounds")
        stream.seek(offset)
        if stream.read(4) != b"hsqs":
            raise ValueError("root A is not squashfs")
        return offset


def elf64_header(binary):
    if len(binary) < 64 or binary[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<H", binary, 18)[0] != 183:
        raise ValueError("expected ELF64 little-endian AArch64")
    if struct.unpack_from("<H", binary, 16)[0] not in (2,3):
        raise ValueError("not an executable or shared object")


def elf(binary, readelf):
    elf64_header(binary)
    with tempfile.TemporaryDirectory() as tmp:
        f = Path(tmp) / "inspect.elf"
        f.write_bytes(binary)
        d = run([readelf, "-W", "-d", str(f)]).decode()
        ph = run([readelf, "-W", "-l", str(f)]).decode()
        syms = run([readelf, "-W", "--dyn-syms", str(f)]).decode()
    needed = re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", d)
    interp = re.search(r"Requesting program interpreter: ([^\]]+)\]", ph)
    imports, exports = set(), set()
    for line in syms.splitlines():
        p = line.split()
        if len(p) < 8 or not re.fullmatch(r"\d+:", p[0]) or p[4] not in ("GLOBAL", "WEAK", "UNIQUE"):
            continue
        name = p[7]
        if p[6] == "UND":
            if p[4] != "WEAK":
                imports.add(name)
        else:
            exports.add(name.replace("@@", "@"))
            if "@@" in name:
                exports.add(name.split("@", 1)[0])
    # This source audit knows glibc's conventional rootfs search paths, not arbitrary RUNPATHs.
    if "(RUNPATH)" in d or "(RPATH)" in d:
        raise ValueError("non-default runtime search path; must verify separately")
    return needed, interp.group(1) if interp else None, imports, exports


def verify(image, helper, unsquashfs, readelf):
    offset = first_root(image)
    base = [unsquashfs, "-offset", str(offset)]
    table = run(base + ["-lln", str(image)]).decode()
    entries = {}
    for ln in table.splitlines():
        if " squashfs-root/" not in ln:
            continue
        path = ln.split(" squashfs-root/", 1)[1]
        name, link, dest = path.partition(" -> ")
        entries["/" + name] = dest if link else None
    def path(name):
        if name not in entries:
            return None
        seen = set()
        while entries.get(name) is not None:
            if name in seen:
                raise ValueError("cyclic link: " + name)
            seen.add(name)
            name = posixpath.normpath(posixpath.join(posixpath.dirname(name), entries[name]))
        return name if name in entries else None
    def library(name):
        if "/" in name or name in {".", ".."}:
            raise ValueError("invalid soname: " + name)
        return next((found for d in ("/lib", "/usr/lib", "/lib/aarch64-linux-gnu", "/usr/lib/aarch64-linux-gnu")
                     if (found := path(d + "/" + name))), None)
    def cat(name):
        return run(base + ["-cat", str(image), name.lstrip("/")])
    return {"fixture": image.name, "root_a": offset, **examine(helper.read_bytes(), path, library, cat, readelf)}


def examine(raw, path, library, cat, readelf, preload_loader=None):
    needed, interp, imports, exports = elf(raw, readelf)
    if preload_loader:
        if interp or struct.unpack_from("<H", raw, 16)[0] != 3:
            raise ValueError("expected ELF shared library without PT_INTERP")
        interp = preload_loader
    loader = path(interp or "")
    if not loader:
        raise ValueError("missing interpreter: " + str(interp))
    names = {}
    pending = [(interp.rsplit("/", 1)[-1], loader)] + [(n, library(n)) for n in needed]
    while pending:
        name, resolved = pending.pop()
        if name in names:
            continue
        if not resolved:
            raise ValueError("missing library: " + name)
        more, _, _, offered = elf(cat(resolved), readelf)
        names[name] = str(resolved)
        exports.update(offered)
        pending.extend((other, library(other)) for other in more if other not in names)
    # Direct required symbols of this helper, matched by symbol *and* version in the closure.
    missing = sorted(imports - exports)
    return {"helper_sha256":hashlib.sha256(raw).hexdigest(),
            "interpreter":interp,"direct_needed":needed,"resolved_closure":names,
            "strong_imports_checked":len(imports),"unresolved":missing,
            "status":"fail" if missing else "pass",
            "proves":"static userland ABI against this supplied root only; no launch or device qualification"}


def within(root, name):
    """Resolve links like the target would. Never consult a host absolute link."""
    queue, done, links = name.split("/"), [], 0
    while queue:
        part = queue.pop(0)
        if not part or part == ".":
            continue
        if part == "..":
            if not done:
                raise ValueError("link leaves target root: " + name)
            done.pop()
            continue
        candidate = root.joinpath(*done, part)
        try:
            mode = candidate.lstat().st_mode
        except (FileNotFoundError, NotADirectoryError):
            return None
        if stat.S_ISLNK(mode):
            links += 1
            if links > 40:
                raise ValueError("too many links: " + name)
            target = os.readlink(candidate)
            if target.startswith("/"):
                done.clear()
            queue = target.split("/") + queue
        else:
            done.append(part)
    result = root.joinpath(*done)
    return result if result.is_file() else None


CARD = "/usr/share/zyperos/card/ZyperOS"
ADAPTER = ("portmaster/pm-install.py", "portmaster/control.txt", "portmaster/device.txt",
           "portmaster/mod_ZyperOS.txt", "portmaster/libgl_ZyperOS.txt", "portmaster/cover-light.png",
           "portmaster/cover-dark.png", "portmaster/icon.png",
           "portmaster/pm-fix.py", "portmaster/harbourmaster-info.py", "openbor/LICENSE", "openbor/LICENSE.libvpx")
MARKER = "/usr/share/zyperos/rg35xxsp-ports.sha256"


def armhf_header(buf, name):
    if (len(buf) < 52 or buf[:7] != b"\x7fELF\x01\x01\x01" or
            struct.unpack_from("<H", buf, 16)[0] != 3 or struct.unpack_from("<H", buf, 18)[0] != 40):
        raise ValueError("not an ARM32 little-endian ELF shared object: " + name)
    flags = struct.unpack_from("<I", buf, 36)[0]
    if flags & 0xff000000 != 0x05000000 or flags & 0x600 != 0x400:
        raise ValueError("not EABI5 hard-float: " + name)


def stage(root, readelf, seal=False):
    root = root.resolve(strict=True)
    if root == Path(root.anchor) or not root.is_dir():
        raise ValueError("explicit target staging directory required (never host /)")
    marker = root / MARKER.lstrip("/")
    if seal:
        directory = marker.parent.resolve(strict=True)
        if root not in directory.parents:
            raise ValueError("seal directory leaves staging")
        # An incremental build must not retain the last run's readiness marker on a later failed run.
        if marker.exists() or marker.is_symlink():
            marker.unlink()
    # The caller cannot select the manifest or skip the actual target checks.
    board = Path(__file__).resolve().parents[1]
    def find(n):
        return within(root, n)
    def lib(n):
        if "/" in n or n in {".", ".."}:
            raise ValueError("invalid soname " + n)
        return next((r for d in ("/lib", "/usr/lib", "/lib/aarch64-linux-gnu", "/usr/lib/aarch64-linux-gnu")
                     if (r := find(d + "/" + n))), None)
    def required(n, executable=False):
        f = find(n)
        if f is None or not f.stat().st_size or (executable and not f.stat().st_mode & 0o111):
            raise ValueError("missing, empty or not executable: " + n)
        return f
    manifest = (board / "zyperos/ports-libs-armhf.txt").read_text().splitlines()
    lib32 = [line.split()[0] for line in manifest if line.strip() and not line.lstrip().startswith("#")]
    if not lib32 or len(lib32) != len(set(lib32)):
        raise ValueError("invalid armhf library inventory")
    for n in ["/lib/ld-linux-armhf.so.3"] + ["/usr/lib32/" + n for n in lib32]:
        with required(n).open("rb") as f:
            armhf_header(f.read(52), n)
    files = list(ADAPTER) + ["portkeys", "openbor/OpenBOR"]
    sums = []
    for n in sorted(files):
        f = required(CARD + "/" + n, n in ("portkeys", "openbor/OpenBOR"))
        with f.open("rb") as stream:
            h = hashlib.sha256()
            for chunk in iter(lambda: stream.read(1048576), b""):
                h.update(chunk)
            digest = h.hexdigest()
        sums.append(digest + "  " + n)
    # Check interpreter and actual symbol versions of portkeys: existence of libc/ALSA is not evidence of ABI.
    result = examine(required(CARD + "/portkeys", True).read_bytes(), find, lib, Path.read_bytes, readelf)
    if result["unresolved"]:
        raise ValueError("unresolved portkeys symbols: " + ", ".join(result["unresolved"]))
    for n in ["/bin/bash", "/usr/bin/python3", CARD + "/openbor/OpenBOR"]:
        with required(n,True).open("rb") as f:
            elf64_header(f.read(64))
    sdl = lib("libSDL2-2.0.so.0")
    if not sdl:
        raise ValueError("missing SDL2 runtime")
    # Full upstream target check for commands, modules, common/board-specific libraries and armhf.
    libcheck = board.parent.parent / "scripts/ports-libs.sh"
    subprocess.run(["sh", str(libcheck), str(root), str(board / "px2/ports-libs.txt")],
                   stdout=sys.stderr, check=True)
    if seal:
        directory = (root/"usr/share/zyperos").resolve(strict=True)
        if root not in directory.parents:
            raise ValueError("seal directory leaves staging")
        with tempfile.NamedTemporaryFile("w", dir=directory, delete=False, encoding="ascii") as out:
            out.write("\n".join(sums) + "\n")
        os.chmod(out.name, 0o644)
        os.replace(out.name, directory / "rg35xxsp-ports.sha256")
    return {"status":"pass", "helper_sha256":result["helper_sha256"], "portkeys_imports":result["strong_imports_checked"],
            "armhf_dsos":len(lib32),"card_files":len(sums),"seal_written":seal}


def main():
    p = argparse.ArgumentParser(description="Check H700 helper ABI against a preserved image or validate an existing staged payload; no target execution.")
    group = p.add_mutually_exclusive_group(required=True)
    group.add_argument("--image", type=Path)
    group.add_argument("--target-root", type=Path)
    p.add_argument("--helper", type=Path)
    p.add_argument("--seal", action="store_true", help="write readiness receipt only after a true staged pass")
    p.add_argument("--unsquashfs", default="unsquashfs")
    p.add_argument("--readelf", default="readelf")
    args = p.parse_args()
    if bool(args.image) != bool(args.helper) or (args.seal and not args.target_root):
        p.error("--image requires --helper; --seal is for --target-root only")
    try:
        result = (verify(args.image, args.helper, args.unsquashfs, args.readelf) if args.image
                  else stage(args.target_root, args.readelf, args.seal))
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    print(json.dumps(result, indent=2))
    return int(result["status"] != "pass")


if __name__ == "__main__":
    raise SystemExit(main())

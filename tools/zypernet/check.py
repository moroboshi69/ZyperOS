#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run real host and guest processes. Usage: check.py BINARY FCEUMM_SO SNES9X2010_SO ROMDIR [N64_SO]."""
from pathlib import Path
import re
import subprocess as sp
import sys
import tempfile
import time
import zipfile


def result_pattern(system, smoke):
    ticks, checks = (65, 2) if smoke else (180, 3)
    size = 16 if system == "n64" else 8
    return re.compile(fr"^ticks={ticks} checks={checks} corrections=(\d+) input_bytes={ticks*size} hash=([0-9a-f]{{64}})$".encode(), re.M)


def snapshot(directory):
    return {p.name: (p.stat().st_ino, p.stat().st_mtime_ns, p.read_bytes())
            for p in directory.iterdir()}


def wait_port(host, log):
    deadline = time.monotonic() + 5
    while host.poll() is None and time.monotonic() < deadline:
        listening = re.search(rb"^LISTENING (\d+)\n", log.read_bytes(), re.M)
        if listening:
            return listening[1].decode()
        time.sleep(0.01)
    raise RuntimeError(f"Host did not listen: {log.read_text(errors='replace')}")


def main(root, binary, nes, snes, roms, n64=None):
    for role in ("host", "join"):
        sp.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                "-subj", f"/CN={role}", "-out", f"{role}.pem", "-keyout", f"{role}.key"],
               cwd=root, check=True, stderr=sp.PIPE)

    def case(system, mode, content, reject=None):
        name = f"{system} {mode} {content} {reject or 'accept'}"
        print(name, flush=True)
        work = root / name
        work.mkdir()
        core, ext = {"nes": (nes, ".nes"), "snes": (snes, ".sfc"), "n64": (n64, ".z64")}[system]
        source = work / ("host" + ext)
        target = work / ("other name" + ext)
        data = (roms / ("pads" + ext)).read_bytes()
        source.write_bytes(data)
        if content == "zip":
            source = work / "host.zip"
            with zipfile.ZipFile(source, "w", zipfile.ZIP_DEFLATED) as archive:
                archive.writestr("note.txt", b"never send")
                archive.writestr("directory/probe" + ext, data)
            target.write_bytes(data)
        elif content in ("n64", "v64"):
            width = 4 if content == "n64" else 2
            swapped = bytearray(len(data))
            for i in range(width):
                swapped[i::width] = data[width - 1 - i::width]
            target = target.with_suffix("." + content)
            target.write_bytes(swapped)
        elif content != "missing":
            target.write_bytes(data if content in ("same", "smoke") else data[:-1] + bytes([data[-1] ^ 1]))
        before = snapshot(work)

        def command(role, port, peer, game, policy):
            return [binary, role, "127.0.0.1", port, root / f"{role}.pem", root / f"{role}.key",
                    root / f"{peer}.pem", system, core, game, policy, "smoke" if content == "smoke" else "180"]

        def reply(role):
            if content in ("same", "zip", "smoke", "n64", "v64"):
                return b""
            return b"no\n" if role == reject else b"yes\n"

        log = root / "host.log"
        with tempfile.TemporaryFile(dir=root) as answers, log.open("wb") as err:
            answers.write(reply("host"))
            answers.seek(0)
            with sp.Popen(command("host", "0", "join", source, mode), cwd=work,
                          stdin=answers, stdout=sp.PIPE, stderr=err) as host:
                try:
                    port = wait_port(host, log)
                    join = command("join", port, "join" if reject == "pin" else "host",
                                   "-" if content == "missing" else target,
                                   "rollback" if reject == "mode" else mode)
                    guest = sp.run(join, cwd=work, input=reply("join"), capture_output=True, timeout=20)
                    out = host.communicate(timeout=10)[0]
                finally:
                    if host.poll() is None:
                        host.kill()

        host_log = log.read_bytes()
        if not reject:
            sharing = content in ("wrong", "missing")
            if ((b"Type yes" in host_log) != sharing or (b"Type yes" in guest.stderr) != sharing):
                raise AssertionError(f"{name}: unexpected approval prompts")
        if snapshot(work) != before:
            raise AssertionError(f"{name}: session changed files")
        codes = host.returncode, guest.returncode
        pattern = result_pattern(system, content == "smoke")
        # ParallelN64 writes plugin startup messages to stdout as well.
        match = pattern.search if system == "n64" else pattern.fullmatch
        a, b = match(out.strip()), match(guest.stdout.strip())
        if reject:
            expected = {"host": b"Transfer declined", "join": b"Transfer declined",
                        "mode": b"Incompatible", "pin": b"Connection lost"}[reject]
            if (min(codes) > 0 and not a and not b and
                    expected in host_log and expected in guest.stderr):
                return
        elif codes == (0, 0) and a and b and a[2] == b[2]:
            if content == "smoke" or all((int(m[1]) > 0) == (mode == "rollback") for m in (a, b)):
                print(f"  corrections {int(a[1])}/{int(b[1])} hash {a[2].decode()}", flush=True)
                return a[2]
        raise AssertionError(f"{name}: exit {codes}\n{out!r} {guest.stdout!r}\n"
                             f"{log.read_bytes()!r}\n{guest.stderr!r}")

    if n64:
        digest = case("n64", "delay", "same")
        for content in ("n64", "v64", "missing", "zip"):
            if case("n64", "delay", content) != digest:
                raise AssertionError(f"N64 {content} produced a different result")
        case("n64", "delay", "smoke")
    for system in ("nes", "snes"):
        case(system, "rollback", "smoke")
        delay = case(system, "delay", "same")
        predicted = case(system, "rollback", "missing" if system == "nes" else "wrong")
        raw_zip = case(system, "delay", "zip")
        if delay != raw_zip:
            raise AssertionError(f"{system} container changed the content")
        if delay != predicted:
            raise AssertionError(f"{system} rollback differs from delayed reference")
    case("nes", "delay", "missing", "host")
    case("nes", "delay", "wrong", "join")
    case("nes", "delay", "same", "mode")
    case("nes", "delay", "same", "pin")
    print("All ZyperNet core sessions passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="zypernet-") as tmp:
        main(Path(tmp).resolve(), *(Path(arg).resolve(strict=True) for arg in sys.argv[1:]))

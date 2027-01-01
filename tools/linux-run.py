#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A command run in Ubuntu 24.04 as CI's Linux job has it, on this tree as it
is now, from a Mac (Docker).

    python3 tools/linux-run.py [--env NAME=VALUE]... COMMAND...
    python3 tools/linux-run.py make preflight PREFLIGHT_BASE= PREFLIGHT_LINUX=0
    python3 tools/linux-run.py --root make -k check-zyrun check-zyapp

The image is tools/merge-train.py's own (zyperos-ubuntu-ci, ubuntu:24.04 with
tools/ubuntu-setup.sh, built once a version of that script), run the same
way: as a user that is not root, under Docker's default seccomp profile with
the one rule Chrome's sandbox needs, with --init. The tree goes in as a tar of
its files as they are in this worktree (committed or not, new ones too, not
the ignored ones) and is a git repository of its own in there, one commit,
for the checks that ask git. The checks' times there are the Docker half's
own record (tools/check-run.py's CHECK_TIMES_FILE), kept between runs.
CHECK_JOBS goes in as it is (8 unless it is set).

make preflight runs it for its Linux half: GCC with -Werror fails what
clang passes (a format-truncation a train found only in its Linux half,
2026-12-13). Exit status the command's; 2 when Docker is not running. The
command's words arrive as they are given (make check-linux-run).

--root is for the few checks whose Linux half is the thing itself and needs
root's rights: an app's box (make check-zyrun, make check-zyapp: mount
namespaces, pivot_root, loop devices, device nodes, a system call filter of
its own, a pad made through /dev/uinput). As a user under Docker's default
profile those halves say they skipped, which is right for CI and proves
nothing of the box. With --root the same image runs the command as root in
a privileged container, which is every capability and no seccomp profile of
Docker's: only for a command whose own code is trusted, on this tree. What
the image lacks for those halves is installed first, said: mksquashfs
(squashfs-tools), which makes a pack. make check-box-root is this, for those
two checks.

One --root run at a time on a computer. A privileged container has the
kernel's own things and not a part of them: its tree of control groups
(--cgroupns host), its loop devices, and the event nodes every pad made
through /dev/uinput gets. Two such runs at once are two systems on one
kernel: each one's `zyapp sweep` ends the other's apps with the kernel's kill
of their group, and each sees the other's pads come and go in /dev/input.
(2026-12-23: two root runs started together, and each failed rows of
check-zyrun and check-zyapp that neither fails alone: an app "ended with
137", no keeper's stage for an app that was killed as it started, a group
of the other run's app in the list.) So a --root run holds a lock for as
long as it runs, a file beside the Linux half's kept times (the same file for
every checkout), and a second one waits for it and says so. docker's own client holds the file too, so the lock goes
when both have ended, however they end.
"""
import fcntl
import importlib.util
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def merge_train():
    spec = importlib.util.spec_from_file_location('merge_train', ROOT / 'tools' / 'merge-train.py')
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def tree_tar(path):
    """This worktree's files as they are: tracked (as on disk) and new, not
    ignored, into a tar at path"""
    r = subprocess.run(['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard'], cwd=ROOT,
                       capture_output=True, check=True)
    names = [n for n in r.stdout.decode().split('\0') if n and (ROOT / n).is_file()]
    listing = path.with_suffix('.list')
    listing.write_bytes(b'\0'.join(n.encode() for n in names) + b'\0')
    subprocess.run(['tar', '-cf', str(path), '--null', '-T', str(listing)], cwd=ROOT, check=True,
                   env=dict(os.environ, COPYFILE_DISABLE='1'))
    listing.unlink()


def main(argv):
    env, cmd = [], []
    root = False
    i = 0
    while i < len(argv):
        if argv[i] == '--root':
            root = True
            i += 1
            continue
        if argv[i] == '--env' and i + 1 < len(argv):
            env.append(argv[i + 1])
            i += 2
            continue
        cmd = argv[i:]
        break
    if not cmd:
        print(__doc__)
        return 2
    if not shutil.which('docker') or subprocess.run(['docker', 'info'], capture_output=True).returncode:
        print('linux-run: Docker is not running: the Linux half not run (start Docker, or '
              'PREFLIGHT_LINUX=0 to leave it out knowingly)', file=sys.stderr)
        return 2
    mt = merge_train()
    with tempfile.TemporaryDirectory(prefix='zyperos-linux-run-') as tmp:
        tmp = Path(tmp)
        tag = mt.ubuntu_image(ROOT)
        seccomp = mt.seccomp_profile(ROOT, tmp)
        (tmp / 'in').mkdir()
        tree_tar(tmp / 'in' / 'tree.tar')
        mt.LINUX_TIMES.mkdir(parents=True, exist_ok=True)
        # Each word quoted for the bash that reads it: a $ in it is the command's own
        line = shlex.join(cmd)
        script = ('set -e; mkdir -p /home/ci/work && cd /home/ci/work && tar -xf /in/tree.tar && '
                  'git init -q && git add -A && git -c user.name=tree -c user.email=tree@localhost '
                  'commit -qm tree && ' + line)
        args = ['docker', 'run', '--rm', '--init', '-u', 'ci',
                '-e', 'CHECK_JOBS=' + (os.environ.get('CHECK_JOBS') or '8'),
                '-e', 'CHECK_TIMES_FILE=/times/check-times.tsv',
                '--security-opt', 'seccomp=%s' % seccomp,
                '-v', '%s:/in:ro' % (tmp / 'in'), '-v', '%s:/times' % mt.LINUX_TIMES]
        if root:
            # Root with every right, for the box's own halves (the head of
            # this file says why); its tree in root's home, and the one
            # tool those halves need that CI's image has no use for
            script = ('set -e; mkdir -p /root/work && cd /root/work && tar -xf /in/tree.tar && '
                      'git init -q && git add -A && git -c user.name=tree -c user.email=tree@localhost '
                      'commit -qm tree && '
                      '{ command -v mksquashfs > /dev/null || { echo "linux-run: installing squashfs-tools"; '
                      'apt-get update -qq && DEBIAN_FRONTEND=noninteractive apt-get install -y -qq '
                      'squashfs-tools > /dev/null; }; } && ' + line)
            # And the kernel's own tree of control groups, not a part of it
            # that is the container's (--cgroupns host): an app's process
            # limit is a group under the root one (src/zyrun.h, "How many
            # processes"), and a container's own top group, which holds its
            # processes, lets no group under it take one
            args = ['docker', 'run', '--rm', '--init', '-u', 'root', '--privileged', '--cgroupns', 'host',
                    '-e', 'CHECK_JOBS=' + (os.environ.get('CHECK_JOBS') or '8'),
                    '-v', '%s:/in:ro' % (tmp / 'in')]
        for e in env:
            args += ['-e', e]
        held = None
        if root:
            # One privileged run at a time on this kernel (the head of this
            # file says why): the lock is the open file, and ends with it.
            # The same file whatever checkout the run is of and whatever
            # its environment says: beside the Linux half's kept times
            mt.LINUX_TIMES.mkdir(parents=True, exist_ok=True)
            ROOT_LOCK = mt.LINUX_TIMES.parent / 'linux-run-root.lock'
            held = open(ROOT_LOCK, 'a')
            try:
                fcntl.flock(held, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                print(f'linux-run: another --root run has this computer\'s kernel ({ROOT_LOCK}): waiting for it', flush=True)
                fcntl.flock(held, fcntl.LOCK_EX)
        print(f'linux-run: {line} in {tag}{" as root, privileged" if root else ""}', flush=True)
        # Its runner measures time at its end; said here for it (tools/calm.py)
        try:
            mt.SAY.what = 'a preflight'
            with mt.SAY.in_box(ROOT) as said:
                # The lock's file is docker's too, so the lock lasts as long as
                # the container's own client does, also where this program is
                # ended first
                return subprocess.run(args + said + [tag, 'bash', '-c', script],
                                      pass_fds=(held.fileno(),) if held else ()).returncode
        finally:
            mt.SAY.end()
            if held:
                held.close()


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

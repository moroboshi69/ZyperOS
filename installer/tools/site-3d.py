#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Copies the site's 3D handhelds into the installer's page, or checks the
copy: site/pixel2.js (the renderer), site/devices.json (each handheld's
model, poster, frame and light), each model's .glb and poster from
site/models (the cards show the posters; the site's thumbnails are for its
own row), and the ZyperOS screen the site puts on each
model first (res/readme/<captures>/systems.png, as mk/site.sh copies it to
the site's img/), into ui/3d/ with the site's own layout. Only the handhelds
the installer knows (app.js's DEVICES) are copied. The Android app's
Handheld step shows the same posters to scale: the list and the posters go
into its assets too (android/app/src/main/assets/3d/), in the same layout.

The models go into the installer packed by gltfpack 1.3 (meshoptimizer's,
github.com/zeux/meshoptimizer/releases; GLTFPACK names it where it isn't on
the PATH): geometry quantized (KHR_mesh_quantization, which three.js reads
itself) and repeated vertices merged, about 30% smaller, the same to the eye
(no point moves more than 0.003% of the handheld's size). Node names,
materials and every vertex attribute are kept; texture coordinates stay
floats, as gltfpack undoes quantized ones only through a material's texture
and the Screen mesh gets its texture from pixel2.js. ui/3d/packed.json
records each model's SHA-256 and the site's it was packed from, so the check
needs no gltfpack.

    python3 tools/site-3d.py            copies them (packing the models), and removes what the list no longer has
    python3 tools/site-3d.py --check    says what differs, and fails, when the copy is not the site's
    python3 tools/site-3d.py --three DIR
                                        copies three.js from DIR (an npm package's node_modules/three)
                                        into ui/vendor/three: the files site/pixel2.js imports

They are copies, as ui/fonts and the Zyper marks are (tools/check-design.sh),
because the page is built from ui/ alone (Tauri's frontendDist) on every
system, and tools/release.sh's Docker builds see only this folder. Git keeps
one copy of a file that is the same in two places. tools/check-design.sh
runs the check.

Python's standard library only.
"""
from pathlib import Path
import argparse
import filecmp
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

INSTALLER = Path(__file__).resolve().parent.parent
REPO = INSTALLER.parent
SITE = REPO / 'site'
READMES = REPO / 'res' / 'readme'
OUT = INSTALLER / 'ui' / '3d'
ANDROID = REPO / 'android' / 'app' / 'src' / 'main' / 'assets' / '3d'
THREE = INSTALLER / 'ui' / 'vendor' / 'three'
PACKED = 'packed.json'
GLTFPACK_ARGS = ['-kn', '-km', '-kv', '-ke', '-vtf']
# The files site/pixel2.js needs from three.js, by their place in its package
# (r186 on ships no .min.js: the module and its core as they are)
THREE_FILES = ['LICENSE', 'package.json', 'build/three.module.js', 'build/three.core.js',
               'examples/jsm/loaders/GLTFLoader.js', 'examples/jsm/utils/BufferGeometryUtils.js',
               'examples/jsm/utils/SkeletonUtils.js', 'examples/jsm/environments/RoomEnvironment.js']


def fail(msg):
    print(f'site-3d: {msg}', file=sys.stderr)
    sys.exit(1)


def installer_devices():
    """app.js's DEVICES ids: the handhelds the installer knows"""
    js = (INSTALLER / 'ui' / 'app.js').read_text()
    m = re.search(r'/\* devices \*/(.*?)/\* /devices \*/', js, re.S)
    if not m:
        fail("ui/app.js has no /* devices */ list")
    return [d['id'] for d in json.loads(m.group(1))]


def files():
    """Each file of the copy: its place in ui/3d, and where it comes from"""
    want = {'pixel2.js': SITE / 'pixel2.js', 'devices.json': SITE / 'devices.json'}
    known = installer_devices()
    for d in json.loads((SITE / 'devices.json').read_text())['devices']:
        if d['id'] not in known:
            continue
        for key in ('glb', 'poster'):
            want[d['model'][key]] = SITE / d['model'][key]
        # The site's first screen on it (site/landing.js, shot()): its own
        # capture, or its swap for that screen, or the page's own
        name = d.get('swap', {}).get('systems', 'systems')
        sub = f"{d['captures']}/" if d.get('captures') else ''
        want[f'img/{sub}{name}.png'] = READMES / f'{sub}{name}.png'
    for src in want.values():
        if not src.is_file():
            fail(f'{src.relative_to(REPO)} is missing')
    # The Android app's: the list and the posters, no models or screens
    posters = {k: v for k, v in want.items() if k == 'devices.json' or k.endswith('-poster.webp')}
    return [(OUT, want), (ANDROID, posters)]


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def packed():
    """ui/3d/packed.json: each model, its SHA-256 and the site's it was made from"""
    p = OUT / PACKED
    return json.loads(p.read_text()) if p.is_file() else {}


def same(out, k, v, rec):
    """The copy of `v` at `k` is the site's: a model packed from the site's as it
    is now, anything else the same bytes"""
    if not (out / k).is_file():
        return False
    if out == OUT and k.endswith('.glb'):
        r = rec.get(k, {})
        return r.get('site') == sha(v) and r.get('packed') == sha(out / k)
    return filecmp.cmp(out / k, v, shallow=False)


def gltfpack():
    g = os.environ.get('GLTFPACK') or shutil.which('gltfpack')
    if not g:
        fail('gltfpack 1.3 is needed to pack the models: put it on the PATH or name it in GLTFPACK')
    v = subprocess.run([g, '-v'], capture_output=True, text=True)
    if not (v.stdout + v.stderr).startswith('gltfpack 1.3'):
        fail(f'{g} is not gltfpack 1.3')
    return g


def have(out):
    return {p.relative_to(out).as_posix() for p in out.rglob('*') if p.is_file()} if out.is_dir() else set()


def check():
    bad, n = [], 0
    for out, want in files():
        where = out.relative_to(REPO).as_posix()
        rec = packed() if out == OUT else {}
        bad += [f'{where}/{k} differs from {v.relative_to(REPO)}' for k, v in sorted(want.items())
                if not same(out, k, v, rec)]
        kept = set(want) | ({PACKED} if out == OUT else set())
        bad += [f'{where}/{k} is not the site\'s any more' for k in sorted(have(out) - kept)]
        n += len(want)
    for line in bad:
        print(f'site-3d: {line}', file=sys.stderr)
    if bad:
        fail("copy them over with 'python3 tools/site-3d.py' in installer/")
    print(f'site-3d: ui/3d and the Android app\'s 3d are the site\'s ({n} files)')


def copy():
    for out, want in files():
        rec = {}
        for k, v in want.items():
            (out / k).parent.mkdir(parents=True, exist_ok=True)
            if out == OUT and k.endswith('.glb'):
                subprocess.run([gltfpack(), '-i', str(v), '-o', str(out / k), *GLTFPACK_ARGS], check=True, stdout=subprocess.DEVNULL)
                rec[k] = {'site': sha(v), 'packed': sha(out / k)}
            else:
                shutil.copyfile(v, out / k)
        if out == OUT:
            (out / PACKED).write_text(json.dumps(rec, indent=1, sort_keys=True) + '\n')
        kept = set(want) | ({PACKED} if out == OUT else set())
        for k in have(out) - kept:
            (out / k).unlink()
        for d in sorted((p for p in out.rglob('*') if p.is_dir()), reverse=True):
            if not any(d.iterdir()):
                d.rmdir()
        print(f'site-3d: copied {len(want)} files to {out.relative_to(REPO).as_posix()}')


def three(src):
    src = Path(src)
    pkg = json.loads((src / 'package.json').read_text())
    if pkg.get('name') != 'three':
        fail(f'{src} is not three.js')
    # Every file there before the old copy goes, so a version that lacks
    # one leaves ui/vendor/three as it was
    for f in THREE_FILES:
        if not (src / f).is_file():
            fail(f'{src / f} is missing')
    if THREE.is_dir():
        shutil.rmtree(THREE)
    for f in THREE_FILES:
        (THREE / f).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src / f, THREE / f)
    print(f"site-3d: three.js {pkg['version']} copied to ui/vendor/three")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--check', action='store_true', help='check the copy, change nothing')
    ap.add_argument('--three', metavar='DIR', help='copy three.js from DIR into ui/vendor/three')
    a = ap.parse_args()
    if a.three:
        three(a.three)
    elif a.check:
        check()
    else:
        copy()


if __name__ == '__main__':
    main()

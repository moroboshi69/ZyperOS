#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise both ARM loaders' views of the PortMaster library census offline."""
from pathlib import Path
import io
import runpy
import urllib.error
import struct
import tempfile
from unittest.mock import patch

census = runpy.run_path(str(Path(__file__).with_name('portlibs-census.py')))


def binary(armhf, exe=True):
    """One load segment, an optional interpreter and one dependency."""
    raw = bytearray(768)
    raw[:6] = b'\x7fELF' + bytes([1 if armhf else 2, 1])
    struct.pack_into('<H', raw, 18, 40 if armhf else 183)
    ph, stride = (52, 32) if armhf else (64, 56)
    if armhf:
        struct.pack_into('<I', raw, 28, ph)
        struct.pack_into('<I', raw, 36, 0x05000400)
        struct.pack_into('<HH', raw, 42, stride, 3)
    else:
        struct.pack_into('<Q', raw, 32, ph)
        struct.pack_into('<HH', raw, 54, stride, 3)
    for i, (kind, off, length) in enumerate([(1, 0, len(raw)), (2, 300, 80), (3 if exe else 0, 640, 16)]):
        if armhf:
            struct.pack_into('<IIIII', raw, ph + stride * i, kind, off, 4096 + off, 0, length)
        else:
            struct.pack_into('<IIQQQQ', raw, ph + stride * i, kind, 0, off, 4096 + off, 0, length)
    names = b'\0libgame.so\0libdep.so.1\0'
    raw[512:512 + len(names)] = names
    for i, row in enumerate([(5, 4608), (10, len(names)), (1, 12), (14, 1), (0, 0)]):
        struct.pack_into('<iI' if armhf else '<qQ', raw, 300 + i * (8 if armhf else 16), *row)
    return bytes(raw)


for hf in (False, True):
    for exe in (False, True):
        raw = binary(hf, exe)
        with patch.dict(census['loads'].__globals__, part=lambda _, start, end: raw[start:end]):
            got = census['loads']('fixture', armhf=hf)
            assert got == {'program': exe, 'needed': ['libdep.so.1'], 'soname': 'libgame.so'}, got
            assert not census['loads']('fixture', armhf=not hf)
    tree = ('100755 blob a\tports/demo/game.armhf\0'
            '100755 blob b\tports/demo/game.aarch64\0'
            '100755 blob c\tports/demo/gmloader\0'
            '100644 blob d\tports/demo/libs.armhf/liba.so.1\0'
            '100755 blob f\tports/demo/box86/box86\0'
            '100644 blob g\tports/demo/box86/x86/libgcc_s.so.1\0'
            '120000 blob e\tports/demo/liblink.so\0')
    with patch('subprocess.run') as run:
        run.return_value.stdout = tree.encode()
        found = census['candidates']('fixture', armhf=hf)
        assert set(found) == ({'a', 'c', 'd', 'f'} if hf else {'b', 'c'}), found
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for d, names in [('usr/lib', ['libonly64.so', 'libSDL2_net-2.0.so.0']), ('usr/lib32', ['libonly32.so'])]:
        (root / d).mkdir(parents=True)
        for name in names:
            (root / d / name).touch()
    assert census['image'](tmp, armhf=True) == {'libonly32.so'}
    assert census['image'](tmp) == {'libonly64.so', 'libSDL2_net-2.0.so.0'}
    files = [('game.armhf', dict(program=True, needed=['libown.so'], soname=None)),
             ('libs/libown.so', dict(program=False, needed=['libSDL2_net-2.0.so.0'], soname='libown.so'))]
    assert census['missing'](files, census['image'](tmp, armhf=True)) == {'libSDL2_net-2.0.so.0'}
print('portlibs census: 32-bit and 64-bit libraries stay separate, including indirect dependencies')


# A remote server may send the entire object or a shortened range.
# Neither is a successful read of a table at a nonzero offset.
def reply(body, status, span):
    stream = io.BytesIO(body)
    stream.status = status
    stream.headers = {'Content-Range': span}
    return stream


part = census['part']
url = 'https://example.invalid/unused'
with patch('urllib.request.urlopen') as fetch:
    fetch.return_value = reply(b'ELF', 206, 'bytes 0-2/3')
    assert part(url, 0, 4096) == b'ELF'
    fetch.return_value = reply(b'abc', 206, 'bytes 4096-4098/4200')
    assert part(url, 4096, 4099) == b'abc'
    for bad in (reply(b'abc', 200, ''), reply(b'abc', 206, 'bytes 0-2/4200'),
                reply(b'ab', 206, 'bytes 4096-4098/4200')):
        fetch.return_value = bad
        try:
            part(url, 4096, 4099)
        except OSError:
            pass
        else:
            raise AssertionError('unexpected range response accepted')
    fetch.side_effect = urllib.error.HTTPError(url, 416, 'range', {'Content-Range': 'bytes */0'}, None)
    assert part(url, 0, 4096) == b''
    try:
        part(url, 4096, 4099)
    except OSError:
        pass
    else:
        raise AssertionError('an out-of-bounds program table is not an empty file')

raw = bytearray(binary(True))
raw += bytes(5000 - len(raw)) + raw[52:52 + 3 * 32]
struct.pack_into('<I', raw, 28, 5000)
with patch.dict(census['loads'].__globals__, part=lambda _, a, b: raw[a:b]):
    assert census['loads']('fixture', armhf=True)['needed'] == ['libdep.so.1']
print('portlibs census: table offsets, empty files and HTTP ranges checked')

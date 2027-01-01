#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-farvid: a video of a server's through the launcher's window into the
player's reader, against a server of this script's own (127.0.0.1): what comes
out is the file, packet by packet, wherever its index is, when the network
stops in the middle, is slow, or the reader jumps; and a server with no parts,
a refusal, a STOP and a PLAY that comes late each end as they are to.

    tools/farvid-check.py build-native/farvid-check"""
import http.server
import os
import re
import subprocess
import sys
import tempfile
import threading
import time

HOW, ASKED, FILE = {}, [], {}


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *a): pass

    def do_GET(self):
        body = FILE[self.path]
        rng = re.fullmatch(r'bytes=(\d+)-', self.headers.get('Range', ''))
        at = int(rng[1]) if rng else 0
        ASKED.append(at)
        if self.headers.get('x-api-key') != 'a-key' or HOW.get('no'):
            self.send_response(HOW.get('no', 401)); self.send_header('Content-Length', '2'); self.end_headers(); self.wfile.write(b'{}'); return
        if HOW.get('parts') is False:
            at, rng = 0, None
        self.send_response(206 if rng else 200)
        self.send_header('Content-Length', str(len(body) - at))
        if rng:
            self.send_header('Content-Range', f'bytes {at}-{len(body) - 1}/{len(body)}')
        self.end_headers()
        end = len(body)
        if HOW.get('cut') and len(ASKED) <= HOW['cut']:
            end = min(end, at + 3_300_000)
        while at < end:
            if HOW.get('hang') and at >= HOW['hang']:
                time.sleep(3); return
            n = min(65536, end - at)
            try:
                self.wfile.write(body[at:at + n])
            except OSError:
                return
            at += n
            if HOW.get('rate'):
                time.sleep(n / HOW['rate'])
        self.close_connection = True


def main():
    prog = os.path.abspath(sys.argv[1])
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H)
    srv.daemon_threads = True
    srv.handle_error = lambda *a: None
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    bad = []
    with tempfile.TemporaryDirectory() as d:
        made = {}
        # Larger than the window (32 MB), and a small one, index first and last
        for name, more in (('front', ['-movflags', '+faststart']), ('end', [])):
            for size, rate in (('large', '16M'), ('small', '1500k')):
                p = f'{d}/{size}-{name}.mp4'
                subprocess.run(['ffmpeg', '-v', 'fatal', '-f', 'lavfi', '-i', 'testsrc2=d=30:s=640x360:r=25,noise=alls=60:allf=t',
                                '-f', 'lavfi', '-i', 'sine=d=30', '-c:v', 'mpeg4', '-b:v', rate, '-minrate', rate, '-maxrate', rate,
                                '-bufsize', rate, '-g', '25', '-c:a', 'aac', *more, p], check=True)
                FILE['/' + os.path.basename(p)] = open(p, 'rb').read()
                made[f'{size}-{name}'] = p

        def run(mode, name, want, also=None, **how):
            HOW.clear(); HOW.update(how); ASKED.clear()
            r = subprocess.run([prog, mode, f'http://127.0.0.1:{srv.server_port}/{name}.mp4', made[name]], capture_output=True, text=True, timeout=120)
            ok = r.returncode == 0 and re.fullmatch(want, r.stdout.strip()) and (not also or also(r))
            what = f'{mode} {name} {how or ""}: {r.stdout.strip()} ({len(ASKED)} requests)'
            print(('ok   ' if ok else 'FAIL ') + what)
            if not ok:
                bad.append(what); print(r.stderr)

        same = r'same, .*'
        assert len(FILE['/large-end.mp4']) > 45 << 20, len(FILE['/large-end.mp4'])
        run('whole', 'small-front', same, lambda r: len(ASKED) == 1)
        run('whole', 'large-front', same, lambda r: len(ASKED) <= 6)
        run('whole', 'large-end', same, lambda r: len(ASKED) <= 12)
        run('whole', 'large-front', same, cut=4)
        run('whole', 'large-end', same, cut=4)
        run('whole', 'small-end', same, rate=3_000_000)
        run('moved', 'large-front', same, lambda r: len(ASKED) >= 4)
        run('seek', 'large-front', same)
        run('seek', 'large-end', same)
        run('seek', 'small-end', same)
        run('asks', 'small-front', same)
        for kept, dist in ((8, 28), (2, 32), (24, 12), (20, 20), (0, 60), (24, 100)):
            run(f'apart{kept},{dist}', 'large-front', r'settled, (2[2-9]|[3-9]\d|1\d\d) blocks before each, short 0', lambda r: len(ASKED) <= 12)
        run('jumps', 'large-front', r'each came, the longest after [012]\.\d+ s', lambda r: len(ASKED) <= 60)
        run('stop', 'large-front', r'ended after 0\.\d+ s', rate=400_000)
        run('close', 'large-front', r'ended after [012]\.\d+ s', rate=400_000)
        run('refused', 'small-front', r'ended, state 3, after 0\.\d+ s', no=404)
        run('refused', 'large-end', r'ended, state 3, after \d\.\d+ s', parts=False)
        run('late', 'small-front', 'ended')
        run('short', 'small-front', r'short 1, then 0 after \d\.\d s', rate=700_000)
    if bad:
        sys.exit(f'check-farvid: {len(bad)} wrong')
    print('ok: a server\'s video reads as the file it is')


main()

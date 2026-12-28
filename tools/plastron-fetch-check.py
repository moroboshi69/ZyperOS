#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""plastron's one download (plastron/scripts/fetch.sh), over a server of this
check's own: one that refuses for a moment is asked again, one that goes on
refusing ends the script with one line that names the address, and nothing
half is left. And the scripts an RG35XX SP image runs, and its kernel's, all
download with it. Needs GNU wget, as the builder has."""
import http.server
import re
import shutil
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPTS = ROOT / 'plastron/scripts'
fails = 0
asked = {}


def check(ok, what):
    global fails
    fails += not ok
    print(f'  {"ok  " if ok else "FAIL"} {what}')


class Server(http.server.BaseHTTPRequestHandler):
    """/CODE/N/name: CODE for the first N times it is asked, then the file"""
    def do_GET(self):
        asked[self.path] = n = asked.get(self.path, 0) + 1
        code, times = (int(x) for x in self.path.split('/')[1:3])
        body = b'the file\n' if n > times else b'refused\n'
        self.send_response(200 if n > times else code)
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


def fetch(tmp, url):
    """rc, what it said, the files it left"""
    shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir()
    r = subprocess.run(['sh', '-c', 'set -eu; . "$1"; plastron_fetch the-build "$2" "$3"; echo "went on"', 'sh',
                        str(SCRIPTS / 'fetch.sh'), str(tmp / 'f'), url],
                       env={'PATH': '/usr/local/bin:/usr/bin:/bin:/opt/homebrew/bin', 'FETCH_WAIT': '1', 'LC_ALL': 'C'},
                       capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout, r.stderr, {p.name: p.read_text() for p in tmp.iterdir()}


def main():
    for name in ('build-rg35xxsp-kernel.sh', 'fetch-rg35xxsp-panels.sh',
                 '../buildroot/board/rg35xxsp/release-sources.sh'):
        text = (SCRIPTS / name).read_text()
        code = '\n'.join(l for l in text.splitlines() if not l.lstrip().startswith('#'))
        check('plastron_fetch ' in code and not re.search(r'\b(wget|curl)\b', code) and
              re.search(r'^\. .*fetch\.sh"?$', code, re.M) is not None,
              f'{Path(name).name} downloads with fetch.sh alone')
    if not shutil.which('wget'):
        print('skipped: the downloads, no GNU wget here (the builder has it)')
        return 1 if fails else 0
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Server)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    at = f'http://127.0.0.1:{server.server_port}'
    top = Path(tempfile.mkdtemp(prefix='zyperos-fetch-'))
    try:
        for code in (403, 503):
            rc, out, err, left = fetch(top / 'd', f'{at}/{code}/2/fw')
            check(rc == 0 and left == {'f': 'the file\n'} and out == 'went on\n' and not err and asked[f'/{code}/2/fw'] == 3,
                  f'{code} twice, then the file: it is there, asked three times ({rc}, {left}, {err.strip()})')
        rc, out, err, left = fetch(top / 'd', f'{at}/403/99/fw')
        check(rc == 1 and not left and not out and asked['/403/99/fw'] == 4,
              f'403 each time: the script ends after four, and leaves nothing ({rc}, {left}, {asked["/403/99/fw"]})')
        check(err.count('\n') == 1 and err.startswith(f'the-build: could not download {at}/403/99/fw: ') and '403 Forbidden' in err,
              f'with one line: whose it is, the address, the answer ({err.strip()})')
        dead = http.server.HTTPServer(('127.0.0.1', 0), Server)
        port = dead.server_port
        dead.server_close()
        rc, out, err, left = fetch(top / 'd', f'http://127.0.0.1:{port}/fw')
        check(rc == 1 and not left and err.count('\n') == 1 and 'refused' in err,
              f'no server at all: one line too ({err.strip()})')
        rc, out, err, left = fetch(top / 'd', f'{at}/404/99/fw')
        check(rc == 1 and not left and asked['/404/99/fw'] == 1 and '404' in err,
              f'a file that is not there is asked for once ({asked["/404/99/fw"]}, {err.strip()})')
    finally:
        server.shutdown()
        shutil.rmtree(top, ignore_errors=True)
    print('plastron-fetch: ' + (f'{fails} failed' if fails else 'ok'))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())

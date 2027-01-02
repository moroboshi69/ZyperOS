#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The launcher's one request for the guest's page (src/zypernet/launcher/page.c),
with a site on loopback that is there, is not, sends on to another one, is
silent, or has a certificate of its own making."""
import contextlib
import http.server
import os
from pathlib import Path
import ssl
import subprocess
import sys
import tempfile
import threading
import time

BIN = Path(sys.argv[1]).resolve()


@contextlib.contextmanager
def site(status=200, where=None, wait=0, cert=None):
    seen = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            seen.append((self.command, self.path, dict(self.headers)))
            time.sleep(wait)
            with contextlib.suppress(ConnectionError):
                self.send_response(status)
                if where: self.send_header('Location', where)
                self.send_header('Content-Length', '4')
                self.end_headers()
                self.wfile.write(b'page')

        def log_message(self, *args): pass

    class Server(http.server.ThreadingHTTPServer):
        daemon_threads = True
        def handle_error(self, *args): pass         # a hello that ends at our certificate

    s = Server(('127.0.0.1', 0), Handler)
    if cert:
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.minimum_version = ssl.TLSVersion.TLSv1_2
        tls.load_cert_chain(cert)
        s.socket = tls.wrap_socket(s.socket, server_side=True)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    try: yield f"{'https' if cert else 'http'}://127.0.0.1:{s.server_port}/play/#", seen
    finally:
        s.shutdown()
        s.server_close()


def ask(url, *more):
    with tempfile.TemporaryDirectory(prefix='zn-page-') as d:
        began = time.monotonic()
        p = subprocess.run([BIN, d, *more], env={**os.environ, 'ZN_TEST_PAGE': url, 'TMPDIR': d}, capture_output=True, text=True, timeout=20)
        assert p.returncode in (0, 1) and not os.listdir(d), (p.returncode, p.stderr, os.listdir(d))
        return p.stdout.strip(), time.monotonic() - began, p.stderr


with site() as (url, seen):
    assert ask(url)[0] == 'there'
    (method, path, headers), = seen                 # one request
    agent = headers.pop('User-Agent')
    assert (method, path) == ('GET', '/play/') and agent.startswith('ZyperOS/') and agent.endswith(')'), (method, path, agent)
    headers.pop('Host')
    assert headers == {'Accept': 'text/html'}, headers      # and nothing else in it
    with site(302, url) as (away, first):
        assert ask(away)[0] == 'no' and len(first) == 1 and len(seen) == 1, 'another site\'s answer'
for status in (204, 404, 500):
    with site(status) as (url, seen):
        assert ask(url)[0] == 'no' and len(seen) == 1, status
assert ask('http://127.0.0.1:1/play/#')[0] == 'no'
with site(wait=5) as (url, seen):
    said, took, log = ask(url)                      # its time is up, a second here
    assert said == 'no' and ': 0 in 1' in log, (said, log)
    said, took, log = ask(url, 'end')               # the player left before
    assert said == 'no' and took < 1 and not log, (said, took, log)
with tempfile.TemporaryDirectory() as d:
    pem = Path(d) / 'own.pem'
    made = subprocess.run(['openssl', 'req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:prime256v1', '-nodes', '-days', '2',
                           '-subj', '/CN=127.0.0.1', '-addext', 'subjectAltName=IP:127.0.0.1', '-keyout', pem, '-out', pem.with_suffix('.crt')],
                          capture_output=True)
    if made.returncode: print('skipped: a certificate of its own making, openssl required')
    else:
        pem.write_bytes(pem.read_bytes() + pem.with_suffix('.crt').read_bytes())
        with site(cert=pem) as (url, seen):
            assert ask(url)[0] == 'no' and not seen, 'a certificate that nobody signed'
print('zypernet guest page: ok')

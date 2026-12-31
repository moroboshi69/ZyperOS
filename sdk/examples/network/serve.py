#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A small server on this computer, to try Network with no internet and to
see each of its states.

    python3 serve.py                 serves until Ctrl-C, and prints its address
    python3 serve.py --slow 5        every answer comes 5 seconds late
    python3 serve.py --port 8017     on that port (any free one unless said)
    python3 serve.py --log FILE      each request's path, a line each, into FILE

Give the app the address it prints (Details > Change Address, or the file
`address` in the app's own folder, build/data under `zyper run`):

    /hello.txt    a short text: the answer
    /moved        a server that has moved to HTTPS: sent on to an https:// address
    /missing      404: an answer that is no text
    /silent       takes the request and never answers: the time-out

With --slow the answer is late and the app says so after 3 seconds; over
10 it gives up. An address nothing listens at (another port) is "Nothing
answers". It needs Python alone.
"""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import argparse
import sys
import time

TEXT = ('Hello from the network.\n'
        'This text came over a socket, on a thread of the app\'s own, while every frame was drawn.\n')


class Handler(BaseHTTPRequestHandler):
    slow = 0
    log = None

    def do_GET(self):
        if self.log:
            with open(self.log, 'a') as log:
                log.write(self.path + '\n')
        time.sleep(self.slow)
        if self.path == '/silent':
            time.sleep(3600)
        elif self.path == '/moved':
            self.send_response(301)
            self.send_header('Location', 'https://example.com/hello.txt')
            self.end_headers()
        elif self.path == '/hello.txt':
            body = TEXT.encode('utf-8')
            self.send_response(200)
            self.send_header('Content-Type', 'text/plain; charset=utf-8')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        else:
            self.send_error(404)

    def log_message(self, *args):
        pass


def main():
    parser = argparse.ArgumentParser(description='A small server to try Network with.')
    parser.add_argument('--port', type=int, default=0)
    parser.add_argument('--slow', type=float, default=0, metavar='SECONDS')
    parser.add_argument('--log', metavar='FILE')
    args = parser.parse_args()
    Handler.slow = args.slow
    Handler.log = args.log
    server = ThreadingHTTPServer(('127.0.0.1', args.port), Handler)
    server.daemon_threads = True
    print('http://127.0.0.1:%d/hello.txt' % server.server_address[1], flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == '__main__':
    sys.exit(main())

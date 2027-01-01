#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run the real launcher socket tests with an isolated loopback relay."""
import os
from pathlib import Path
import select
import subprocess
import sys

relay = Path(__file__).with_name("relay.py")
with subprocess.Popen([sys.executable, "-B", relay, "--port", "0"], stdout=subprocess.PIPE) as server:
    try:
        assert select.select([server.stdout], [], [], 10)[0]
        state, port = server.stdout.readline().decode().split()
        assert state == "LISTENING" and 0 < int(port) <= 65535
        env = dict(os.environ, ZN_TEST_RELAY="127.0.0.1:" + port)
        subprocess.run(sys.argv[1:], env=env, timeout=150, check=True)
    finally:
        server.terminate()

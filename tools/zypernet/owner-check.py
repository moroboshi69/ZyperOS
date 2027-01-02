#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Everything between two players goes through ZyperNet (src/zypernet), and no
other source opens a connection for it, serves the guest's page or makes its
PIN. This reads the sources and says each place that does one of them outside
ZyperNet and is not in the lists here, which say what each one is for:

  - a socket of the IP network, and a connection of TLS or SCTP. In the
    launcher's multiplayer screens, in Diatom and in the patches of the cores
    there is none at all: they get what ZyperNet made
  - a page's server (httpd_start), a WebSocket, and the guest page's address
  - a number of four digits out of random bytes
  - ZyperNet's own headers: the rest of ZyperOS includes the launcher's side of
    it and the few that say what is shared, and never the door, the page, the
    peer or the room

A place here that is gone is said too, so the lists stay true. A share of the
screen, a TV, File Transfer, Share Games, Sync and the look for a photo server
are no multiplayer, and have their own.

Before that it puts one of each in by itself, in memory, and fails unless each
is found, in the right file.

Usage: owner-check.py"""
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
ZN = 'src/zypernet/'

# One that is not multiplayer: how often, and what for
SOCKETS = {
    'src/cablefresh.c': (1, "a word to the cable's other end, so it asks for its address again"),
    'src/captivedns.c': (1, "the names a phone asks for on the handheld's hotspot, for every page"),
    'src/httpd.c': (1, 'the server of every page, this launcher\'s and the programs\''),
    'src/immichfind.c': (1, 'the look for an Immich server'),
    'src/link_screen.c': (1, "desk mode: which address leads to another computer's; nothing is sent"),
    'src/mdns.c': (1, 'zyperos.local'),
    'src/meshd.c': (1, 'the private network'),
    'src/share.c': (2, 'Share Games'),
    'src/sharefront.c': (1, "Share Screen's port 80"),
    'src/stapi.c': (1, "Sync's program"),
    'src/syncd.c': (1, 'the look for handhelds to sync with'),
    'src/tvfind.c': (1, 'the look for a TV'),
    'src/zycast/castlink.c': (1, 'Watch on TV'),
    'src/zycast/main.c': (1, 'Watch on TV'),
    'src/zystream/channel.c': (1, 'Share Screen'),
    'src/zystream/main.c': (1, 'Share Screen'),
}
# An ioctl() needs a socket of any kind: these ask an interface for its state
ASKS = ('src/device/', 'src/hotend.c')
SERVERS = {
    'src/filelink.c': (1, "Album's Send to Phone"),
    'src/hare.c': (1, 'File Transfer'),
    'src/httpd.c': (4, 'the server itself'),
    'src/httpd.h': (3, 'the server itself'),
    'src/zystream/main.c': (1, 'Share Screen'),
}
PAGE = {
    'src/localaddress.h': (1, 'the addresses that a screen shows with a name'),
    'src/multiplayer_screen.c': (4, 'the posed addresses of the pictures'),
    'src/webtheme.c': (1, "the head of the theme's file, which says where its names are listed"),
    'src/zystream/main.c': (1, "the files that Share Screen's page has in common with it"),
}
DIGITS = {
    'src/ownnet_code.c': (1, "the code of the handheld's own network, which is its password"),
}
SHARED = {'capture.h', 'compare.h', 'gameshare.h', 'n64.h', 'profiles.h', 'rate.h', 'zypernet.h'}
# What has no socket of the IP network, whatever the lists say
NONE = re.compile(r'src/multiplayer|src/link(panel|steps)|diatom/|mk/patches/')

SOCKET = re.compile(r'\bsocket\s*\(\s*(?!AF_UNIX\b|AF_LOCAL\b|AF_NETLINK\b|AF_PACKET\b|AF_ALG\b|PF_UNIX\b)[A-Za-z_]|'
                    r'\b(?:getaddrinfo|SSL_connect|SSL_accept|usrsctp_socket)\s*\(')
SERVER = re.compile(r'\bhttpd_start(?:_on)?\s*\(|\bhttpd_reply_upgrade\s*\(')
GUEST = re.compile(r'"[^"\n]*(?:/play/|play/ws|web/play)[^"\n]*"')
DIGIT = re.compile(r'%\s*10000[uUlL]*\b')
HEADER = re.compile(r'^\s*#\s*include\s*"(?:[^"]*/)?zypernet/([^"]+)"', re.M)
COMMENT = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*.*?\*/|//[^\n]*', re.S)


def code(text):
    """Without its comments; the lines stay"""
    return COMMENT.sub(lambda m: m[0] if m[0][0] in '"\'' else re.sub(r'[^\n]', ' ', m[0]), text)


def added(text):
    """What a patch puts in, without its comments. A comment can begin in a
    line that the patch leaves as it is, so those are read too"""
    lines = text.split('\n')
    new = code('\n'.join(l[1:] if l[:1] in ('+', ' ') and not l.startswith('+++') else '' for l in lines)).split('\n')
    return '\n'.join(n if l.startswith('+') else '' for l, n in zip(lines, new))


def sources():
    out = subprocess.run(['git', 'ls-files', '--cached', '--others', '--exclude-standard', '-z',
                          'src', 'diatom/src', 'mk/patches'], cwd=ROOT, capture_output=True, check=True).stdout
    names = [n for n in out.decode().split('\0') if re.search(r'\.(?:c|h|inc|patch|cpp|m)$', n)]
    return {n: (ROOT / n).read_text(errors='replace') for n in names
            if not n.startswith(ZN) and (ROOT / n).is_file()}


def look(name, text):
    """Each place of one source that is not ZyperNet's and has no reason here"""
    text = added(text) if name.endswith('.patch') else code(text)
    bad = []
    none = NONE.match(name)
    for pattern, allowed, what in (
            (SOCKET, {} if none else SOCKETS, 'a connection here: ZyperNet makes them' if none else "a connection that is not ZyperNet's"),
            (SERVER, SERVERS, "a server that is not ZyperNet's"),
            (GUEST, PAGE, "the guest's page"),
            (DIGIT, DIGITS, 'a code of four digits')):
        if pattern is SOCKET and name.startswith(ASKS): continue
        lines = [text.count('\n', 0, m.start()) + 1 for m in pattern.finditer(text)]
        known = allowed.get(name, (0,))[0]
        if len(lines) > known:
            bad.append(f'{name}:{lines[-1]}: {what}' + (f' ({len(lines)}, and {known} known)' if known else ''))
        elif len(lines) < known:
            bad.append(f'{name}: {what}: {len(lines)}, and {known} in tools/zypernet/owner-check.py')
    for m in HEADER.finditer(text):
        if m[1] not in SHARED and not m[1].startswith('launcher/'):
            bad.append(f"{name}:{text.count(chr(10), 0, m.start()) + 1}: {ZN}{m[1]} is ZyperNet's own")
    return bad


def gone(files):
    return [f'{n} is gone: take it out of tools/zypernet/owner-check.py'
            for t in (SOCKETS, SERVERS, PAGE, DIGITS) for n in t if n not in files]


# One of each, in a file that has none or has its known number already
PLANTS = (
    ('src/multiplayer_screen.c', 'int fd = socket(AF_INET, SOCK_STREAM, 0);', 'ZyperNet makes them'),
    ('src/multiplayer_new.c', 'SSL *s; SSL_connect(s);', 'ZyperNet makes them'),
    ('src/linkpanel.c', 'int fd = socket(family, SOCK_DGRAM, 0);', 'ZyperNet makes them'),
    ('src/link_screen.c', 'int fd = socket(AF_INET6, SOCK_STREAM, 0);', "not ZyperNet's"),
    ('src/share.c', 'int fd = socket(PF_INET, SOCK_STREAM, 0);', "not ZyperNet's"),
    ('src/player.c', 'int fd = socket (\n\tAF_INET, SOCK_DGRAM, 0);', "not ZyperNet's"),
    ('diatom/src/netplay.c', 'int fd = socket(AF_INET, SOCK_STREAM, 0);', 'ZyperNet makes them'),
    ('mk/patches/gambatte-link.patch', '\n+\tgetaddrinfo(host, port, &hints, &all);\n', 'ZyperNet makes them'),
    ('src/multiplayer_local.c', 'httpd_start_on(ip, ports, 1);', "a server"),
    ('src/quick.c', 'httpd_reply_upgrade(r, NULL, took, NULL);', "a server"),
    ('src/sharefront.c', 'const char *to = "http://10.42.1.1/play/";', "the guest's page"),
    ('src/multiplayer_screen.c', 'snprintf(s->pin, 5, "%04u", n % 10000u);', 'a code of four digits'),
    ('src/browserpin.c', 'snprintf(pin, 5, "%04u", n % 10000);', 'a code of four digits'),
    ('src/main.c', '#include "zypernet/door.h"', "ZyperNet's own"),
    ('diatom/src/guest.c', '#include "../../src/zypernet/web.h"', "ZyperNet's own"),
)


def main():
    files = sources()
    for name, text, what in PLANTS:
        said = look(name, files.get(name, '') + '\n' + text + '\n')
        if not any(b.startswith(name + ':') and what in b for b in said):
            sys.exit(f'owner-check: "{text.strip()}" in {name} was not found')
    # Words about a socket are no socket, and a place in the lists that is gone is said
    if look('src/words.c', '/* socket(AF_INET, SOCK_STREAM, 0) and "/play/" */\nint a; // % 10000\n'):
        sys.exit('owner-check: a comment was taken for code')
    if not look('src/mdns.c', 'int a;\n') or not gone({n: '' for n in files if n != 'src/mdns.c'}):
        sys.exit('owner-check: a place that is gone was not said')
    bad = gone(files)
    for name, text in files.items(): bad += look(name, text)
    for b in bad: print('  ' + b)
    if bad: sys.exit(f'zypernet owner: {len(bad)} place(s) outside {ZN} (tools/zypernet/owner-check.py)')
    print(f'zypernet owner: {len(files)} sources, and each connection, page and PIN between players is in {ZN}; '
          f'{len(PLANTS)} planted ones found')


if __name__ == '__main__':
    main()

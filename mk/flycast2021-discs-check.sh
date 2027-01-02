#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The discs that an .m3u names go into the Dreamcast's drive, however the list
# was made: on Windows, with a byte order mark, with blanks around a name
# (tools/flycast2021-discs-check.c, on empty disc images it makes). The core
# without mk/patches/flycast2021-m3u-lines.patch fails it. Some seconds.
#
#   sh mk/flycast2021-discs-check.sh core.so
#
# mk/build-flycast2021.sh runs it on the core it builds. Docker: the image
# that script builds the core in. No BIOS and no game.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SO=${1:?usage: $0 core.so}
case $SO in /*) ;; *) SO=$PWD/$SO ;; esac
echo "the discs of $(basename "$SO")'s lists"
docker run --rm --network none --shm-size 256m --platform linux/arm64 -v "$ROOT:/src:ro" -v "$SO:/core.so:ro" zyperos-flycast2021 bash -c '
gcc -std=gnu11 -O1 -Wall -Wextra -Werror -I/src/diatom/src -o /tmp/check /src/tools/flycast2021-discs-check.c -ldl &&
mkdir /tmp/discs && timeout 120 /tmp/check /core.so /tmp/discs'

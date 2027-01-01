#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
set -eu
here=$(CDPATH='' cd "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd "$here/../../../.." && pwd)
# Native ARM64 runs inside an isolated container. Only the two ends of
# a local pipe cross this boundary. No emulator, ROM or room is public.
node "$here/mixed.cjs" "$1" "$2" docker run --pull=never --rm -i \
    --network=none --read-only --user=1000:1000 --tmpfs=/tmp:rw,exec,nosuid \
    -v "$root/diatom/src/libretro.h:/probe/libretro.h:ro" \
    -v "$here/native.c:/probe/native.c:ro" -v "$2:/probe/association.nds:ro" \
    -v "$3:/probe/dsperate_libretro.so:ro" -w /probe --entrypoint=/bin/sh \
    "${ZYPERNET_DS_IMAGE:-zyperos-ubuntu-ci:e1f89d9ab0ee}" -ec '
    cc -O2 -Wall -Wextra -Werror -o /tmp/host native.c /probe/dsperate_libretro.so -pthread -Wl,-rpath,/probe
    exec /tmp/host /probe/association.nds'

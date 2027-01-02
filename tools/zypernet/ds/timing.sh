#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Example: sh tools/zypernet/ds/timing.sh --runs 3 --skew-ms 0 8 13 natural
# Requires the existing offline ARM64 CI image and the built DS adapter.
set -eu
root=$(CDPATH='' cd "$(dirname "$0")/../../.." && pwd)
core=${ZYPERNET_DS:-${ZYPEROS_VENDOR:-$root/vendor}/cores/dsperate_zypernet_libretro.so}
image=${ZYPERNET_DS_IMAGE:-zyperos-ubuntu-ci:e1f89d9ab0ee}
[ -f "$core" ] || { echo "Missing $core" >&2; exit 1; }
# Set ZYPERNET_DS_CPUS to an available CPU list (for example 0-3).
# The default retains the normal container affinity.
docker run ${ZYPERNET_DS_CPUS:+--cpuset-cpus="$ZYPERNET_DS_CPUS"} --pull=never --rm --network=none --platform=linux/arm64 --read-only \
    --user=1000:1000 --tmpfs=/tmp:rw,exec,nosuid -w /code \
    -v "$root/tools/zypernet:/code/tools/zypernet:ro" -v "$root/src:/code/src:ro" \
    -v "$root/diatom/src:/code/diatom/src:ro" -v "$root/diatom/include:/code/diatom/include:ro" \
    -v "$root/diatom/port:/code/diatom/port:ro" \
    -v "$root/mk/zypernet.mk:/code/mk/zypernet.mk:ro" -v "$root/mk/zypernet-host.mk:/code/mk/zypernet-host.mk:ro" \
    -v "$core:/probe/dsperate_libretro.so:ro" --entrypoint=/bin/sh "$image" -ec '
        make -s -f mk/zypernet-host.mk ZN_OUT=/tmp /tmp/zypernet
        cc -std=gnu11 -O2 -Wall -Wextra -Werror -Idiatom/src tools/zypernet/ds/web/native.c \
            /probe/dsperate_libretro.so -pthread -Wl,-rpath,/probe -o /tmp/native
        exec python3 -B tools/zypernet/ds/timing.py --broker /tmp/zypernet \
            --native /tmp/native --core /probe/dsperate_libretro.so "$@"
    ' check "$@"

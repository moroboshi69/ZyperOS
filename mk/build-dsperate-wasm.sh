#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# sh mk/build-dsperate-wasm.sh [--missing] [destination_directory]
# The exact host toolchain and an offline build are in tools/zypernet/ds/web/README.md.
set -eu
root=$(CDPATH='' cd "$(dirname "$0")/.." && pwd)
ds=$root/tools/zypernet/ds
web=$ds/web
vendor=${ZYPEROS_VENDOR:-$root/vendor}
only_missing=
if [ "${1:-}" = --missing ]; then only_missing=1; shift; fi
dest=${1:-$vendor/zypernet}
pin=ecb27c96a80dd2c4bf31a0316f9eef9354d73e04
src_sha=7cf3eefc3acb325629026afccc338f9e7a38b688b229833ff444f1a53d4514d8
js_sha=12a75e8e3fa2cf139e5da7a3bcb74486500f2afa9c4f092aae4d4df0d7ac4e5f
wasm_sha=9993833350e93420f544feaba7e87843b025940aa7bd1d79a7b7158a91953c4f
checksum() {
    if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1
}
verify() {
    [ -f "$1/ds.js" ] && [ -f "$1/ds.wasm" ] &&
    [ "$(checksum "$1/ds.js")" = "$js_sha" ] &&
    [ "$(checksum "$1/ds.wasm")" = "$wasm_sha" ]
}
if [ "$only_missing" ] && verify "$dest"; then exit 0; fi
for tool in emcc em++ emcmake cmake ninja node; do
    command -v "$tool" >/dev/null || { echo "Missing $tool for DS WebAssembly" >&2; exit 1; }
done
# Homebrew's emcmake can call the underlying compiler scripts directly.
# Those scripts then miss the Python path set by its normal shell wrappers.
python_ok=
for py in "${EMSDK_PYTHON:-python3}" python3.15 python3.14 python3.13 python3.12 python3.11 python3.10; do
    if "$py" -c 'import sys; sys.exit(sys.version_info < (3, 10))' 2>/dev/null; then
        EMSDK_PYTHON=$(command -v "$py")
        export EMSDK_PYTHON
        python_ok=1
        break
    fi
done
[ "$python_ok" ] || { echo 'DS WebAssembly needs Python 3.10 or later' >&2; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/ds-wasm.XXXXXXXX")
on_exit() {
    exit_rc=$?
    rm -rf "$work"
    [ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
    exit "$exit_rc"
}
trap on_exit EXIT
trap 'exit 1' INT TERM HUP
archive=${DSPERATE_ARCHIVE:-}
if [ ! "$archive" ]; then
    archive=$work/ds.tgz
    curl -fLsS --retry 2 "https://codeload.github.com/beebono/DSperate/tar.gz/$pin" -o "$archive"
fi
[ "$(checksum "$archive")" = "$src_sha" ] || { echo 'Unexpected DSperate archive' >&2; exit 1; }
mkdir -p "$work/src" "$work/test"
tar -xzf "$archive" -C "$work/src" --strip-components=1
"$EMSDK_PYTHON" "$web/prepare.py" "$work/src" "$ds/radio.h" "$work/radio-web.h"
emcmake cmake -S "$work/src" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DDSPERATE_JIT=OFF -DDSPERATE_NEON=OFF -DDSPERATE_TESTS=OFF -DDSPERATE_HEADLESS=OFF \
    -DDSPERATE_SDL=OFF -DDSPERATE_WAYLAND=OFF -DDSPERATE_CHEEVOS=OFF -DDSPERATE_NET=OFF \
    -DDSPERATE_GLES=OFF -DDSPERATE_VULKAN=OFF -DDSPERATE_PGO=off
cmake --build "$work/build" -j "${JOBS:-4}" --target dsperate_core
emcc -O3 -flto=thin -c "$root/src/cableid.c" -o "$work/digest.o"
link_core() {
    dir=$1
    exports=$2
    shift 2
    em++ -std=c++17 -O3 -flto=thin -I"$work" -I"$work/src/src" "$web/host.cpp" "$work/digest.o" \
        "$work/build/src/core/libdsperate_core.a" -sMODULARIZE=1 -sEXPORT_NAME=DSCore \
        -sENVIRONMENT=web,worker,node -sFILESYSTEM=0 -sALLOW_MEMORY_GROWTH=1 \
        -sSTACK_SIZE=2097152 -sINITIAL_MEMORY=33554432 -sMAXIMUM_MEMORY=1073741824 \
        -sABORTING_MALLOC=0 -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32,HEAP16 \
        "-sEXPORTED_FUNCTIONS=_malloc,_free,_ds_start,_ds_stop,_ds_run,_ds_slice,_ds_picture,_ds_audio,_ds_samples,_ds_receive,_ds_rate,_ds_fps,_cableid_sha256$exports" \
        "$@" -o "$dir/ds.js"
}
link_core "$work" ""
{
    echo '/*! ZyperNet DS browser host and SHA-256 support, GPL-3.0-only.'
    echo "DSperate $pin, GPL-3.0-or-later. DSperate contributors."
    cat "$work/src/src/core/bios/LICENSE.freebios"
    echo '*/'
    cat "$work/ds.js"
} > "$work/credited.js"
mv "$work/credited.js" "$work/ds.js"
"$EMSDK_PYTHON" "$web/display.py" "$work/display.nds"
"$EMSDK_PYTHON" "$ds/rom.py" "$work/radio.nds"
node "$web/check.cjs" "$work/ds.js" "$work/display.nds" "$work/radio.nds"
if [ -n "${ZN_DS_NATIVE:-}" ]; then
    link_core "$work/test" ",_ds_probe" -DZN_DS_TEST
    "$EMSDK_PYTHON" "$ds/rom.py" "$work/association.nds" --associate
    sh "$web/mixed.sh" "$work/test/ds.js" "$work/association.nds" "$ZN_DS_NATIVE"
fi
echo "ds.js $(checksum "$work/ds.js")"
echo "ds.wasm $(checksum "$work/ds.wasm")"
verify "$work" || { echo 'Unrecognized DS browser build. Check the pinned toolchain.' >&2; exit 1; }
mkdir -p "$dest"
cp "$work/ds.js" "$work/ds.wasm" "$dest/"
verify "$dest"
DONE=1

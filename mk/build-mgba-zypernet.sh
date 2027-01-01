#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build only the two-board core. The ordinary mgba_libretro.so and its
# configuration, saves and resume formats are independent of this build.
# Usage: sh mk/build-mgba-zypernet.sh [--missing] [destination.so]
set -eu
root=$(CDPATH='' cd "$(dirname "$0")/.." && pwd)
SHA=f645ebae0c535e3a6ece699a09428d36e46d9f0d9658f0156714c464978ed1ac
vendor=${ZYPEROS_VENDOR:-$root/vendor}
missing=
if [ "${1:-}" = --missing ]; then missing=1; shift; fi
out=${1:-"$vendor/cores/mgba_zypernet_libretro.so"}
checksum() {
    if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1
}
if [ -n "$missing" ]; then
    if [ -f "$out" ] && [ "$(checksum "$out")" = "$SHA" ]; then exit 0; fi
    echo "build-mgba-zypernet: $vendor/cores lacks mgba_zypernet; building it now"
fi
work=$(mktemp -d "${TMPDIR:-/tmp}/mgba-zypernet.XXXXXXXX")
on_exit() {
    exit_rc=$?
    rm -rf "$work"
    [ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
    exit "$exit_rc"
}
trap on_exit EXIT
trap 'exit 1' INT TERM HUP

# Same libretro/mgba pin and upstream fixes as build-mgba-bridge.sh.
# The two-board adapter does not load or persist any saves or states.
fetch() {
    curl -fLsS --retry 2 "$1" -o "$work/$2"
    [ "$(checksum "$work/$2")" = "$3" ] || { echo "Wrong checksum for $2" >&2; exit 1; }
}
fetch https://codeload.github.com/libretro/mgba/tar.gz/e31759b24e7a4e3899285ff720d7b573ac328ae7 \
    source.tgz 396d749cce8fe3358b29cbb1db479b1816a151bd688ee45b1d241503cbc40243
fetch https://github.com/mgba-emu/mgba/commit/543a197582c30364584d773a974d7f991892fa43.patch \
    mbc.patch d4d09b2238257d0a40c0ea8b17579ce5aa01076f1c40729477c9e62dcce82078
fetch https://github.com/mgba-emu/mgba/commit/685023e05d90d87050fb357f46f7bd2d907083f5.patch \
    audio.patch 4cc6eddc34a1b35ad835802b7b9c820b2b0045502f5678918bd798d5f0113859
fetch https://github.com/mgba-emu/mgba/commit/8485192285a42e8c4d68c0d372ef9c1b6008d80a.patch \
    rtc.patch 0c29aa8350e7cf1818e9d0099ec0f9e9eb810e461ecd1e74f5764cac2c3c47ca
mkdir "$work/src"
tar -xzf "$work/source.tgz" -C "$work/src" --strip-components 1
(
    cd "$work/src"
    git apply --include=src/gb/mbc.c ../mbc.patch
    git apply ../audio.patch ../rtc.patch
    # The bridge image has only a C cross compiler. A cartridge's RTC
    # uses UTC on both peers, regardless of the user's local time zone.
    perl -pi -e 's/^project\(mGBA\)$/project(mGBA C)/' CMakeLists.txt
    perl -pi -e 's/localtime_r\(&t, &date\);/gmtime_r(\&t, \&date);/' src/gba/cart/gpio.c
    grep -q '^project(mGBA C)$' CMakeLists.txt
    grep -q 'gmtime_r(&t, &date);' src/gba/cart/gpio.c
    # The libretro CMake target takes *.c from this directory, but omits
    # both serial drivers by default. Use the native implementations.
    cp src/gb/sio/lockstep.c src/platform/libretro/zypernet-gb-lockstep.c
    cp src/gba/sio/lockstep.c src/platform/libretro/zypernet-lockstep.c
    cp "$root/tools/zypernet/gba/core.c" src/platform/libretro/libretro.c
)
if [ "$(docker image inspect --format '{{.Architecture}}' mgba-xbuild 2>/dev/null)" != arm64 ]; then
    docker build --platform linux/arm64 -q -f "$root/mk/mgba-bridge.Dockerfile" -t mgba-xbuild "$root/mk"
fi
docker run --rm --platform linux/arm64 --network none -v "$work/src:/src" mgba-xbuild sh -ec '
    cmake -S /src -B /src/bl -DBUILD_LIBRETRO=ON -DSKIP_LIBRARY=ON -DM_CORE_GB=ON \
      -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
      -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_C_FLAGS="-D_FORTIFY_SOURCE=2 -fstack-protector-strong -O2 -fwrapv" \
      -DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=ON -DZLIB_LIBRARIES=zlibstatic \
      -DUSE_FFMPEG=OFF -DUSE_PNG=OFF -DUSE_LIBZIP=OFF -DUSE_SQLITE3=OFF \
      -DUSE_ELF=OFF -DUSE_EPOXY=OFF -DUSE_DISCORD_RPC=OFF -DUSE_LZMA=OFF \
      -DBUILD_QT=OFF -DBUILD_SDL=OFF
    cmake --build /src/bl --target mgba_libretro -j6
    aarch64-linux-gnu-strip --strip-unneeded /src/bl/mgba_libretro.so -o /src/bl/mgba_zypernet_libretro.so
'
core="$work/src/bl/mgba_zypernet_libretro.so"
got=$(checksum "$core")
[ "$got" = "$SHA" ] || { echo "Wrong mgba_zypernet SHA-256: $got, expected $SHA" >&2; exit 1; }
sh "$root/tools/zypernet/gba/check.sh" "$core"
mkdir -p "$(dirname "$out")"
cp "$core" "$out"
echo "Built $out"
DONE=1

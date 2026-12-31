#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build the Nintendo 64 core that draws with Vulkan, arq_n64 (arqN64, by
# Arqulation), for the GKD Pixel 2 (config/device-cores).
#
# ParallelN64 and Mupen64Plus-Next draw with OpenGL ES, and on the RK3326 its
# driver and their one emulation thread hold the heavy games back. arqN64
# draws with Vulkan, and compiles the game's code and the RSP's for the CPU.
# Diatom gives a core Vulkan on PanVK there (diatom/src/vkhw.c), as it does
# the PSP's.
#
# The source is arqN64 1.9.3 and its one submodule, Arqulators, at the commit
# arqN64's tree records, each GitHub's archive of the commit held to its
# sha256. Everything else it builds with (glslang, SPIRV-Cross, the Vulkan
# headers, the Vulkan Memory Allocator) is in Arqulators' deps/, so the build
# reads nothing from the network. zlib is the system's libz.so.1, as for most
# of the cores.
#
# Four patches of ours, each says why, and mk/core-stamp.sh holds the core to
# them:
#   mk/patches/arq_n64-option-names.patch     the Pak a player picks is the one
#                                             in the controller
#   mk/patches/arq_n64-shared-pictures.patch  its pictures in images shared
#                                             with Diatom, and a picture shown
#                                             twice copied once
#   mk/patches/arq_n64-threads.patch          the display lists and the sound
#                                             on a second CPU core
#   mk/patches/arq_n64-z-game-paks.patch      no Controller Pak that all games
#                                             share: a game's is in its .srm
#
# In mk/cmake-cores.Dockerfile's image, for the Pixel 2's Cortex-A35. The
# project's own CPU choice (ARQ_N64_TUNE) is off, as it asks for a Cortex-A55.
#
# The result is checked before it is installed: every symbol found in the
# libraries it names (it would not dlopen), those libraries, what it leaves on
# the heap
# (mk/core-init-leak-check.sh), and its sha256.
#
# Usage: mk/build-arq-n64.sh [work dir]
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${1:-/tmp/zyperos-arq-n64}
PIN=88239f407d94553fd067ec7e863e2712631d5125   # Arqulation/arqN64, v1.9.3
TAR_SHA=669cfd0c2067ad6ef12d45dee5e723d3e371c5e0e19a5d67ed3a21e29b8d654e
LIB_PIN=759487aefd092e8451ccda057ad2dd98f5639a37   # Arqulation/Arqulators, its arqulators submodule there
LIB_SHA=87c53578512ec281c339fd686e4114a9dcbd53dd55ecbc3577a994c14cc2dea5
SHA=ea605ace462d9e53e04d1ca9b900e27a5ae913784905fba384527aec9587b9ac

command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
command -v curl   >/dev/null || { echo "need curl" >&2; exit 1; }
docker build --platform linux/arm64 -q -f "$ROOT/mk/flycast2021.Dockerfile" -t zyperos-flycast2021 "$ROOT/mk" >/dev/null
docker build --platform linux/arm64 -q -f "$ROOT/mk/cmake-cores.Dockerfile" -t zyperos-cmake-cores "$ROOT/mk" >/dev/null

mkdir -p "$SRC"
# archive REPO COMMIT SHA256: GitHub's archive of the commit, in $SRC
archive() {
	tar=${SRC:?}/$1-$2.tar.gz
	[ -f "$tar" ] || curl -sSfL -o "$tar" "https://github.com/Arqulation/$1/archive/$2.tar.gz"
	got=$(shasum -a 256 "$tar" | cut -d' ' -f1)
	[ "$got" = "$3" ] || { echo "!! $1 source sha256 $got, expected $3" >&2; exit 1; }
}
archive arqN64 $PIN $TAR_SHA
archive Arqulators $LIB_PIN $LIB_SHA
# A new folder for each build, so nothing of the last one is in it
WORK=$(mktemp -d "${SRC:?}/build.XXXXXX")
TREE=$WORK/arqN64-$PIN
tar -xzf "$SRC/arqN64-$PIN.tar.gz" -C "$WORK"
mkdir -p "$TREE/arqulators"
tar -xzf "$SRC/Arqulators-$LIB_PIN.tar.gz" -C "$TREE/arqulators" --strip-components 1
# In name order, as mk/core-stamp.sh lists them
for p in "$ROOT"/mk/patches/arq_n64-*.patch; do
	(cd "$TREE" && patch -s -p1 < "$p")
done
# Diatom's words for the shared pictures are in both: the core's copy is
# Diatom's own file
cmp "$ROOT/diatom/src/diatom_vk.h" "$TREE/arqulators/gfx/diatom_vk.h" ||
	{ echo "!! diatom/src/diatom_vk.h changed: put it in mk/patches/arq_n64-shared-pictures.patch" >&2; exit 1; }

docker run --rm --platform linux/arm64 -v "$TREE:/src" -w /src zyperos-cmake-cores bash -c '
set -e
mkdir -p /tmp/b && cd /tmp/b
cmake /src -DCMAKE_BUILD_TYPE=Release -DARQ_N64_TUNE=OFF \
	-DCMAKE_C_FLAGS=-mcpu=cortex-a35 -DCMAKE_CXX_FLAGS=-mcpu=cortex-a35 > /src/cmake.log 2>&1 ||
	{ tail -30 /src/cmake.log >&2; exit 1; }
make -j3 arq_n64_libretro > /src/make.log 2>&1 ||
	{ grep -E -B2 -A6 "error:|Error [0-9]|undefined reference" /src/make.log | head -60 >&2; exit 1; }
so=$(find . -name arq_n64_libretro.so | head -1)
strip --strip-unneeded "$so"
# The loader itself is asked: zlib gives its oldest symbols no version, so a
# symbol without one is not a missing one
ldd -r "$so" > /src/ldd.log 2>&1 || { cat /src/ldd.log >&2; exit 1; }
if grep -E "undefined symbol|not found" /src/ldd.log >&2; then
	echo "!! undefined symbols - the core will not dlopen" >&2; exit 1
fi
for n in $(readelf -d "$so" | sed -n "s/.*NEEDED.*\[\(.*\)\]/\1/p"); do
	case $n in
	libz.so.1|libm.so.6|libdl.so.2|libpthread.so.0|librt.so.1|libstdc++.so.6|libgcc_s.so.1|libc.so.6|ld-linux-aarch64.so.1) ;;
	*) echo "!! it needs $n, which no other core does" >&2; exit 1 ;;
	esac
done
cp "$so" /src/arq_n64_libretro.so
'
SO=$SRC/arq_n64_libretro.so
cp "$TREE/arq_n64_libretro.so" "$SO"
sh "$ROOT/mk/core-init-leak-check.sh" "$SO"
GOT=$(shasum -a 256 "$SO" | cut -d' ' -f1)
if [ "$GOT" != "$SHA" ]; then
	echo "!! arq_n64 sha256 $GOT, expected $SHA" >&2
	echo "  The toolchain image, a patch or the source changed. Verify the core," >&2
	echo "  then update SHA here." >&2
	exit 1
fi
mkdir -p "$ROOT/vendor/cores"
cp "$SO" "$ROOT/vendor/cores/arq_n64_libretro.so"
echo "  built  arq_n64 ($PIN)"
echo "  sha256 $GOT"
# Which patches are in it, for mk/payload.sh to hold it to (mk/core-stamp.sh)
sh "$ROOT/mk/core-stamp.sh" write arq_n64

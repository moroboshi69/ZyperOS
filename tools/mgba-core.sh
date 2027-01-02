#!/bin/sh
# mGBA for this computer, for the checks that need it beside Gambatte
# (tools/gbcores-check.py): the commit, upstream's fixes and the patches of
# mk/build-mgba-bridge.sh, built with this computer's compiler. Not the
# release's core: that one is built for the handhelds in Docker and held to its
# own sha256.
#
# Usage: tools/mgba-core.sh          build it, unless it is built
#        tools/mgba-core.sh --path   where it is: nothing and exit 1 when it is
#                                    not built
#
# It lands where tools/gblink-core.sh has Gambatte's (GBLINK_CACHE), one for
# every worktree, in a folder named for the commit and the patches. Needs cmake.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
pin=$(sed -n 's/^PIN=\([0-9a-f]*\).*/\1/p' "$ROOT/mk/build-mgba-bridge.sh")
case $(uname -s) in
	Darwin) ext=dylib; cache=$HOME/Library/Caches/ZyperOS/gblink ;;
	*)      ext=so; cache=${XDG_CACHE_HOME:-$HOME/.cache}/zyperos/gblink ;;
esac
cache=${GBLINK_CACHE:-$cache}
patches=$(cat "$ROOT/mk/patches/mgba-same-save.patch" "$ROOT/mk/patches/mgba-zypernet-hint.patch" "$0" | shasum -a 256 | cut -c1-12)
OUT=$cache/mgba-$pin-$patches
core=$OUT/mgba_libretro.$ext

if [ "$1" = --path ]; then
	[ -f "$core" ] || exit 1
	echo "$core"
	exit 0
fi
if [ -f "$core" ]; then
	echo "  have   $core"
	exit 0
fi

# The sums of mk/build-mgba-zypernet.sh, which builds from the same archive
fetch() {
	[ -f "$cache/$2" ] || { curl -fLsS --retry 2 "$1" -o "$cache/$2.$$" && mv -f "$cache/$2.$$" "$cache/$2"; }
	got=$(shasum -a 256 "$cache/$2" | cut -d' ' -f1)
	[ "$got" = "$3" ] || { rm -f "$cache/$2"; echo "!! $2: sha256 $got, expected $3" >&2; exit 1; }
}
WORK=$OUT/work.$$
mkdir -p "$WORK/src"
# Ends 1 unless it reached DONE=1, also where bash 3.2 ends 0 (tools/exit-trap-check.py)
on_exit() {
	exit_rc=$?
	rm -rf "$WORK"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap on_exit EXIT
fetch "https://codeload.github.com/libretro/mgba/tar.gz/$pin" "mgba-$pin.tar.gz" \
	396d749cce8fe3358b29cbb1db479b1816a151bd688ee45b1d241503cbc40243
fetch https://github.com/mgba-emu/mgba/commit/543a197582c30364584d773a974d7f991892fa43.patch \
	mgba-543a197.patch d4d09b2238257d0a40c0ea8b17579ce5aa01076f1c40729477c9e62dcce82078
fetch https://github.com/mgba-emu/mgba/commit/685023e05d90d87050fb357f46f7bd2d907083f5.patch \
	mgba-685023e.patch 4cc6eddc34a1b35ad835802b7b9c820b2b0045502f5678918bd798d5f0113859
fetch https://github.com/mgba-emu/mgba/commit/8485192285a42e8c4d68c0d372ef9c1b6008d80a.patch \
	mgba-8485192.patch 0c29aa8350e7cf1818e9d0099ec0f9e9eb810e461ecd1e74f5764cac2c3c47ca
tar -xzf "$cache/mgba-$pin.tar.gz" -C "$WORK/src" --strip-components 1
for p in "$cache/mgba-543a197.patch" "$cache/mgba-685023e.patch" "$cache/mgba-8485192.patch" \
         "$ROOT/mk/patches/mgba-same-save.patch" "$ROOT/mk/patches/mgba-zypernet-hint.patch"; do
	# The first also changes the Qt frontend, which the core does not build
	(cd "$WORK/src" && GIT_CEILING_DIRECTORIES=$WORK git apply --unidiff-zero --exclude='src/platform/qt/*' "$p")
done
{
	cmake -S "$WORK/src" -B "$WORK/out" -DBUILD_LIBRETRO=ON -DSKIP_LIBRARY=ON -DCMAKE_BUILD_TYPE=Release \
		-DUSE_MINIZIP=OFF -DUSE_FFMPEG=OFF -DUSE_PNG=OFF -DUSE_LIBZIP=OFF -DUSE_SQLITE3=OFF -DUSE_ELF=OFF \
		-DUSE_EPOXY=OFF -DUSE_DISCORD_RPC=OFF -DUSE_LZMA=OFF -DBUILD_QT=OFF -DBUILD_SDL=OFF &&
	cmake --build "$WORK/out" --target mgba_libretro -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)"
} > "$OUT/build.log" 2>&1 || { tail -20 "$OUT/build.log" >&2; exit 1; }
mv -f "$WORK/out/mgba_libretro.$ext" "$core"
echo "  built  $core"
DONE=1

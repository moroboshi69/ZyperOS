#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-files-index: plastron's board/zyperos/files-index.sh on a made-up
# ZyperOS folder whose files changed after the first index was written, as the
# image build's strip changes them; that a core that changed stops it; that the
# strip passes over the cores (package/zyperos/zyperos.mk), by Buildroot's own
# rule, and so does its fix-rpath (scripts/buildroot-keep.sh); that each
# post-build.sh a defconfig names writes the index, as the last thing it does to
# the folder; and the release's own look at the cores in the finished image
# (scripts/image-cores.sh).
set -u
P=plastron/buildroot
S=$P/board/zyperos/files-index.sh
D=build-native/files-index
Z=$D/ZyperOS
fails=0
fail() { echo "  FAIL $*"; fails=$((fails + 1)); }

rm -rf "$D"
mkdir -p "$Z/cores" "$Z/res/a folder" || exit 1
printf 'a core with its comment' > "$Z/cores/x_libretro.so"
printf 'a program with its comment' > "$Z/diatom"
printf 'words' > "$Z/res/a folder/a file.txt"
printf '1.1.2\n' > "$Z/VERSION"
line() { printf '%s %s %s\n' "$(sha256sum "$Z/$1" | cut -c1-64)" "$(wc -c < "$Z/$1" | tr -d ' ')" "$1"; }
want() { line VERSION; line cores/x_libretro.so; line diatom; line "res/a folder/a file.txt"; }

want > "$D/first" && cp "$D/first" "$Z/.files"
printf 'a program' > "$Z/diatom"
want | cmp -s - "$Z/.files" && fail "the stripped program did not make the first index wrong"
sh "$S" "$Z" > "$D/out" || fail "files-index.sh ended with $?"
want | cmp -s - "$Z/.files" || { fail "the index is not the folder's:"; want | diff - "$Z/.files"; }

# A core that is not the payload's file: Diatom would take it for another
for how in changed added; do
	cp "$Z/.files" "$D/before"
	f=$Z/cores/$([ $how = changed ] && echo x || echo y)_libretro.so
	printf 'a core' > "$f"
	if sh "$S" "$Z" > "$D/out" 2>&1; then fail "a core that was $how after the payload passed"
	elif ! grep -q "${f#"$Z/"}" "$D/out"; then fail "a core that was $how is not named: $(cat "$D/out")"; fi
	cmp -s "$D/before" "$Z/.files" || fail "a core that was $how is in the index"
	printf 'a core with its comment' > "$Z/cores/x_libretro.so"
	rm -f "$Z/cores/y_libretro.so"
done

# What the image build strips: Buildroot's STRIP_FIND_COMMON_CMD (Makefile) and
# its finddirclauses, over this tree's packages and a .config with a list
cat > "$D/strip.mk" << 'END'
qstrip = $(strip $(subst ",,$(1)))
notfirstword = $(wordlist 2,$(words $(1)),$(1))
finddirclauses = $(call notfirstword,$(patsubst %,-o -path '$(1)/%',$(2)))
BR2_PACKAGE_ZYPEROS = y
BR2_STRIP_EXCLUDE_DIRS = "usr/lib/some"
include $(BR2_EXTERNAL_PX2_PATH)/external.mk
.DEFAULT_GOAL := stripped
.PHONY: stripped
stripped:
	@find $(TARGET_DIR) \( $(call finddirclauses,$(TARGET_DIR),$(call qstrip,$(BR2_STRIP_EXCLUDE_DIRS))) \) -prune -o \
		-type f \( -perm /111 -o -name '*.so*' \) -print
END
T=$PWD/$D/target
card=usr/share/zyperos/card/ZyperOS
mkdir -p "$T/$card/cores" "$T/usr/lib/some"
for f in $card/cores/x_libretro.so $card/libzyper.so.1 usr/lib/libz.so.1 usr/lib/some/y.so; do : > "$T/$f"; done
# A find without "-perm /111" (macOS's) is asked by the name alone
find "$T" -perm /111 > /dev/null 2>&1 || sed -i.was 's,-perm /111 -o ,,' "$D/strip.mk"
got=$(make -s --no-print-directory -f "$D/strip.mk" BR2_EXTERNAL_PX2_PATH="$PWD/$P" TARGET_DIR="$T" 2> "$D/err" | sed "s,^$T/,," | sort | tr '\n' ' ')
[ "$got" = "usr/lib/libz.so.1 $card/libzyper.so.1 " ] ||
	fail "the image build strips: $got($(cat "$D/err")), and the cores are to stay as they came"

# What fix-rpath goes over, on Buildroot's own lines of it: the folders it
# leaves alone, and its find
BR=$D/buildroot/support/scripts
mkdir -p "$BR" "$T/lib/firmware"
: > "$T/lib/firmware/dsp.elf"
cat > "$BR/fix-rpath" << 'END'
#!/usr/bin/env bash
TARGET_EXCLUDEPATHS="/lib/firmware"
rootdir="${TARGET_DIR}"
for excludepath in ${TARGET_EXCLUDEPATHS}; do
	find_args+=( "-path" "${TARGET_DIR}""${excludepath}" "-prune" "-o" )
done
find_args+=( "-type" "f" "-print0" )
find "${rootdir}" "${find_args[@]}" | tr '\0' '\n'
END
goes() { TARGET_DIR=$T bash "$BR/fix-rpath" | sed "s,^$T/,," | LC_ALL=C sort | tr '\n' ' '; }
case $(goes) in *"$card/cores/"*) ;; *) fail "Buildroot's own fix-rpath passes over the cores: nothing is checked here" ;; esac
for turn in first second; do
	sh "$P/../scripts/buildroot-keep.sh" "$D/buildroot" 2> "$D/err" || fail "buildroot-keep.sh, the $turn time: $(cat "$D/err")"
	[ "$(goes)" = "usr/lib/libz.so.1 usr/lib/some/y.so $card/libzyper.so.1 " ] ||
		fail "the $turn time, fix-rpath goes over: $(goes), and the cores are to stay as they came"
done
[ -x "$BR/fix-rpath" ] || fail "fix-rpath is no program any more"
sed 's/^TARGET_EXCLUDEPATHS=.*/LEAVE_ALONE="lib"/' "$BR/fix-rpath" > "$D/other" && cp "$D/other" "$BR/fix-rpath"
sh "$P/../scripts/buildroot-keep.sh" "$D/buildroot" 2> /dev/null && fail "a fix-rpath with no such list passed"
grep -q '^sh /src/scripts/buildroot-keep.sh "\$BUILDROOT"$' "$P/../scripts/build.sh" || fail "build.sh does not run buildroot-keep.sh"

# The release's look at the finished image: a made-up vendor folder and root
IC=$P/../scripts/image-cores.sh
Y=$D/source
mkdir -p "$D/vendor/cores" "$D/vendor/cores-cortex-a35" "$Y/diatom/src" "$D/root/$card/cores"
ln -s "$PWD/mk" "$PWD/config" "$Y/"
for c in fceumm opera gw; do echo "$c as it was built" > "$D/vendor/cores/${c}_libretro.so"; done
echo "ppsspp for all" > "$D/vendor/cores/ppsspp_libretro.so"
echo "ppsspp for the A35" > "$D/vendor/cores-cortex-a35/ppsspp_libretro.so"
row() { printf '\t{ "%s", "%s", %s },\n' "$1" "$(sha256sum "$D/vendor/cores/$1_libretro.so" | cut -c1-64)" "$2"; }
{ row fceumm true; row opera true; row gw false; } > "$Y/diatom/src/clipcores.h"
# The board's own over the one for all, in a second cp: one cp writes no file twice (GNU's)
fresh() { rm -f "$D/root/$card/cores/"*; cp "$D/vendor/cores/"*.so "$D/root/$card/cores/"; cp "$D/vendor/cores-cortex-a35/"*.so "$D/root/$card/cores/"; }
look() { sh "$IC" "$1" "$Y" "$D/vendor" pixel2 > "$D/out" 2>&1; }
red() { if look "$D/root"; then fail "the finished image passed with $1"; elif ! grep -q "$2" "$D/out"; then fail "$1: not named: $(cat "$D/out")"; fi; }
fresh
look "$D/root" || fail "the right cores stop the release: $(cat "$D/out")"
grep -q '4 cores are the files that were built, 2 of them make clips' "$D/out" || fail "image-cores.sh counts: $(cat "$D/out")"
echo "gw, stripped" > "$D/root/$card/cores/gw_libretro.so"
red "a core that was changed" "in image .* gw_libretro.so"
fresh; rm "$D/root/$card/cores/gw_libretro.so"
red "a core missing" "built .* gw_libretro.so"
fresh; echo more > "$D/root/$card/cores/more_libretro.so"
red "a core more" "in image .* more_libretro.so"
fresh; cp "$D/vendor/cores/ppsspp_libretro.so" "$D/root/$card/cores/"
red "another handheld's core" "in image .* ppsspp_libretro.so"
fresh; { row fceumm true; row opera true | sed 's/"[0-9a-f]\{8\}/"00000000/'; } > "$Y/diatom/src/clipcores.h"
red "a core Diatom does not know" "opera makes no clip"
{ row fceumm true; row opera true; } > "$Y/diatom/src/clipcores.h"
if command -v mksquashfs > /dev/null && command -v unsquashfs > /dev/null; then
	mksquashfs "$D/root" "$D/root.squashfs" -noappend -no-progress -quiet > /dev/null 2>&1
	look "$D/root.squashfs" || fail "the right cores in a squashfs stop the release: $(cat "$D/out")"
	echo no > "$D/none.squashfs"
	look "$D/none.squashfs" && fail "a root that cannot be read passed"
else
	echo "files-index-check: skipped: the cores in a packed image, no mksquashfs and unsquashfs here"
fi
grep -q 'image-cores.sh "\$OUTPUT/images/rootfs.squashfs"' "$P/../scripts/release.sh" || fail "release.sh does not look at the image's cores"

# No index: a ZyperOS from before System Update, and none is made up
mkdir "$D/old" && : > "$D/old/zyperos.elf"
sh "$S" "$D/old" || fail "a folder with no index ended with $?"
[ ! -e "$D/old/.files" ] || fail "an index was made up"

scripts=$(sed -n 's/^BR2_ROOTFS_POST_BUILD_SCRIPT="\$(BR2_EXTERNAL_PX2_PATH)\/\([^" ]*\).*/\1/p' $P/configs/*_defconfig | sort -u)
[ -n "$scripts" ] || fail "no defconfig names a post-build.sh"
for f in $scripts; do
	[ "$(grep -v '^$' "$P/$f" | tail -n 1)" = 'sh "$BR2_EXTERNAL_PX2_PATH/board/zyperos/files-index.sh" "$SEED_CARD/ZyperOS"' ] ||
		fail "$f does not end with files-index.sh"
done
[ $fails = 0 ] || { echo "check-files-index: $fails failed"; exit 1; }
echo "check-files-index: the index is the folder as it ships, its cores as they came ($(echo $scripts))"

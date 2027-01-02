#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-files-index: plastron's board/zyperos/files-index.sh on a made-up
# ZyperOS folder whose files changed after the first index was written, as the
# image build's strip changes them; that a core that changed stops it; that the
# strip passes over the cores (package/zyperos/zyperos.mk), by Buildroot's own
# rule; and that each post-build.sh a defconfig names writes the index, as the
# last thing it does to the folder.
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

#!/bin/sh
# buildroot-keep.sh BUILDROOT   build.sh, on the Buildroot it unpacked
#
# Buildroot's last steps go over every program and library of the image: its
# strip, and support/scripts/fix-rpath, which writes the search path of each
# again. ZyperOS's cores are no part of the system. Each is stripped where it
# is built and known by its sum: Diatom makes a clip only in the very file that
# was measured (diatom/src/clipcores.h), and ZyperNet plays only with a
# handheld that has the same file (src/zypernet/broker.c). The strip has a
# setting for such a folder (package/zyperos/zyperos.mk). fix-rpath has a list
# in itself, TARGET_EXCLUDEPATHS, with /lib/firmware, whose ELF files are not
# the system's either: the cores go on it. Without this it takes the blank path
# out of both mGBA cores (14 colons, CMake's), and files-index.sh stops there.
#
# A new file in place of the old one, since another image's build may be
# running that one, or may be here at the same time.
set -eu
CORES=/usr/share/zyperos/card/ZyperOS/cores
F=$1/support/scripts/fix-rpath
has() { grep -qx "TARGET_EXCLUDEPATHS=\"/lib/firmware $CORES\"" "$F"; }
has && exit 0
NEW=$(mktemp "$F.XXXXXX")
sed "s#^TARGET_EXCLUDEPATHS=\"/lib/firmware\"\$#TARGET_EXCLUDEPATHS=\"/lib/firmware $CORES\"#" "$F" > "$NEW"
chmod 755 "$NEW"
mv "$NEW" "$F"
has || { echo "plastron: $F has no TARGET_EXCLUDEPATHS=\"/lib/firmware\" to put the cores on (scripts/buildroot-keep.sh): see what this Buildroot's fix-rpath leaves alone" >&2; exit 1; }

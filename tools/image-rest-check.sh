#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Part of make check-portlibs: what the image build takes out at its end (the
# PLASTRON_NO_* hooks of plastron's buildroot/external.mk), run over a made-up
# root that has every library the ports ask for, each command their scripts
# run, and the files that are to go. Those go, and nothing else does: no
# library of ports-libs.txt, none of ports-asked.txt and no command.
set -u
cd "$(dirname "$0")/.." || exit 1
P=$PWD/plastron/buildroot
B=$P/board/zyperos
D=$PWD/build-native/image-rest
GO="usr/bin/hb-view usr/bin/hb-subset usr/bin/gi-compile-repository usr/bin/pcre2test usr/bin/pkgdata
usr/lib/libharfbuzz-subset.so.0 usr/lib/libharfbuzz-subset.so.0.61232.0 usr/lib/libharfbuzz-cairo.so.0
usr/lib/libgirepository-2.0.so.0 usr/lib/libicutu.so.78 usr/share/vulkan/registry/vk.xml"
rm -rf "$D"
mkdir -p "$D/root/usr/bin" "$D/root/usr/lib" "$D/root/usr/share/vulkan/registry" "$D/root/usr/share/vulkan/icd.d" || exit 1
{
	awk '$1 ~ /^lib.*\.so/ { print "usr/lib/" $1 }' "$B/ports-libs.txt" "$B/ports-asked.txt"
	awk '$1 ~ /^[a-z]/ { print "usr/bin/" $1 }' "$B/ports-cmds.txt"
	echo usr/lib/libharfbuzz.so.0
	echo usr/lib/libglib-2.0.so.0
	echo usr/share/vulkan/icd.d/panfrost.json
} | sort -u > "$D/stays"
for f in $(cat "$D/stays") $GO; do mkdir -p "$D/root/$(dirname "$f")"; : > "$D/root/$f"; done
cat > "$D/hooks.mk" << 'END'
qstrip = $(strip $(subst ",,$(1)))
BR2_PACKAGE_ICU = y
BR2_PACKAGE_VULKAN_HEADERS = y
include $(BR2_EXTERNAL_PX2_PATH)/external.mk
define nl


endef
.DEFAULT_GOAL := run
.PHONY: run
run:
	$(foreach h,$(filter PLASTRON_NO_%,$(TARGET_FINALIZE_HOOKS)),$($(h))$(nl))
END
make -s --no-print-directory -f "$D/hooks.mk" BR2_EXTERNAL_PX2_PATH="$P" TARGET_DIR="$D/root" > "$D/out" 2>&1 ||
	{ echo "  FAIL the hooks: $(cat "$D/out")"; exit 1; }
(cd "$D/root" && find usr -type f) | sort > "$D/now"
if ! diff "$D/stays" "$D/now" > "$D/diff"; then
	sed -n 's/^< /  FAIL a port asks for it, and the image build takes it out: /p; s/^> /  FAIL it is to go, and is there: /p' "$D/diff"
	exit 1
fi
echo "  ok   the image build's last step takes out $(echo $GO | wc -w | tr -d ' ') files that are not asked for, and none of the $(grep -c . "$D/stays") that are"

#!/bin/sh
# SPDX-License-Identifier: MIT
# Pictures of Files' screens, with no window: each a frame of the app on the
# check's scratch card (app-check.c, `shot NAME DIR PREFIX`), as one handheld
# shows it, in one theme. The buttons that lead to a screen and the picture
# itself are the SDK's script for them (ZY_KEYS, its `shot` step), so a
# question, the keyboard and the pop-up line are in their pictures.
#
#     sh apps/files/check/shots.sh OUT_DIR [HANDHELD ...]
#
# From the repository's top, after `make build-native/files-app-check`. The
# handhelds are the SDK's facts (sdk/facts/<id>.txt); with none named: a
# 4:3, a 16:9 and a 1:1 one. Each picture is OUT_DIR/<handheld>-<theme>-<name>.bmp.
# FILES_SHOTS names the pictures to take, where not all; FILES_THEMES the
# themes; ZY_LANG the language, as for any app.
set -eu

out=${1:?where the pictures go}
shift
[ $# -gt 0 ] || set -- pixel2 smartpro r36splus
bin=build-native/files-app-check
[ -x "$bin" ] || { echo "shots: no $bin (make $bin)" >&2; exit 1; }
mkdir -p "$out"
out=$(cd "$out" && pwd)

names=${FILES_SHOTS:-"cards cards-carry nocard nocard-out top roms list list-systems list-systems-end picture text edit edit-quick edit-changed edit-long edit-keyboard edit-keyboard-long
edit-details edit-options edit-leave edit-saved edit-options-old edit-restore edit-find edit-game edit-full edit-stale edit-not-text edit-kept
edit-last edit-last-changed
tray tray-many tray-full tray-kept details details-send details-kept
options sort question clash stop keyboard keyboard-taken keyboard-top progress information information-folder read read-large view zip
search search-none empty kept-empty top-folder top-file bios bios-tray bios-ask bios-put box-top box-details box-tray box-roms
pop-copied pop-copied-many pop-moved pop-deleted pop-extracted pop-stopped pop-nothing pop-card-out pop-card-in notice-zip
notice-failed notice-notkept"}
for handheld in "$@"; do
	for theme in ${FILES_THEMES:-light dark}; do
		for name in $names; do
			ZY_APP_DIR=$PWD/apps/files ZY_FONTS=$PWD/build-native/files-sdk/fonts ZY_ART=$PWD/build-native/files-sdk/art \
				ZY_FACTS=$PWD/sdk/facts/$handheld.txt ZY_THEME=$theme ZY_BATTERY=82 ZY_TIME=10:08 \
				"$bin" shot "$name" "$out" "$handheld-$theme-" > /dev/null ||
				echo "shots: no picture of $name as $handheld in $theme" >&2
		done
	done
done

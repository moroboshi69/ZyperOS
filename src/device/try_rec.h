/* SPDX-License-Identifier: GPL-3.0-only */
/* The systems a handheld records that nobody has measured yet (src/recsys.h,
 * .rec_systems): the ones drawn in 2D by a core on the CPU, as the Pixel 2's.
 * In a test version, so that a log from one says how it went (diatom's
 * "recording saved" line). A release has it off by itself, as the profile's
 * .rec_measured has no REC_GAMES. One whose log shows no frame and no sound
 * lost and the full speed gets a list of its own and REC_GAMES; one whose log
 * shows a loss has its .rec_systems taken out. tools/release.sh says which are
 * still not measured, and stops where one with this list says it is. */
#ifndef ZYPEROS_TRY_REC_H
#define ZYPEROS_TRY_REC_H

#include <stddef.h>

static const char *const try_rec[] = {
	"NES", "SFC", "GB", "GBC", "GBA", "SMS", "GG", "MD", "SG1000", "PCE", "SEGACD",
	"NEOGEO", "NEOCD", "NGP", "NGPC", "WS", "WSC", "A2600", "A5200", "A7800", "LYNX",
	"COLECO", "MSX2", "GW", "PKMINI", "ARCADE", "TIC80", "PICO8", NULL
};

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_PROFILES_H
#define ZYPERNET_PROFILES_H

#include "zypernet.h"

/* Wire IDs are stable. Radio profiles never enter the controller timeline.
 * A remote peer can select a known ID but cannot supply a path or plugin. */
enum { ZN_DS = 6 };
typedef enum { MP_SHARED, MP_LINKED, MP_RADIO } mp_transport;
typedef struct {
	const char *tag, *core, *system, *ext, *alias;
	mp_transport transport;
	const char *library, *game;
} mp_profile;

#define ZN_ENTRY(tag, core, system, ext, alias, mode) \
	{tag, core, system, ext, alias, mode, core "_libretro.so", "game." ext}
static const mp_profile zn_profiles[] = {
	[ZN_NES]  = ZN_ENTRY("NES", "fceumm",           "nes",  "nes", NULL,   MP_SHARED),
	[ZN_SNES] = ZN_ENTRY("SFC", "snes9x2010",       "snes", "sfc", ".smc", MP_SHARED),
	[ZN_GBA]  = ZN_ENTRY("GBA", "mgba_zypernet",    "gba",  "gba", ".agb", MP_LINKED),
	[ZN_GB]   = ZN_ENTRY("GB",  "mgba_zypernet",    "gb",   "gb",  ".dmg", MP_LINKED),
	[ZN_GBC]  = ZN_ENTRY("GBC", "mgba_zypernet",    "gbc",  "gbc", ".cgb", MP_LINKED),
	[ZN_DS]   = ZN_ENTRY("NDS", "dsperate_zypernet","nds",  "nds", NULL,   MP_RADIO)
};
#undef ZN_ENTRY
enum { ZN_PROFILE_COUNT = sizeof zn_profiles / sizeof *zn_profiles };

#endif

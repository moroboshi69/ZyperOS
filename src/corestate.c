/* SPDX-License-Identifier: GPL-3.0-only */
/* See corestate.h. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "corestate.h"

/* diatom/src/statefile.c's header: 8 + 4 + 4 + 64 + 32 bytes, no padding on
 * any target, and in version 2 (packed states, 2026-11-12) two fields after
 * those: the core's name is at 16 in both */
#define HDR_MAGIC   "DIATOMST"
#define HDR_NAME_AT 16
#define HDR_NAME_N  64
#define HDR_VER_AT  80
#define HDR_VER_N   32

/* The header's first bytes, up to and with the core's version; false for no
 * Diatom state of version 1 or 2 */
static bool header(const char *state_path, unsigned char h[HDR_VER_AT + HDR_VER_N])
{
	FILE *f;
	size_t got;
	uint32_t version;

	if (!state_path || !(f = fopen(state_path, "rb"))) return false;
	got = fread(h, 1, HDR_VER_AT + HDR_VER_N, f);
	fclose(f);
	if (got < HDR_VER_AT + HDR_VER_N || memcmp(h, HDR_MAGIC, 8) != 0) return false;
	/* Little-endian, as every device Diatom runs on writes it */
	version = (uint32_t)h[8] | (uint32_t)h[9] << 8 | (uint32_t)h[10] << 16 |
	          (uint32_t)h[11] << 24;
	return version == 1 || version == 2;
}

bool cst_writer(const char *state_path, char *buf, size_t n)
{
	unsigned char h[HDR_VER_AT + HDR_VER_N];

	if (!buf || n == 0) return false;
	buf[0] = '\0';
	if (!header(state_path, h)) return false;
	snprintf(buf, n, "%.*s", HDR_NAME_N, (const char *)h + HDR_NAME_AT);
	return true;
}

static const struct { const char *core, *library; } LIBRARY[] = {
	{ "parallel_n64",     "ParaLLEl N64" },
	{ "mupen64plus_next", "Mupen64Plus-Next" },
	{ "arq_n64",          "arqN64" },
	/* The Game Boy shelves' two (1.0.7): each core's retro_get_system_info
	 * library_name, as it writes it in a state's header */
	{ "mgba",             "mGBA" },
	{ "gambatte",         "Gambatte" },
	/* The SNES shelf's two: libretro/snes9x2010's libretro.c and
	 * libretro/snes9x's libretro/libretro.cpp (at the commit
	 * mk/build-small-cores.sh builds) */
	{ "snes9x2010",       "Snes9x 2010" },
	{ "snes9x",           "Snes9x" },
	/* The Game Boy Advance's second, beside mGBA: libretro/gpsp's
	 * gpsp_config.h GPSP_NAME, at the commit mk/build-small-cores.sh builds
	 * (mk/gpsp-check.sh holds the built core to it) */
	{ "gpsp",             "gpSP" },
	/* Beehive's (.hive packs), each beside the stock core it is a fork of:
	 * the library_name its libretro.c writes, at the commit
	 * mk/build-small-cores.sh or mk/build-yabasanshiro-beehive.sh builds
	 * (moroboshi69/snes9x-beehive's libretro/libretro.cpp,
	 * genesis-plus-gx-beehive's libretro/libretro.c,
	 * beetle-supergrafx-beehive's MEDNAFEN_CORE_NAME, yabasanshiro-beehive's
	 * yabause/src/libretro/libretro.c), and the stock ones they share a
	 * shelf with: libretro/Genesis-Plus-GX's libretro/libretro.c,
	 * libretro/picodrive's platform/libretro/libretro.c and
	 * libretro/yabause's yabause/src/libretro/libretro.c, at the commit
	 * mk/build-yabasanshiro.sh builds. The PC Engine's stock two are named by MEDNAFEN_CORE_NAME:
	 * beetle-pce-fast-libretro's libretro.c and
	 * beetle-supergrafx-libretro's libretro.cpp */
	{ "snes9x_beehive",              "Snes9x Beehive" },
	{ "genesis_plus_gx_beehive",     "Genesis Plus GX Beehive" },
	{ "genesis_plus_gx",             "Genesis Plus GX" },
	{ "picodrive",                   "PicoDrive" },
	{ "mednafen_supergrafx_beehive", "Beetle SuperGrafx Beehive" },
	{ "mednafen_pce_fast",           "Beetle PCE Fast" },
	{ "mednafen_supergrafx",         "Beetle SuperGrafx" },
	{ "yabasanshiro_beehive",        "YabaSanshiro Beehive" },
	{ "yabasanshiro",                "YabaSanshiro" },
};

const char *cst_library(const char *core)
{
	size_t i;

	for (i = 0; core && i < sizeof LIBRARY / sizeof LIBRARY[0]; i++)
		if (!strcmp(LIBRARY[i].core, core)) return LIBRARY[i].library;
	return NULL;
}

/* The Dreamcast's, NAOMI's and Atomiswave's core on the test images before
 * 1.1.3-rc.1, Flycast 2.7, names itself as the Flycast of 2021 does; its
 * library_version tells them apart */
static const struct { const char *core, *library, *version; } REPLACED[] = {
	{ "flycast2021", "Flycast", "v2.7" },
};

bool cst_replaced_core(const char *state_path, const char *running)
{
	unsigned char h[HDR_VER_AT + HDR_VER_N];
	size_t i;

	if (!running || !header(state_path, h)) return false;
	for (i = 0; i < sizeof REPLACED / sizeof REPLACED[0]; i++)
		if (!strcmp(REPLACED[i].core, running) &&
		    !strncmp((const char *)h + HDR_NAME_AT, REPLACED[i].library, HDR_NAME_N) &&
		    !strncmp((const char *)h + HDR_VER_AT, REPLACED[i].version, HDR_VER_N))
			return true;
	return false;
}

bool cst_other_core(const char *writer, const char *running, const char *cores)
{
	char one[64];
	const char *p = cores, *e;

	if (!writer || !writer[0] || !running || !cores) return false;
	/* The core running now wrote it: a resume as ever */
	if (cst_library(running) && !strcmp(cst_library(running), writer)) return false;
	while (p && *p) {
		size_t len;

		while (*p == ' ' || *p == '\t') p++;
		e = strchr(p, ',');
		len = e ? (size_t)(e - p) : strlen(p);
		while (len && (p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
		snprintf(one, sizeof one, "%.*s", (int)len, p);
		if (strcmp(one, running) && cst_library(one) && !strcmp(cst_library(one), writer))
			return true;
		p = e ? e + 1 : NULL;
	}
	return false;
}

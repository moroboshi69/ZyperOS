/* SPDX-License-Identifier: GPL-3.0-only */
/* See recsys.h. */
#include "recsys.h"

#include <string.h>
#include <unistd.h>

#include "device/profile.h"
#include "platform.h"

#if defined ZYPEROS_PROFILES_ALL || !defined ZYPEROS_VERSION
/* A computer's build, which has every handheld's profile and is no release */
static const char *g_version = "0-host";
#else
static const char *g_version = ZYPEROS_VERSION;
#endif

void recsys_version(const char *version) { g_version = version; }

static bool offered(unsigned what)
{
	return (plat_profile()->rec_measured & what) || strchr(g_version, '-');
}

bool recsys_any(void)
{
	const char *const *s = plat_profile()->rec_systems;

	return s && s[0] && offered(REC_GAMES);
}

bool recsys_screen(void) { return offered(REC_SCREEN); }

recsys recsys_of(const char *tag)
{
	const char *const *s = plat_profile()->rec_systems;

	if (access(plat_flag(RECSYS_ALL_FLAG), F_OK) == 0) return RECSYS_ALL;
	if (!recsys_any()) return RECSYS_NONE;
	for (; *s; s++)
		if (!strcmp(*s, tag)) return RECSYS_ON;
	return RECSYS_OFF;
}

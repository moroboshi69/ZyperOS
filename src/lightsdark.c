/* SPDX-License-Identifier: GPL-3.0-only */
/* Every LED light dark at once (src/lightsdark.h) */
#include "lightsdark.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "db.h"
#include "platform.h"
#include "sidelights.h"

static bool g_held;
static int g_kept = -1;   /* not read yet */

static bool kept(void)
{
	if (g_kept < 0) g_kept = db_get_int(db_dev(), LIGHTS_DARK_KEY, 0) != 0;
	return g_kept;
}

/* The state as a file, for a gauge that starts again meanwhile */
static void note(bool dark)
{
	const char *path = plat_flag(SIDE_LIGHTS_DARK_FILE);
	bool ok;

	if (dark) {
		FILE *f = fopen(path, "w");

		ok = f && fclose(f) == 0;
	} else {
		ok = unlink(path) == 0 || errno == ENOENT;
	}
	if (!ok) fprintf(stderr, "lights: %s: %s\n", path, strerror(errno));
}

static void say(void)
{
	const bool dark = g_held || kept();

	note(dark);
	plat_side_lights_say(dark ? SIDE_LIGHTS_DARK_ON : SIDE_LIGHTS_DARK_OFF);
}

static void keep(bool on)
{
	g_kept = on;
	if (!db_set_int(db_dev(), LIGHTS_DARK_KEY, on))
		fprintf(stderr, "lights: dark %s until the restart, the card did not take it\n", on ? "on" : "off");
}

/* The tree does not change while the launcher runs. ZYPEROS_DEVTOOLS_ROOT is
 * the stand-in tree a computer's shots and checks give. */
static bool one_goes_dark(void)
{
	static int known = -1;
	side_one c;

	if (known < 0) known = side_one_read(getenv("ZYPEROS_DEVTOOLS_ROOT"), &c) && c.dark;
	return known == 1;
}

bool side_lights_dark_can(void)
{
	return plat_side_light_parts() != 0 && (!plat_one_light() || one_goes_dark());
}

bool side_lights_dark(void) { return side_lights_dark_can() && (g_held || kept()); }

bool side_lights_dark_held(void) { return g_held; }

bool side_lights_dark_set(bool on)
{
	if (!side_lights_dark_can()) return false;
	if (g_held) return on;
	if (on == kept()) return true;
	keep(on);
	say();
	return true;
}

void side_lights_dark_end(void)
{
	if (!side_lights_dark_can() || !kept()) return;
	keep(false);
	if (!g_held) say();
}

void side_lights_dark_hold(bool on)
{
	g_held = on;
	say();
}

void side_lights_dark_start(void)
{
	/* Lit, and a file that says dark: the card did not keep the dark, and a
	 * gauge that was told of it still is. With no file nothing is said. */
	if (side_lights_dark() || access(plat_flag(SIDE_LIGHTS_DARK_FILE), F_OK) == 0) say();
}

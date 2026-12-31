/* SPDX-License-Identifier: GPL-3.0-only */
/* See capturelast.h. */
#include "capturelast.h"

#include "db.h"
#include "platform.h"

#include <stdio.h>
#include <string.h>

#define KEY_PATH "captures.last"
#define KEY_NAME "captures.last_name"
#define KEY_ON   "captures.last_on"

static unsigned g_gen;

unsigned captures_last_gen(void) { return g_gen; }

void captures_last_is(const alb_item *it, const char *name)
{
	char was[sizeof it->path];

	if (!alb_of_game(it) || it->days > 0 || it->lost) return;
	db_get_str(db_dev(), KEY_PATH, was, sizeof was, "");
	if (strcmp(was, it->path)) db_set_str(db_dev(), KEY_PATH, it->path);
	db_set_str(db_dev(), KEY_NAME, name);
	if (!db_get_int(db_dev(), KEY_ON, 0)) db_set_int(db_dev(), KEY_ON, 1);
	g_gen++;
}

void captures_last_passed(void)
{
	if (!db_get_int(db_dev(), KEY_ON, 0)) return;
	db_set_int(db_dev(), KEY_ON, 0);
	g_gen++;
}

bool captures_last(alb_item *it, char *name, size_t n, bool *latest)
{
	char path[sizeof it->path];

	db_get_str(db_dev(), KEY_PATH, path, sizeof path, "");
	if (!path[0] || !alb_one(P_CARD, path, -1, it)) return false;
	db_get_str(db_dev(), KEY_NAME, name, n, "");
	*latest = db_get_int(db_dev(), KEY_ON, 0) != 0;
	return true;
}

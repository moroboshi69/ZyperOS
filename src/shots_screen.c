/* SPDX-License-Identifier: GPL-3.0-only */
/* See src/shots_screen.h. */
#include "shots_screen.h"

static int g_taken = -1;

void shots_taken(void)
{
	g_taken = (g_taken > 0 ? g_taken : 0) + 1;
}

void shots_changed(void)
{
	if (g_taken < 0) g_taken = 0;
}

int shots_take_new(void)
{
	int was = g_taken;

	g_taken = -1;
	return was;
}

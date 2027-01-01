/* SPDX-License-Identifier: GPL-3.0-only */
/* Album's group on the home. See src/shots_screen.h. */
#include "shots_screen.h"

#include "shelfbuild.h"

bool shots_shelf(app *a, int s)
{
	return s >= 0 && s == shelf_shots_at(a);
}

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

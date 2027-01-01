/* SPDX-License-Identifier: GPL-3.0-only */
/* See nextcard.h. */
#include "nextcard.h"

#include <math.h>

void nc_reset(nextcard *c) { *c = (nextcard){ .index = -1 }; }

void nc_away(nextcard *c) { c->left = 0; }

bool nc_see(nextcard *c, int index, double at, double len, bool next)
{
	const double left = len - at;

	if (index != c->index) { nc_reset(c); c->index = index; }
	c->left = 0;
	if (len <= 0) return false;
	if (left > NC_BEFORE_S) { c->hidden = false; return false; }
	if (!next || c->hidden || len < 2 * NC_BEFORE_S) return false;
	/* Its last second says 1 until the next one starts */
	c->left = left > 1 ? (int)ceil(left) : 1;
	return true;
}

bool nc_hide(nextcard *c)
{
	if (!c->left) return false;
	c->hidden = true;
	c->left = 0;
	return true;
}

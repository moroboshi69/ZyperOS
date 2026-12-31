/* SPDX-License-Identifier: GPL-3.0-only */
/* See corner.h. */
#include "corner.h"

static int now, was;

void corner_taken(int left) { now = left; }
void corner_kept(void) { now = was; }
void corner_none(void) { now = was = 0; }
int  corner_left(void) { return now ? now : was; }

void corner_frame_end(void)
{
	was = now;
	now = 0;
}

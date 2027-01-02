/* SPDX-License-Identifier: GPL-3.0-only */
/* Loop and Trim: a part of a clip chosen, to play over and over or to save as
 * a clip of its own. Its rules, for a clip (src/main.c) and for a recorded one
 * (ZyperOS's src/video_player.c), which are one screen to who uses it: in
 * whatever both ends and the length are counted in, from the clip's start. */
#ifndef DIATOM_CLIPCUT_H
#define DIATOM_CLIPCUT_H

#include <stdbool.h>

#define CUT_LEAST 1.0              /* the shortest part, in seconds */

typedef struct {
	bool   on;                 /* the screen is open, or its part plays */
	bool   moved;              /* an end is another than what last played */
	bool   from_set, to_set;
	double from, to, len;
} clip_cut;

static inline void cut_open(clip_cut *c, double len)
{
	if (c->on && c->len == len) return;
	*c = (clip_cut){ .on = true, .moved = true, .to = len, .len = len };
}

/* What is asked for: 0 where it starts, 1 where it ends, 2 what to do with it */
static inline int cut_step(const clip_cut *c) { return c->to_set ? 2 : c->from_set ? 1 : 0; }

/* One end is at `at`. A start past the end has the clip's own end again.
 * False for a part shorter than `least`, and nothing is changed. */
static inline bool cut_set(clip_cut *c, bool start, double at, double least)
{
	const double from = start ? at : c->from;
	double to = start ? c->to : at;
	bool kept = true;

	if (start && to - from < least) { to = c->len; kept = false; }
	if (to - from < least) return false;
	c->from = from;
	c->to = to;
	if (start) c->from_set = true;
	else c->to_set = true;
	if (!kept) c->to_set = false;
	c->moved = true;
	return true;
}

/* Where it plays from, standing at `at` */
static inline double cut_play(clip_cut *c, double at)
{
	const bool anew = c->moved || at < c->from || at >= c->to;

	c->moved = false;
	return anew ? c->from : at;
}

/* There is a part to save: all of it is the clip there is */
static inline bool cut_saves(const clip_cut *c) { return c->from_set || c->to_set; }

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
/* See vidplace.h. */
#include "vidplace.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static void write_place(const char *track, double at, double len, vidplace_put put)
{
	char val[32] = "";

	if (at >= VIDPLACE_EDGE && (len <= 0 || at < len - VIDPLACE_EDGE))
		snprintf(val, sizeof val, "%.1f", at);
	put(track, val);
}

void vidplace_see(vidplace *v, const char *track, bool heard, bool playing, double at,
                  double len, bool now, vidplace_put put)
{
	bool fresh;

	if (!track) {
		v->track[0] = '\0';
		return;
	}
	/* The queue has moved on: the file before, at the second it was left */
	if (v->track[0] && strcmp(v->track, track)) {
		if (v->past && v->rest == VP_KEEPS) write_place(v->track, v->at, v->len, put);
		v->track[0] = '\0';
	}
	if (!heard) return;
	fresh = strcmp(v->track, track) != 0;
	if (fresh) {
		v->past = false;
		v->wrote = at;
		/* Opened held (after a power-off): its row says where already, or
		 * that it is watched */
		v->rest = playing ? VP_KEEPS : VP_RESTS;
	} else if (v->rest == VP_DONE && !playing) {
		v->rest = VP_RESTS;
	} else if (v->rest == VP_RESTS && (playing || fabs(at - v->at) >= 1)) {
		v->rest = VP_KEEPS;
	}
	if (v->rest != VP_KEEPS) {
		snprintf(v->track, sizeof v->track, "%s", track);
		v->past = at >= VIDPLACE_EDGE;
		v->playing = playing;
		v->at = at;
		v->len = len;
		return;
	}
	/* Back in its first minute from further on (Start Over): where it was
	 * is its place until it is past that minute again */
	if (!fresh && v->past && at < VIDPLACE_EDGE) {
		write_place(track, v->at, v->len, put);
		v->past = false;
		v->wrote = at;
	}
	if (at >= VIDPLACE_EDGE) v->past = true;
	/* Not written before the first minute is past: the row is from the time before */
	if (v->past && (now || fresh || playing != v->playing || fabs(at - v->wrote) >= VIDPLACE_EVERY)) {
		write_place(track, at, len, put);
		v->wrote = at;
	}
	snprintf(v->track, sizeof v->track, "%s", track);
	v->playing = playing;
	v->at = at;
	v->len = len;
}

void vidplace_marked(vidplace *v, const char *track, bool watched)
{
	if (!v->track[0] || strcmp(v->track, track)) return;
	/* Not watched, and it plays: it goes on, and has a place as it does */
	v->rest = !v->playing ? VP_RESTS : watched ? VP_DONE : VP_KEEPS;
}

void vidplace_ended(vidplace *v, const char *track, vidplace_put put)
{
	put(track, "");
	v->track[0] = '\0';
}

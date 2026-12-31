/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MP4HOME_H
#define ZYPEROS_MP4HOME_H

#include <stdbool.h>
#include "tween.h"

/* Only adjacent items share a glide. Wraps and changes of row land
 * immediately. The next input can take over a move in progress. */
static inline void mh_slide(tween *motion, int from, int to, unsigned ms, unsigned now)
{
	if (motion->to != from) tween_snap(motion, from);
	if (to == from + 1 || to == from - 1) tween_to(motion, to, ms, now);
	else if (to != from) tween_snap(motion, to);
}

/* Each page keeps a compact array of the destinations present on this card.
 * The first row contains the feature or the available video shortcuts. A home
 * with nothing used yet has the sections alone. */
typedef enum {
	MH_FEATURE,
	MH_MUSIC,
	MH_VIDEO,
	MH_BOOKS,
	MH_CAPTURES,
	MH_PHOTOS,
	MH_SEARCH,
	MH_MIX,
	MH_CONTINUE,
	MH_CLIPS,
	MH_SHOWS,
	MH_FILMS,
	MH_FOLDERS,
	MH_ADDED,
	MH_COUNT
} mh_item;

/* Equal widths where possible. Reserve only what a word that cannot
 * wrap needs, then divide the rest equally. Spread the rounding error. */
static inline void mh_widths(int *widths, const int *need, int count, int available)
{
	int left = available, remaining = count, total = 0;
	for (int i = 0; i < count; i++) { widths[i] = 0; total += need[i]; }
	if (total <= available) {
		for (;;) {
			int widest = -1;
			for (int i = 0; i < count; i++)
				if (!widths[i] && (widest < 0 || need[i] > need[widest])) widest = i;
			if (widest < 0 || need[widest] <= left / remaining) break;
			widths[widest] = need[widest];
			left -= need[widest];
			remaining--;
		}
	}
	int k = 0, edge = 0;
	for (int i = 0; i < count; i++) {
		if (widths[i]) continue;
		const int next = (++k * left + remaining / 2) / remaining;
		widths[i] = next - edge;
		edge = next;
	}
}

static inline int mh_first_row(const mh_item *items, int n)
{
	if (n > 1 && items[0] == MH_MIX && items[1] == MH_CONTINUE) return 2;
	return n > 0 && (items[0] == MH_FEATURE || items[0] == MH_MIX || items[0] == MH_CONTINUE);
}

static inline int mh_step(const mh_item *items, int n, int at, int dx, int dy, bool held, mh_item kind)
{
	const int split = mh_first_row(items, n);
	const int first = at < split ? 0 : split, end = at < split ? split : n;
	int i;

	if (n < 2 || at < 0 || at >= n) return at;
	if (dy) {
		if (held || !split || split == n) return at;
		if (first) return split == 2 && items[at] != MH_CLIPS ? 1 : 0;
		if (items[at] == MH_CONTINUE) kind = MH_SHOWS;
		if (items[at] == MH_MIX) kind = MH_CLIPS;
		for (i = split; i < n; i++)
			if (items[i] == kind) return i;
		return split;
	}
	if (at + dx >= first && at + dx < end) return at + dx;
	return held ? at : dx > 0 ? first : end - 1;
}

#endif

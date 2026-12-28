/* SPDX-License-Identifier: MIT */
/* A list's cursor, moved as the system's lists move (its design's section
 * on the menu panel): the rows are the app's to draw, the moves are here.
 *
 * A press of Up or Down moves a row, and from the last row a press goes
 * round to the first, from the first to the last. L1 and R1 move a window's
 * worth, to the end where less is left, and from the end a press goes round.
 * A direction held repeats after HOLD_MS: every 90 ms in its first second,
 * every 50 ms to two seconds and every 30 ms after, and it stops at the
 * list's end, where the next press goes round. The window is the fewest
 * rows away that still shows the cursor. */
#include "internal.h"

#include <SDL.h>

#define HOLD_MS 300
/* The time between two repeats of a direction held for `held` ms */
#define FIRST_MS 90
#define EVERY_MS(held) ((held) < HOLD_MS + 1000 ? FIRST_MS : (held) < HOLD_MS + 2000 ? 50 : 30)

static bool clamp(zy_scroll *l)
{
	const int cursor = l->cursor, top = l->top;

	if (l->count < 0) l->count = 0;
	if (l->rows < 1) l->rows = 1;
	if (l->cursor >= l->count) l->cursor = l->count - 1;
	if (l->cursor < 0) l->cursor = 0;
	if (l->top > l->cursor) l->top = l->cursor;
	if (l->top < l->cursor - l->rows + 1) l->top = l->cursor - l->rows + 1;
	if (l->top > l->count - l->rows) l->top = l->count - l->rows;
	if (l->top < 0) l->top = 0;
	return l->cursor != cursor || l->top != top;
}

/* `by` rows from the cursor: round the end for a press that starts on it,
 * and no further than the end otherwise */
static bool move(zy_scroll *l, int by, bool round)
{
	const int was = l->cursor, last = l->count - 1;
	int to = was + by;

	if (l->count < 2) return false;
	if (to > last) to = was == last && round ? 0 : last;
	if (to < 0) to = was == 0 && round ? last : 0;
	l->cursor = to;
	clamp(l);
	return to != was;
}

static int step_of(zy_button_id b, const zy_scroll *l)
{
	switch (b) {
	case ZY_UP: return -1;
	case ZY_DOWN: return 1;
	case ZY_L1: return -(l->rows > 0 ? l->rows : 1);
	case ZY_R1: return l->rows > 0 ? l->rows : 1;
	default: return 0;
	}
}

bool zy_scroll_press(zy_app *app, zy_scroll *list, const zy_event *event)
{
	int by;

	if (!app || !list || !event) return false;
	clamp(list);
	if (event->type == ZY_EV_UP && list->held == (int)event->button + 1) list->held = 0;
	if (event->type == ZY_EV_PAUSE || event->type == ZY_EV_RESUME) list->held = 0;
	if (event->type != ZY_EV_DOWN || !(by = step_of(event->button, list))) return false;
	/* The newest direction is the one that is held */
	list->held = (int)event->button + 1;
	list->since = list->last = zy__ms(app);
	return move(list, by, true);
}

bool zy_scroll_hold(zy_app *app, zy_scroll *list)
{
	bool moved;
	Uint32 now, held, every;
	zy_button_id b;

	if (!app || !list) return false;
	moved = clamp(list);
	if (!list->held) return moved;
	b = (zy_button_id)(list->held - 1);
	if (!zy_button(app, b)) {
		list->held = 0;
		return moved;
	}
	now = zy__ms(app);
	held = now - list->since;
	if (held < HOLD_MS) return moved;
	every = EVERY_MS(held);
	if (now - list->last < every && list->last != list->since) return moved;
	list->last = now;
	return move(list, step_of(b, list), false) || moved;
}

unsigned zy__scroll_glide(zy_app *app, const zy_scroll *list, unsigned ms)
{
	if (!app || !list || !list->held || !zy_button(app, (zy_button_id)(list->held - 1))) return ms;
	return ms * EVERY_MS(zy__ms(app) - list->since) / FIRST_MS;
}

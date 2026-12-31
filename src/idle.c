/* SPDX-License-Identifier: GPL-3.0-only */
/* See idle.h for why this is a file of its own. */
#include "idle.h"

bool idle_check(idle_clock *c, unsigned now_ms, bool input, bool charging)
{
	/* Whatever the setting is, and whatever holds the countdown */
	if (input || !c->started || now_ms - c->last_ms > IDLE_GAP_MS)
		c->used_ms = now_ms;

	if (c->seconds <= 0) {
		/* Still stamped, the countdown's start with it: the home asks with
		 * 0 on every pass (src/putdown.h has its time there), and a menu
		 * opened from it asks with Auto Off's a moment later. That is a
		 * whole countdown from here, not one that began hours ago. */
		c->started = true;
		c->last_ms = c->since_ms = now_ms;
		return false;
	}

	/* Before anything else: was anybody even asking?
	 *
	 * `started` rather than a zero last_ms. Zero is a time like any other -
	 * the one the counter takes as it wraps - and using it as "never called"
	 * made the tick after the wrap restart the countdown. Caught by the wrap
	 * case in tools/idle-check.c on the first run of that check. */
	if (!c->started || now_ms - c->last_ms > IDLE_GAP_MS)
		c->since_ms = now_ms;
	c->started = true;
	c->last_ms = now_ms;

	if (input || charging) {
		c->since_ms = now_ms;
		return false;
	}
	return now_ms - c->since_ms > (unsigned)c->seconds * 1000u;
}

void idle_use(idle_clock *c, unsigned now_ms)
{
	c->used_ms = now_ms;
}

unsigned idle_unused_ms(const idle_clock *c, unsigned now_ms)
{
	if (!c->started || now_ms - c->last_ms > IDLE_GAP_MS) return 0;
	return now_ms - c->used_ms;
}

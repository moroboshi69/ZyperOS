/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
#ifndef ZYPERNET_CAPTURE_H
#define ZYPERNET_CAPTURE_H

#include <stdbool.h>
#include <stdint.h>

/* A single producer owns this ring and its GPU resources. Submission
 * order, not fence completion order or wall time, decides what to show.
 * Never reuse a pending slot, even after a newer picture was delivered.
 * If the consumer releases the producer lock during readback it marks
 * its slot borrowed until readback completes.
 * Discard the resources before clearing the ring at a session boundary. */
enum { ZN_CAPTURE_SLOTS = 3 };
typedef struct {
	struct {
		uint64_t order;
		int64_t us;
		bool ready, borrowed;
	} slot[ZN_CAPTURE_SLOTS];
	uint64_t issued, delivered;
} zn_capture;

static inline int zn_capture_free(const zn_capture *c)
{
	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++)
		if (!c->slot[i].order && !c->slot[i].borrowed) return i;
	return -1;
}

static inline void zn_capture_submit(zn_capture *c, int slot, int64_t now_us)
{
	c->slot[slot].us = now_us;
	c->slot[slot].ready = false;
	c->slot[slot].order = ++c->issued;
}

static inline int64_t zn_capture_time(const zn_capture *c, int slot)
{
	return c->slot[slot].us;
}

static inline bool zn_capture_pending(const zn_capture *c, int slot)
{
	return c->slot[slot].order && !c->slot[slot].ready;
}

static inline void zn_capture_ready(zn_capture *c, int slot)
{
	c->slot[slot].ready = true;
}

static inline int zn_capture_take(zn_capture *c)
{
	int latest = -1;

	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) {
		if (!c->slot[i].ready) continue;
		if (c->slot[i].order > c->delivered) {
			latest = i;
			c->delivered = c->slot[i].order;
		}
		c->slot[i].ready = false;
		c->slot[i].order = 0;
	}
	return latest;
}

static inline void zn_capture_clear(zn_capture *c)
{
	*c = (zn_capture){0};
}

#endif

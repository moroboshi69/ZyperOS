/* SPDX-License-Identifier: GPL-3.0-only */
/* Share Games' USB-C cable, each end's job found from its port
 * (src/sharecable.h) */
#include "sharecable.h"

#include <stdio.h>
#include <string.h>

sharecable_end sharecable_end_of(bool asks, bool host, bool fed)
{
	if (asks || host) return SHARECABLE_END_GIVES;
	return fed ? SHARECABLE_END_FED : SHARECABLE_END_NONE;
}

void sharecable_use(sharecable *c, const sharecable_ops *ops)
{
	memset(c, 0, sizeof *c);
	c->ops = ops;
}

/* What was done on the port undone, and only that */
static void undo(sharecable *c)
{
	if (c->owes == SHARECABLE_OWES_JOIN) c->ops->join_end();
	else if (c->owes == SHARECABLE_OWES_HOST) c->ops->host_down();
	c->owes = SHARECABLE_OWES_NOTHING;
	c->end = SHARECABLE_END_NONE;
	c->self[0] = c->other[0] = '\0';
}

/* A start the port refused: not made again while the port reads the same
 * end for the same plug, so a port that keeps refusing is asked once */
static void refuse(sharecable *c, const sharecable_port *p)
{
	c->refused = p->end;
	c->refused_plug = p->plug;
}

/* Nothing begun: this end's job begun, if the port has one */
static void begin(sharecable *c, const sharecable_port *p)
{
	if (c->refused != SHARECABLE_END_NONE && (p->end != c->refused || p->plug != c->refused_plug))
		c->refused = SHARECABLE_END_NONE;
	if (p->end == SHARECABLE_END_NONE || c->refused != SHARECABLE_END_NONE) return;
	/* A port that is a host already powers what is on it: a plug that asks
	 * must be given power before anything can be on the bus, but here
	 * nothing is done until what is on it is a handheld */
	if (p->end == SHARECABLE_END_GIVES && !p->asks && !p->handheld) return;
	if (p->end == SHARECABLE_END_GIVES) {
		/* refused, nothing was done on the port */
		if (!c->ops->join_start()) {
			refuse(c, p);
			return;
		}
		c->owes = SHARECABLE_OWES_JOIN;
	} else {
		/* the try itself holds the port for the gadget: let go again */
		if (!c->ops->host_up()) {
			c->ops->host_down();
			refuse(c, p);
			return;
		}
		c->owes = SHARECABLE_OWES_HOST;
	}
	c->end = p->end;
	c->st = SHARECABLE_COMING;
}

void sharecable_tick(sharecable *c, bool want)
{
	sharecable_port p;
	unsigned now;
	int r = 0;

	if (!c->ops) return;
	if (!want) {
		if (c->owes != SHARECABLE_OWES_NOTHING) undo(c);
		c->st = SHARECABLE_OFF;
		c->end = c->refused = SHARECABLE_END_NONE;
		c->at = 0;
		return;
	}
	now = c->ops->now();
	if (c->at && now - c->at < SHARECABLE_LOOK_MS) return;
	c->at = now ? now : 1;
	c->ops->port(&p);
	if (!p.can) {
		if (c->owes != SHARECABLE_OWES_NOTHING) undo(c);
		c->st = SHARECABLE_OFF;
		return;
	}
	if (c->st == SHARECABLE_OFF) c->st = SHARECABLE_WAITING;
	if (c->st == SHARECABLE_UP) {
		/* The cable out: it waits for it again from the next look on */
		if (c->ops->out(c->end == SHARECABLE_END_FED)) {
			undo(c);
			c->st = SHARECABLE_GONE;
		}
		return;
	}
	/* The port reads another end than the one begun (the plug went, or
	 * power comes in where it was to be given): that one's job undone */
	if (c->st == SHARECABLE_COMING && p.end != c->end) {
		undo(c);
		c->st = SHARECABLE_WAITING;
	}
	if (c->st != SHARECABLE_COMING) {
		begin(c, &p);
		return;
	}
	/* Its network on its way. Only a handheld's: what the giving end powers
	 * says so on its bus first, and a computer that feeds the fed end is
	 * waited out. */
	if (!p.handheld) return;
	if (c->end == SHARECABLE_END_GIVES) {
		r = c->ops->join_poll(c->self, sizeof c->self, c->other, sizeof c->other);
		if (r < 0) {
			undo(c);
			c->st = SHARECABLE_WAITING;
			return;
		}
	} else if (c->ops->host_addr(c->self, sizeof c->self, c->other, sizeof c->other)) {
		r = 1;
	}
	if (r > 0 && c->self[0] && c->other[0]) {
		c->st = SHARECABLE_UP;
		c->ups++;
	} else {
		c->self[0] = c->other[0] = '\0';
	}
}

sharecable_state sharecable_now(const sharecable *c) { return c->st; }
sharecable_end   sharecable_end_now(const sharecable *c) { return c->end; }
sharecable_owed  sharecable_owes(const sharecable *c) { return c->owes; }
unsigned         sharecable_ups(const sharecable *c) { return c->ups; }

bool sharecable_addrs(const sharecable *c, char *self, unsigned sn, char *other, unsigned on)
{
	bool up = c->st == SHARECABLE_UP;

	if (sn) snprintf(self, sn, "%s", up ? c->self : "");
	if (on) snprintf(other, on, "%s", up ? c->other : "");
	return up;
}

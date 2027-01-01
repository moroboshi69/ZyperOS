/* SPDX-License-Identifier: GPL-3.0-only */
/* Turning the handheld off from the screen (src/powerask.h) */
#include "powerask.h"

#include "confirmq.h"
#include "usbpower.h"

/* What the question is asked over, with word of it going off meanwhile */
typedef struct {
	const menu_style *over;
	void *ctx;
	bool off;
} power_asked;

static void off_now(app *a, power_asked *q)
{
	q->off = true;
	if (q->over && q->over->on_power) q->over->on_power(a, q->ctx);
	else power_off(a);
}

static void ask_backdrop(app *a, void *ctx, float k)
{
	power_asked *q = ctx;

	q->over->backdrop(a, q->ctx, k);
}

/* POWER, Auto Off or an empty battery while it asks */
static menu_result ask_power(app *a, void *ctx)
{
	off_now(a, ctx);
	return MENU_DONE;
}

bool power_ask(app *a, const menu_style *over, void *ctx)
{
	power_asked asked = { over, ctx, false };
	const menu_style st = { .backdrop = over && over->backdrop ? ask_backdrop : NULL, .on_power = ask_power };
	usbpower_guard guard;
	char q[256];

	cq_text(CQ_POWER_OFF, q, sizeof q);
	/* A direction or A still held from the screen before answers nothing */
	ask_guard_start(a, &guard);
	if (confirm_ask_ex(a, CQ_POWER_OFF, q, &st, &asked, &guard) == CQ_RIGHT) off_now(a, &asked);
	g_tiles_hints = true;   /* off for the guard's first half second */
	return asked.off;
}

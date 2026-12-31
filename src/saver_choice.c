/* SPDX-License-Identifier: GPL-3.0-only */
/* Screensaver Shows' choices, shown as the cursor rests. See src/saver_choice.h. */
#include "saver_choice.h"

#include "panel.h"
#include "platform.h"
#include "restdemo.h"
#include "saver_pick.h"
#include "saver_screen.h"
#include "tourdraw.h"

#include <string.h>

static struct {
	bool     on;        /* the list is open and the shows made */
	int      k;         /* the cursor's choice */
	restdemo d;
	bool     takes;     /* A came with it up: the list has it once it is small */
	bool     drew;      /* the last pass had something to show */
	SDL_FRect small;    /* the small picture, where the list last drew it */
	bool     posed;     /* a shot's, at `now` */
	uint32_t now;
} g_sc = { .k = -1 };

static uint32_t choice_now(void) { return g_sc.posed ? g_sc.now : plat_now_ms(); }

/* The line fills, or the picture is on its way; a moment more, so its last
 * place is drawn too */
#define SETTLE_MS 50

static bool choice_moves(int k, uint32_t now)
{
	return restdemo_line(&g_sc.d, k, now) > 0.0f || (int)(int32_t)(now - g_sc.d.t0) < g_sc.d.ms + SETTLE_MS;
}

static void choice_at(void *app_, int k)
{
	app *a = app_;
	const uint32_t now = plat_now_ms();
	int want;

	if (k < 0) {
		if (g_sc.on) saver_demo_end();
		memset(&g_sc, 0, sizeof g_sc);
		g_sc.k = -1;
		return;
	}
	if (!g_sc.on) {
		g_sc.on = true;
		restdemo_init(&g_sc.d, now);
		g_sc.d.can = saver_demo_begin(a);
	} else if (k != g_sc.k) {
		restdemo_shut(&g_sc.d, now);
		restdemo_rest(&g_sc.d, now);
		g_sc.takes = false;
	}
	g_sc.k = k;
	restdemo_tick(&g_sc.d, k, now);
	want = restdemo_want(&g_sc.d, k, now);
	g_sc.d.can = saver_demo_step(a, want, restdemo_at(&g_sc.d, now) > 0.0f && g_sc.d.of == want, now);
	/* Every frame while the line fills or the picture grows or goes back, and
	 * the one after without it; once it is whole, at the show's own pace: the
	 * shelf and the panel under it are drawn again each time */
	if (want >= 0) redraw_at(choice_moves(k, now) ? now : saver_demo_next(now));
	else if (g_sc.drew) redraw_at(now);
	g_sc.drew = want >= 0;
}

/* The picture over the list has the buttons while it is up. Up and Down go on
 * to the next, as with it small, and the levels, POWER and HOME do their own
 * work. A takes this one: it goes back into its small picture first, and the
 * list has its A as it lands. Any other button puts it back. */
static bool choice_press(void *app_, int k)
{
	app *a = app_;
	const uint32_t now = plat_now_ms();
	bool any = false, accept;
	int b;

	(void)k;
	if (g_sc.takes && restdemo_at(&g_sc.d, now) <= 0.0f) {
		g_sc.takes = false;
		a->in.pressed[IN_ACCEPT] = true;
		return true;
	}
	if (!g_sc.on || !(g_sc.takes || restdemo_up(&g_sc.d))) return false;
	accept = a->in.pressed[IN_ACCEPT];
	for (b = 0; b < IN_COUNT; b++) {
		if (b == IN_UP || b == IN_DOWN || b == IN_POWER || b == IN_HOME || b == IN_VOLUP || b == IN_VOLDN ||
		    b == IN_BRIGHTUP || b == IN_BRIGHTDN) continue;
		any = any || a->in.pressed[b];
		a->in.pressed[b] = false;
	}
	if (!any || g_sc.takes) return any;
	restdemo_shut(&g_sc.d, now);
	if (accept) g_sc.takes = true;
	else uisound_play(DS_SOUND_BACK);
	return true;
}

static void choice_small(void *app_, int k, int x, int y, int w, int h)
{
	app *a = app_;
	const float line = g_sc.on ? restdemo_line(&g_sc.d, k, choice_now()) : 0.0f;

	g_sc.small = (SDL_FRect){ (float)x, (float)y, (float)w, (float)h };
	saver_pick_draw(a->r, k, &(SDL_Rect){ x, y, w, h });
	if (line > 0.0f) tour_demo_ring(a->r, &g_sc.small, DS_RADIUS_ROW, 0.0f, 0.0f, line);
}

static void choice_over(void *app_)
{
	if (g_sc.on)
		tour_demo_draw(((app *)app_)->r, &g_sc.small, DS_RADIUS_ROW, restdemo_at(&g_sc.d, choice_now()),
		               saver_demo_picture(), true, true);
}

const ds_hover SAVER_CHOICE_HOVER = {
	.draw = choice_small, .at = choice_at, .press = choice_press, .over = choice_over,
};

void saver_choice_pose(app *a, int k, int ms)
{
	if (g_sc.posed) return;
	g_sc.posed = g_sc.on = true;
	g_sc.now = plat_now_ms();
	g_sc.k = k;
	restdemo_init(&g_sc.d, g_sc.now - (uint32_t)(ms < 0 ? -ms : ms));
	g_sc.d.can = 1u << k;
	if (ms < 0) return;
	g_sc.d.of = k;
	restdemo_go(&g_sc.d, 1.0f, DS_MS_DEMO_OPEN, g_sc.now - (uint32_t)ms);
	saver_demo_shot(a, k);
}

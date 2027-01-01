/* SPDX-License-Identifier: GPL-3.0-only */
/* See putdown_home.h. */
#include "putdown_home.h"

#include "db.h"
#include "heat.h"
#include "idle.h"
#include "link_screen.h"
#include "mp4c.h"
#include "panel.h"
#include "platform.h"
#include "powerscreens.h"
#include "putdown.h"
#include "record.h"
#include "saver.h"
#include "saver_screen.h"
#include "shareview_screen.h"
#include "shelf_draw.h"
#include "snaps.h"
#include "taskhold.h"
#include "tour.h"
#include "xfer_screen.h"
#include "zyperdraw.h"

#include <stdio.h>
#include <string.h>

int  g_saver_play_s = PUTDOWN_PLAY_NEW_S;
bool g_saver_cable;

static putdown g_pd;
static bool g_dimmed;      /* the light is at its floor for the home */
static bool g_dark;        /* and off */

/* ---- the settings ---------------------------------------------------------- */

void putdown_load(int auto_off)
{
	db *dev = db_dev();
	const int kept = db_get_int(dev, "saver.play", -1), saver = g_saver_s;
	/* A card nobody has set up yet. An older card whose tutorial is new to it
	 * is told by a time it kept; one that kept none has the two that 1.1.2
	 * shipped, and a longer screensaver ends no sooner than those. */
	const bool fresh = !db_get_int(dev, TOUR_DONE_KEY, 0) && db_get_int(dev, "saver", -1) < 0 && db_get_int(dev, "autooff", -1) < 0;

	g_saver_play_s = putdown_play_kept(kept, saver, auto_off, fresh);
	g_saver_s = putdown_saver_kept(kept, saver, auto_off);
	g_saver_cable = db_get_int(dev, "saver.cable", 0) != 0;
	if (kept < 0 && fresh) db_set_int(dev, "saver.play", g_saver_play_s);
}

void putdown_pin(void)
{
	db *dev = db_dev();

	if (db_get_int(dev, "saver.play", -1) >= 0) return;
	db_set_int(dev, "saver.play", g_saver_play_s);
	db_set_int(dev, "saver", g_saver_s);
}

void putdown_play_save(int seconds)
{
	putdown_pin();
	db_set_int(db_dev(), "saver.play", seconds);
}

void putdown_cable_save(bool until_press)
{
	putdown_pin();
	db_set_int(db_dev(), "saver.cable", until_press);
}

/* ---- the pass --------------------------------------------------------------- */

void putdown_home_passed(void) { g_pd.last_ms = plat_now_ms(); }

void putdown_home_light(const char *why)
{
	if (!g_dimmed && !g_dark) return;
	plat_backlight_dim(false);
	if (g_dark) plat_backlight(true, why);
	g_dimmed = g_dark = false;
}

/* Any button, and a stick off its middle (idle_due says why). Under the
 * screensaver the volume and the brightness do their own work and leave it
 * be: they are not somebody who wants the home back. */
static bool pressed(const app *a, bool saver)
{
	for (int b = 0; b < IN_COUNT; b++) {
		if (saver && (b == IN_VOLUP || b == IN_VOLDN || b == IN_BRIGHTUP || b == IN_BRIGHTDN)) continue;
		if (a->in.pressed[b] || a->in.down[b]) return true;
	}
	return plat_sticks_pushed();
}

home_step putdown_home(app *a)
{
	const putdown_set set = { .saver_s = g_saver_s, .play_s = g_saver_play_s, .off_s = a->auto_off, .cable_on = g_saver_cable };
	const unsigned now = plat_now_ms();
	const putdown_stage was = g_pd.stage;
	putdown_in in = { .input = pressed(a, was == PUTDOWN_SAVER) || plat_lid_opened(), .cable = on_charger() };
	int pct = -1;
	bool charging = false, woke;

	if (!battery_now(&pct, &charging)) pct = -1;
	in.hold = screenshare_watched() || record_runs() || link_desk_holds_idle();
	in.work = mp4c_playing() || g_xs.on || long_task_busy();
	in.low = saver_low_battery(pct, in.cable) || saver_spent();
	in.video = shelf_video_playing();
	in.full = in.cable && was == PUTDOWN_SAVER && charge_home_full();

	switch (putdown_step(&g_pd, &set, &in, now, &woke)) {
	case PUTDOWN_LIT:
		if (in.input) saver_fresh();
		if (!woke) return HOME_LIT;
		fprintf(stderr, "putdown: lit again (%s)\n", in.input ? "a button" : in.hold ? "somebody watches, or it is recorded" : "the cable, or another screen");
		saver_stop(a, "the screen was lit again");
		putdown_home_light("home wake");
		if (in.input) {
			idle_use(&a->idle, now);        /* what lit it is spent here, and is somebody */
			plat_input_flush();
			memset(&a->in, 0, sizeof a->in);
		}
		return HOME_WAKE;
	case PUTDOWN_SAVER:
		if (was != PUTDOWN_SAVER) charge_dark_began();
		return HOME_SAVER;
	case PUTDOWN_DIM:
		if (was != PUTDOWN_DIM) {
			fprintf(stderr, "putdown: dim\n");
			plat_backlight_dim(true);
			g_dimmed = true;
		}
		return saver_up() ? HOME_SAVER : HOME_LIT;
	case PUTDOWN_DARK:
		if (g_dark) return HOME_DARK;
		fprintf(stderr, "putdown: the screen off (%s)\n", in.cable ? "on the cable" : in.work ? "something works" : "Auto Off is at Never");
		saver_stop(a, "the screen went dark");
		snap_off();
		plat_backlight(false, "home dark");
		screenshare_leave(SCREENSHARE_WAY_DARK);    /* no sign of it in the dark: no share */
		g_dark = true;
		charge_dark_began();
		return HOME_GO_DARK;
	case PUTDOWN_OFF:
		/* From dim to off: the send-off keeps the low light, and nothing
		 * lights the panel again behind it */
		saver_stop(a, "the power goes off");
		g_dimmed = g_dark = false;
		return HOME_OFF;
	}
	return HOME_LIT;
}

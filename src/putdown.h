/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PUTDOWN_H
#define ZYPEROS_PUTDOWN_H

#include <stdbool.h>

/* What the home does when nobody presses a button (DESIGN.md 11.37): one
 * clock, one order.
 *
 *     the home  >  the screensaver  >  dim  >  the screen off  >  the power off
 *
 * There were two clocks, the screensaver's and Auto Off's, each counting
 * from the same press with a setting of its own, in two tabs of MENU. A
 * screensaver as long as Auto Off's time was never seen, one that was meant
 * to stay on a desk needed Auto Off at Never, and Auto Off ended every one of
 * them at its own time without a word.
 *
 * Here the screensaver's time counts from the moment it comes, so no pair of
 * settings can be in the wrong order, and nothing ends it early but a press,
 * a low battery or a hot chip. The dim comes AFTER the whole of it, never in
 * its place: the screensaver is there to be watched. Auto Off's time is the
 * one of games and menus, and of a home with the screensaver off.
 *
 * NOBODY'S HANDHELD POWERS OFF SOONER THAN IT DID with the two clocks: the
 * times of a card that had them are read by putdown_play_kept, and
 * tools/putdown-check.c runs the old rule beside this one over every pair.
 *
 * Decisions only, with no screen and no device in it. Who asks, and does
 * what the answer says, is the shelf's loop (src/main.c). */

#define PUTDOWN_UNTIL_PRESS 0            /* Plays For: no end of its own */
#define PUTDOWN_PLAY_NEW_S  300          /* Plays For on a new card */
#define PUTDOWN_DIM_MS      (20u * 1000u)

typedef struct {
	int  saver_s;    /* Screensaver: seconds before it comes, 0 for off */
	int  play_s;     /* Plays For: seconds, or PUTDOWN_UNTIL_PRESS */
	int  off_s;      /* Auto Off: seconds, 0 for never */
	bool cable_on;   /* on the charger it plays until a press */
} putdown_set;

typedef struct {
	bool input;      /* any button or stick, as idle_check's */
	bool cable;      /* on the charger */
	bool hold;       /* somebody is there with no button: a watched share, a recording */
	bool work;       /* a download, music: the power stays, the light need not */
	bool low;        /* a low battery, a hot chip or nothing to show: no
	                  * screensaver, and one that plays ends */
	bool video;      /* a snap plays in the Video view, which it would cover */
	bool full;       /* the charge is over, on a charger that cannot end it
	                  * with the handheld on */
} putdown_in;

typedef enum {
	PUTDOWN_LIT,     /* the home, at the player's own light */
	PUTDOWN_SAVER,   /* the screensaver, at the same light */
	PUTDOWN_DIM,     /* the last PUTDOWN_DIM_MS, what was there at its dimmest */
	PUTDOWN_DARK,    /* the backlight off, the handheld on */
	PUTDOWN_OFF      /* power off */
} putdown_stage;

typedef struct {
	putdown_stage stage;
	unsigned since_ms;    /* the last press, or what counts as one */
	unsigned last_ms;     /* when putdown_step was last called */
	unsigned dim_ms;      /* when the dim began */
	unsigned worked_ms;   /* the last moment something worked... */
	bool     worked;      /* ...since the last press */
	bool     ended;       /* `low` ended the screensaver since the last press */
	bool     watched;     /* a video played at the last call */
	bool     cable;       /* as it was at the last call */
	bool     started;
} putdown;

/* One pass of the shelf's loop. The stage it is in now. `*woke` is true when
 * a press, or the cable, lit a dim or dark screen again: that press is spent
 * and does nothing else.
 *
 * A gap between calls longer than IDLE_GAP_MS starts over, lit, as
 * idle_check's: a menu or a game had the screen. Milliseconds from any
 * monotonic source, which may wrap. */
putdown_stage putdown_step(putdown *p, const putdown_set *set, const putdown_in *in, unsigned now_ms, bool *woke);

/* Plays For's rungs: 1, 2, 5, 10, 30 minutes, 1 hour, until a press. The next
 * one in `dir`, clamped at both ends; a time between two rungs, which an
 * older card can have, goes to the nearest that way. */
int putdown_play_step(int seconds, int dir);

/* Plays For as a card has it. `kept` is its own setting, -1 for none: a card
 * from before it (1.1.2) had only the other two, and its screensaver played
 * from its own time to Auto Off's. `new_card` has PUTDOWN_PLAY_NEW_S. */
int putdown_play_kept(int kept, int saver_s, int off_s, bool new_card);

/* ...and that card's Screensaver: one as long as Auto Off's time, or longer,
 * was never seen, so it is off. */
int putdown_saver_kept(int kept_play, int saver_s, int off_s);

#endif

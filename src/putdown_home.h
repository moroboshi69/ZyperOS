/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PUTDOWN_HOME_H
#define ZYPEROS_PUTDOWN_HOME_H

/* The home when nobody presses a button: src/putdown.h's rules asked with
 * what the handheld says (the buttons, the cable, the battery, what is at
 * work), and the panel's light put as they answer. The code is
 * src/putdown_home.c; the shelf's loop (src/main.c) does the rest. */
#include "app.h"

typedef enum {
	HOME_LIT,        /* carry on: the shelf, dim or not */
	HOME_SAVER,      /* carry on: the screensaver has the pass, dim or not */
	HOME_GO_DARK,    /* the light just went off: skip the pass */
	HOME_DARK,       /* still dark: what works behind it, a wait, skip the pass */
	HOME_WAKE,       /* lit again, the press spent: skip the pass, draw */
	HOME_OFF         /* power off */
} home_step;

/* One pass of the shelf's loop, after its input poll */
home_step putdown_home(app *a);

/* The pass the screensaver just had is over: a long one, its next clip
 * opening, is not another screen's (saver_beat, src/saver.h) */
void putdown_home_passed(void);

/* The player's own light, at once: another screen has the panel, or a game
 * is about to. Nothing when the home did not dim it. */
void putdown_home_light(const char *why);

/* The three settings, as the card has them, read at the start: a card from
 * before Plays For keeps the times it had (putdown_play_kept). `auto_off` is
 * the one it was read with. */
void putdown_load(int auto_off);
void putdown_play_save(int seconds);
void putdown_cable_save(bool until_press);

/* Before Screensaver or Auto Off is changed: what an older card's two times
 * come to is written down, or the next start would read the changed pair as
 * the old one */
void putdown_pin(void);

extern int  g_saver_play_s;    /* Plays For: seconds, or PUTDOWN_UNTIL_PRESS */
extern bool g_saver_cable;     /* on the charger, until a press */

#endif

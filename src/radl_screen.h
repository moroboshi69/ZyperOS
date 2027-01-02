/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RADL_SCREEN_H
#define ZYPEROS_RADL_SCREEN_H

/* MENU > Achievements: one page that downloads every game's RetroAchievements
 * set ahead of time, so achievements work offline (src/radl.h) - its plan, its
 * run and what it did, the account behind Y. The run is src/radl.c. */
#include "app.h"
#include "panel.h"

/* --radl-page STATE: the page drawn on stand-in systems (radl_page_shot) */
extern int shot_radl_page;
void radl_page_shot(app *a);
/* The page opened from Downloads' Achievements row: B is Back. The run on
 * `cfg`'s systems (`only` one console's folder, or NULL), with no plan
 * counted first: false when nobody is signed in, no network, or it could
 * not start. What the last run did, as it ended. */
#include "radl.h"
menu_result radl_screen_from_downloads(app *a);
bool radl_start_run(app *a, const systems_cfg *cfg, const char *only);
void radl_last(radl_progress *out);

#endif

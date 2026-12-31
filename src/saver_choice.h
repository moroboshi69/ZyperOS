/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SAVER_CHOICE_H
#define ZYPEROS_SAVER_CHOICE_H

/* Screensaver Shows' list in MENU (DESIGN.md 11.3): each choice's small
 * picture beside the list (src/saver_pick.h), and the cursor resting on one
 * shows it running, as the tutorial's screensaver step does. When it is
 * shown is src/restdemo.h's, how it looks src/tourdraw.h's and what runs in
 * it src/saver_screen.h's, the tutorial's own three. */
#include "app.h"
#include "ds/hover.h"

extern const ds_hover SAVER_CHOICE_HOVER;

/* A host shot's (--pick-demo MS): choice `k` grown for `ms`, or below 0 its
 * line -ms along */
void saver_choice_pose(app *a, int k, int ms);

#endif

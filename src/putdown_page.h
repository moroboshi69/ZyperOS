/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PUTDOWN_PAGE_H
#define ZYPEROS_PUTDOWN_PAGE_H

/* What the handheld does when nobody presses a button, on one page (DESIGN.md
 * 11.38): three tabs, Home, Charger and Game, each with its line of pictures
 * - what the screen does, in order, and for how long - over at most three
 * rows. The rules are src/putdown.h's. */
#include "app.h"
#include "menu.h"

typedef enum { PUTDOWN_TAB_HOME, PUTDOWN_TAB_CHARGER, PUTDOWN_TAB_GAME, PUTDOWN_TABS } putdown_tab;

/* MENU > Display > Screensaver opens it on Home, MENU > System > Auto Off on
 * Game */
void putdown_page(app *a, putdown_tab on);

/* Those two rows' own choices, in MENU's words, and a step of either, as Left
 * and Right on them take it: false at an end */
menu_choice putdown_menu_saver(void);
menu_choice putdown_menu_off(const app *a);
bool putdown_saver_step(int d);
bool putdown_off_step(app *a, int d);

/* Screensaver Shows' choices, its list's pictures and notes with them
 * (src/sysmenu_screen.c) */
menu_choice saver_shows_choice(void);
/* The home in small, inside `in` (src/sysmenu_screen.c) */
void home_small_draw(app *a, const SDL_Rect *in);

/* For the host: a shot's tab and row, with the row's choices, NULL for none,
 * and as a handheld that must turn off to end a charge (plat_charge_needs_off);
 * the rows' report; the lists' sweep */
const menu_choice *putdown_page_shot(app *a, putdown_tab tab, int sel, bool needs_off);
void putdown_rows_report(app *a);
void putdown_hover_sweep(app *a);

#endif

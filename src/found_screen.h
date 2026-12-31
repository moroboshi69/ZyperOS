/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_FOUND_SCREEN_H
#define ZYPEROS_FOUND_SCREEN_H

/* MP4's Search (DESIGN.md 11.93): what is typed is looked for in all of it,
 * songs, videos, audiobooks, captures and photos, best first, with a tab for
 * each that has something. A capture is found by its game, which opens as
 * Only This Game, and a clip by its own name too; a photo by its folder of
 * Pictures or its file's name. */
#include "app.h"

typedef enum { FOUND_ALL, FOUND_MUSIC, FOUND_VIDEOS, FOUND_CAPTURES, FOUND_PHOTOS, FOUND_TABS } found_tab;

/* The keyboard, then what it found, on the tab `from` where that has
 * something; B there is the keyboard again with the words still in it */
mp4_exit found_search(app *a, found_tab from);

/* One frame of what `query` finds, for a shot */
void found_shot(app *a, const char *query, found_tab tab);

#endif

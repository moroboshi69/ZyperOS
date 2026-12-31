/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_STORE_PIC_H
#define ZYPEROS_STORE_PIC_H

/* The pictures of the store's states (DESIGN.md 11.103, 11.104). I asked for
 * more illustration where the store had words alone: a state says itself
 * before its sentence is read.
 *
 * Nothing here is drawn by hand. Zyper is his own module's (src/zyper.h),
 * in the poses he already has: at rest, the rig's failure (his head cocked
 * further, his tongue in), and the other way with his tongue in, as at a
 * wrong PIN. The things beside him are design/pixel/store's sprites
 * (src/ds/pixel.h), on his own cells and standing on his line, as the
 * laptop stands beside him on the Board.
 *
 * Where a player waits or can do something, one part of the thing moves, a
 * whole cell at a time and with its weight: it starts, runs past, and
 * settles (design/pixel/parts). He is still. A picture asks for its next
 * drawing at the time its part moves next, and for none in between.
 *
 * On the store's front a state is one picture over its words, in the page's
 * middle: Zyper a page's size (DS_PAGE_ZYPER_H) and the thing beside him.
 * On an app's page a state has its thing alone, in the box a row of what an
 * app asks for gives its picture. */

#include "app.h"
#include "ds/pixel.h"

#include <SDL.h>
#include <stdbool.h>

typedef enum {
	STORE_PIC_NONE,
	STORE_PIC_LOADING,        /* the list is being fetched: at rest, the shop's shutter goes up */
	STORE_PIC_OFFLINE,        /* no network: the failure's look, the world's color rises and sinks */
	STORE_PIC_FAILED,         /* the store not reached: the same look, the world */
	STORE_PIC_REFUSED,        /* a list not trusted: he looks away from a torn sheet */
	STORE_PIC_NEEDS_SYSTEM,   /* a newer ZyperOS: at rest, a handheld with an arrow up */
	STORE_PIC_NO_STORE,       /* no store in this system: the failure's look, a shop shut */
	STORE_PIC_EMPTY,          /* a tab with nothing: at rest, a box standing empty */
	STORE_PIC_NONE_INSTALLED, /* no app on the card: at rest, a first key finds its seat */
	STORE_PIC_CLOSED,         /* a handheld that starts no apps yet: at rest, a shop shut, its lock swings */
} store_pic;

/* The room a picture takes over its words, in units: the same for every
 * state, so the words of one stand where another's do; 0 for none */
int store_pic_height(store_pic p);

/* The picture about `cx`, its room's top at `top`, `at_ms` after the state
 * came up. With Zyper off in the look, the thing alone. */
void store_pic_draw(app *a, store_pic p, int cx, int top, unsigned at_ms);

/* Whether a part of the picture moves, and then in how many milliseconds
 * from `at_ms` it next does: when the page is to be drawn again. The same
 * of an app's page's picture of no room. */
bool store_pic_moves(store_pic p, unsigned at_ms, unsigned *next);
unsigned store_pic_full_next(unsigned at_ms);

/* A state's thing on an app's page: `thing` in a row's box from `x`, about
 * `cy`. `full`: the card with no room, and under it a bar that fills in
 * warning and bumps the card as it comes to its end, `at_ms` after the page
 * first said so. */
int  store_pic_row_width(void);
int  store_pic_row_height(bool full);
void store_pic_row_draw(SDL_Renderer *r, ds_pixel thing, bool full, int x, int cy, unsigned at_ms);

#endif

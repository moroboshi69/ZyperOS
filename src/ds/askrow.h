/* SPDX-License-Identifier: GPL-3.0-only */
/* A row of what an app asks for (DESIGN.md 11.104, 11.105): the thing's
 * picture, its name in **meta** **text**, and at the row's end the maker's
 * reason in **support** **text-dim**. On an app's page under "It asks for",
 * and in a question between its words and its answers.
 *
 * The picture is pixel art of design/pixel/asks/ (src/ds/pixel.h), in color,
 * the same in both themes, from the row's left and in the row's middle: no
 * tile under it, as a Storage row's picture has none. It stands beside two
 * lines, the name and the reason under it, so a row with a picture is one
 * height whatever is asked: a line of reason's room under the name, used or
 * not.
 *
 * Nothing is cut. A reason is 60 characters at most (docs/apps.md): it
 * goes under the name, on one line or two, and a second line makes the row
 * as much taller. A word after the name in **accent-ink** ("Added") marks
 * what a waiting update adds.
 *
 * One thing has a sentence of the system's own under the rows, which says
 * what a yes to it means: The whole card (11.105), the one thing an app can
 * ask for that can lose a player's files. In **support** **text-soft**,
 * from the rows' left and as wide as they are, on as many lines as it needs.
 *
 * Part of the design system (src/ds/, DESIGN.md "Where each part lives"). */
#ifndef ZYPEROS_DS_ASKROW_H
#define ZYPEROS_DS_ASKROW_H

#include <SDL.h>
#include <stdbool.h>

#include "ds/pixel.h"

typedef struct {
	ds_pixel art;         /* DS_PIXEL_NONE for none */
	const char *name;
	const char *reason;   /* NULL or "" for none */
	const char *tag;      /* after the name, in accent-ink; NULL for none */
	bool soft;            /* the name in text-soft: a line that is no thing ("Nothing beyond its own folder") */
} ds_ask_row;

/* How tall the row is in a column `w` wide: the name's line, `row_h` (64,
 * the page's and a question's), and under it a line of **support** for the
 * reason, or two where it takes two; a row with no picture and no reason
 * is `row_h` alone. `art`: the picture's box (DS_APP_ASK_ART,
 * DS_CONFIRM_ASK_ART); 0 for a row with none. */
int ds_ask_row_height(const ds_ask_row *row, int w, int row_h, int art);
/* Drawn from (x, y), `w` wide */
void ds_ask_row_draw(SDL_Renderer *r, const ds_ask_row *row, int x, int y, int w, int row_h, int art);

/* The sentence under the rows: how tall it is in a column `w` wide, the air
 * over it counted (0 for NULL or ""), and drawn from (x, y) */
int ds_ask_note_height(const char *note, int w);
void ds_ask_note_draw(SDL_Renderer *r, const char *note, int x, int y, int w);

#endif

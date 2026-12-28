/* SPDX-License-Identifier: GPL-3.0-only */
/* Pixel art as a mark: a sprite of design/pixel/ (src/pixelart.h, made from
 * it by design/tools/pixelart.py) drawn in whole cells, a whole number of
 * the panel's pixels each on whole pixels, one cell of outline round it, in
 * the palette's own colors in both themes. Never a picture that is scaled,
 * so every cell is square and sharp on every handheld, as Zyper's are
 * (DESIGN.md 10.1). Part of the design system (src/ds/, DESIGN.md "Where
 * each part lives").
 *
 * A mark here is numbered after the stroke marks (src/ds/glyph.h), so a
 * tile's mark is either (ds_tiles.marks): ui_glyph_draw draws none of
 * these, and ds_pixelmark_draw none of those. */
#ifndef ZYPEROS_DS_PIXELMARK_H
#define ZYPEROS_DS_PIXELMARK_H

#include <SDL.h>
#include <stdbool.h>

#include "ds/glyph.h"

enum {
	/* A handheld with an arrow out of it at its right, and one into it at
	 * its left, the arrow's middle on the handheld's middle row: Share
	 * Games' Send and Receive (DESIGN.md 11.101) */
	DS_PIXELMARK_SEND = UI_GLYPH_COUNT + 1, DS_PIXELMARK_RECEIVE,
	DS_PIXELMARK_END
};

bool ds_pixelmark_is(int mark);

/* `mark` centered on (cx, cy), no taller than `size` units without its
 * outline: the largest whole number of the panel's pixels a cell */
void ds_pixelmark_draw(SDL_Renderer *r, int mark, int cx, int cy, int size);

#endif

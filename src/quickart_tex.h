/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_QUICKART_TEX_H
#define ZYPEROS_QUICKART_TEX_H

/* The color drawings of src/quickart.h on the screen: a texel a cell, copied
 * with nearest sampling at whole pixels a cell onto a whole pixel. */

#include <SDL.h>

#include "quickart.h"

/* Drawing `i` with its middle at (cx, cy) units, in a box of `box` units,
 * `alpha` of 255; nothing for a number that is no drawing */
void quickart_draw(SDL_Renderer *r, int i, quickart_tone tone, float cx, float cy, int box, int alpha);

/* A tile's switch, its right edge at `right` and its middle at `cy`, in cells
 * of a tile's drawing's size. The units it is wide, drawn or with `r` NULL and
 * the scale `k`. */
float quickart_switch_draw(SDL_Renderer *r, int i, float right, float cy, float k);

/* A tiles panel's mark that is a color drawing (src/ds/tiles.h's art_draw):
 * QUICKART_MARK + its number, beside the ui_glyphs */
#define QUICKART_MARK 1000
void quickart_mark_draw(SDL_Renderer *r, int mark, int cx, int cy, bool lit);

/* Every texture goes: the renderer is about to */
void quickart_forget(void);

#endif

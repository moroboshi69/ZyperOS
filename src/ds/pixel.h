/* SPDX-License-Identifier: GPL-3.0-only */
/* The pixel art of design/pixel/ in the launcher (DESIGN.md 10.1): sprites
 * drawn on cells as text there, carried here by src/pixelart.h, which
 * design/tools/pixelart.py writes (`make design`; `make check-pixelart`
 * fails when it is stale). No sprite is typed or kept anywhere else.
 *
 * A sprite is colored art with its cell of outline round it, the same in
 * both themes, as Zyper is. It is drawn a whole number of the panel's
 * pixels a cell, on whole pixels, so every cell is sharp and square on
 * every handheld: never a picture resized.
 *
 * Part of the design system (src/ds/, DESIGN.md "Where each part lives"). */
#ifndef ZYPEROS_DS_PIXEL_H
#define ZYPEROS_DS_PIXEL_H

#include <SDL.h>

/* What an app asks for (design/pixel/asks/, DESIGN.md 11.105): a handheld
 * that shakes, its LEDs lit, the world, the card with a folder
 * of its own in front, a folder. Then the store's states
 * (design/pixel/store/, DESIGN.md 11.103): the world and the world with its
 * color gone, a handheld with an arrow up, a sheet torn in two, a shop with
 * its shutter down, a box standing empty, an app's plate behind a lock, the
 * shop open. Then what moves on those (design/pixel/parts/), drawn as it
 * stands: the shop's shutter and its lock, an empty seat of the Apps symbol
 * and the store's key, up and landing. DS_PIXEL_NONE draws nothing. */
typedef enum {
	DS_PIXEL_RUMBLE, DS_PIXEL_LIGHTS, DS_PIXEL_INTERNET, DS_PIXEL_CARD, DS_PIXEL_FOLDER,
	DS_PIXEL_WORLD, DS_PIXEL_OFFLINE, DS_PIXEL_UPDATE, DS_PIXEL_TORN, DS_PIXEL_SHUT, DS_PIXEL_EMPTY,
	DS_PIXEL_STOPPED, DS_PIXEL_OPEN,
	DS_PIXEL_SHUTTER, DS_PIXEL_LOCK, DS_PIXEL_SEAT, DS_PIXEL_KEY, DS_PIXEL_KEY_DOWN,
	DS_PIXEL_MP4_TV, DS_PIXEL_MP4_TAPE,
	DS_PIXEL_MP4_SEARCH,
	DS_PIXEL_MP4_FILMS,
	DS_PIXEL_MP4_SHUFFLE,
	DS_PIXEL_MP4_ARTIST,
	DS_PIXEL_MP4_SONGS,
	DS_PIXEL_MP4_QUEUE,
	DS_PIXEL_MP4_LYRICS,
	DS_PIXEL_MP4_CHAPTERS,
	DS_PIXEL_MP4_NOW,
	DS_PIXEL_COUNT,
	DS_PIXEL_NONE = DS_PIXEL_COUNT
} ds_pixel;

/* The grid of the set a sprite is of: the cells of the set's widest or
 * tallest sprite, 14 for what an app asks for and 22 for the store's
 * states; 0 for no sprite */
int ds_pixel_grid(ds_pixel p);

/* How many of the panel's pixels a cell of `p` is in a box `box` units
 * square, at the renderer's scale `sc` (pixels a unit): its set's grid
 * fills the box as nearly as whole pixels let it, and a cell is never less
 * than one. In a box of 68 on a 640 x 480 panel: 3 where the grid is 14
 * cells, 2 where it is 22. ds_pixel_cell is that of what an app asks for. */
int ds_pixel_cell_of(ds_pixel p, int box, float sc);
int ds_pixel_cell(int box, float sc);

/* The sprite in a box `box` units square, at `alpha`: the set's grid from
 * `x`, the box's left, so a sprite as wide as the grid has its left edge
 * there on every panel (a row's picture stands on the panel's own inset),
 * and about the middle `cy`. A narrower sprite stands in the grid's
 * middle. Every sprite of a set has the same cell in the same box. */
void ds_pixel_draw(SDL_Renderer *r, ds_pixel p, int x, int cy, int box, Uint8 alpha);

/* The sprite beside something that is on cells already (Zyper): in the
 * panel's own pixels, a cell `cell` of them, its left edge at `x` and its
 * foot on `foot`, so it shares the other's grid and stands on its line */
void ds_pixel_stand(SDL_Renderer *r, ds_pixel p, int x, int foot, int cell, Uint8 alpha);

/* Some of a sprite's cells, `part` of them, in the panel's own pixels, a
 * cell `cell` of them, the part's top left at (`x`, `y`): what is seen of
 * one that runs behind another, or a row of one that leans. Cells `part`
 * has past the sprite's are left out. */
void ds_pixel_part(SDL_Renderer *r, ds_pixel p, SDL_Rect part, int x, int y, int cell, Uint8 alpha);

/* A sprite's cells, with its outline */
void ds_pixel_size(ds_pixel p, int *w, int *h);

/* Every sprite's texture freed: before the renderer goes */
void ds_pixels_free(void);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PIXTAPE_SMALL_TEX_H
#define ZYPEROS_PIXTAPE_SMALL_TEX_H

/* The small tape (src/pixtape_small.h) as textures, for a tile.
 *
 * Made once, never a frame: the still tape a cell a texel, and its two hubs
 * at each step as one small sheet, drawn again only when the style, the
 * cell's size or the cover's color changes. A frame is three copies with
 * nearest sampling: the tape, and a hub over each reel at the step the
 * song's time gives. Nothing is drawn on the CPU in a frame and no texture
 * is sent to the GPU. Nothing here reads a file or waits. */

#include <SDL.h>
#include <stdbool.h>

#include "mp4look.h"

typedef struct {
	SDL_Texture *still, *hubs;
	/* What they were made for */
	mp4t_id      style;
	unsigned     band_rgb;
	int          cell;
	bool         made;
} pts_tex;

/* The tape's style now: the one the player picked for Now Playing's
 * Cassette (MENU's Tape Style). Kept in memory after its first reading. */
mp4t_id pts_style_now(void);

/* The main color of the cover of the album that plays, for Cover Band's
 * band, or 0 for none. It is what Now Playing already holds in memory for
 * that album (g_np: the cover it loaded when the song was opened); with
 * nothing there, or another album's cover, the answer is 0. No file is
 * read and nothing is decoded: it can be asked in a frame. */
unsigned pts_band_now(void);

/* The textures for that style, a cell `cell_px` panel pixels, the cover's
 * main color `band_rgb` (0 for none): made again only when one of the three
 * changed. False when one would not make: nothing is drawn then. */
bool pts_ready(SDL_Renderer *r, pts_tex *t, int cell_px, unsigned band_rgb);
void pts_free(pts_tex *t);

/* The tape's size for that cell, in panel pixels */
void pts_size(int cell_px, int *w, int *h);

/* One frame at (x, y), in the renderer's own units: its scale is the
 * panel's pixels a unit, and the tape lands on whole pixels. `played_ms` is
 * a time that runs while the song plays and stands in pause: the hubs' step
 * comes from it. */
void pts_draw(SDL_Renderer *r, const pts_tex *t, int x, int y, unsigned played_ms);

#endif

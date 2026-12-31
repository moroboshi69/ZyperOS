/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PIXTAPE_SMALL_H
#define ZYPEROS_PIXTAPE_SMALL_H

/* The small tape: MP4's Cassette for a tile, 40 cells by 26, in the seven
 * styles (DESIGN.md 11.64 and 11.88). Quick Settings' song tile shows it, so
 * the tape there is the one the player picked for Now Playing.
 *
 * Drawn for this size by hand, on a grid of its own, as the home's small
 * art is: one outline cell round the shell, a light row along the top and
 * left and a dark one along the bottom and right, flat tones, no soft edge.
 * It is not Now Playing's tape made smaller: that one is 120 cells wide and
 * would lose its lines. What a style is, it keeps: its shell, its paper and
 * its stripes are src/pixtape_mat.h's materials, the same table.
 *
 * At this size there is no room for the album's cover or the song's name on
 * the label; the tile has the words beside it. Cover Band's band takes the
 * cover's color when the caller has one.
 *
 * Two hubs turn: a hub is four cells by four with a hole of two by two, and
 * one cell of the hole is lit, going round in PTS_STEPS steps.
 *
 * A cell is as many panel pixels as the pixel marks of the same sheet have
 * (src/osdbar.h's osdbar_cell): 3 at 1024x768, 2 at 640x480. So the tape is
 * 120 x 78 or 80 x 52 pixels, inside the tile's box of 128 x 96 units on
 * every screen format.
 *
 * This file is the cells alone, plain C with no SDL, so
 * tools/pixtape-small-check.c holds them and writes them as pictures. The
 * textures are src/pixtape_small_tex.h. */

#include <stdint.h>

#include "pixtape_mat.h"

#define PTS_W      40
#define PTS_H      26
#define PTS_STEPS  4            /* a hub's turn, in steps */
#define PTS_HUB    4            /* a hub's side, cells */
#define PTS_HUB_Y  9            /* the hubs' top row */
#define PTS_HUB_X0 14           /* the left hub's first column */
#define PTS_HUB_X1 22           /* the right hub's */

/* The whole tape, its hubs at step 0, as PTS_W x PTS_H cells of 0xAARRGGBB
 * (not premultiplied; 0 for a cell with nothing). `band_rgb` is the cover's
 * main color for Cover Band, 0 for none: the style's own then. */
void pts_cells(mp4t_id style, unsigned band_rgb, uint32_t *out);

/* One hub at `step` (0 to PTS_STEPS - 1), PTS_HUB x PTS_HUB cells: what
 * stands at (PTS_HUB_X0 or PTS_HUB_X1, PTS_HUB_Y) of the tape. `full` is the
 * reel with the tape on it, the left one, whose corners are tape; the other
 * one's corners are the window's inside. */
void pts_hub(mp4t_id style, int step, int full, uint32_t *out);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
/* Pixel art as a mark (src/ds/pixelmark.h) */
#include "ds/pixelmark.h"

#include "pixelart.h"
#include "ui.h"

#include <math.h>
#include <string.h>

/* A mark's cells, its outline's among them: two sprites side by side */
#define PX_W 40
#define PX_H 32
#define PX_OUT 'k'   /* the palette's outline */

typedef struct {
	char c[PX_H][PX_W];   /* the palette's letters, '.' for none */
	int w, h, tall;       /* its size, and its height without the outline */
} px_grid;

bool ds_pixelmark_is(int mark)
{
	return mark > UI_GLYPH_COUNT && mark < DS_PIXELMARK_END;
}

static void px_put(px_grid *g, const char *const *rows, int w, int h, int x, int y)
{
	int i, j;

	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++)
			if (rows[j][i] != '.') g->c[y + j][x + i] = rows[j][i];
}

static bool px_filled(const px_grid *g, int x, int y)
{
	return x >= 0 && y >= 0 && x < g->w && y < g->h && g->c[y][x] != '.' && g->c[y][x] != PX_OUT;
}

/* One cell of outline round what is drawn (pixelart.py's outlined) */
static void px_outline(px_grid *g)
{
	int x, y;

	for (y = 0; y < g->h; y++)
		for (x = 0; x < g->w; x++)
			if (g->c[y][x] == '.' && (px_filled(g, x - 1, y) || px_filled(g, x + 1, y) ||
			                          px_filled(g, x, y - 1) || px_filled(g, x, y + 1)))
				g->c[y][x] = PX_OUT;
}

/* The handheld and the arrow, each in its own outline and one empty cell
 * between the two: three cells from the one's edge to the other's */
static void px_handheld(px_grid *g, bool out)
{
	const int hw = PIXEL_THINGS_HANDHELD_W, hh = PIXEL_THINGS_HANDHELD_H;
	const int aw = PIXEL_THINGS_ARROW_W, ah = PIXEL_THINGS_ARROW_H, apart = 3;

	memset(g->c, '.', sizeof g->c);
	g->w = 1 + hw + apart + aw + 1;
	g->h = 1 + hh + 1;
	g->tall = hh;
	px_put(g, PIXEL_THINGS_HANDHELD, hw, hh, out ? 1 : 1 + aw + apart, 1);
	px_put(g, PIXEL_THINGS_ARROW, aw, ah, out ? 1 + hw + apart : 1, 1 + (hh - ah) / 2);
	px_outline(g);
}
_Static_assert(PIXEL_THINGS_HANDHELD_W + PIXEL_THINGS_ARROW_W + 5 <= PX_W && PIXEL_THINGS_HANDHELD_H + 2 <= PX_H &&
               PIXEL_THINGS_ARROW_H <= PIXEL_THINGS_HANDHELD_H, "the handheld and its arrow fit a mark's cells");

/* A letter's color: the palette's, or the text's for art of one color (its
 * shaded edge at 55%) */
static SDL_Color px_color(char letter)
{
	size_t i;

	for (i = 0; i < sizeof PIXEL_PALETTE / sizeof PIXEL_PALETTE[0]; i++) {
		const long rgb = PIXEL_PALETTE[i].rgb;

		if (PIXEL_PALETTE[i].letter != letter) continue;
		if (rgb < 0) return ui_col(theme()->text, rgb == -1 ? 255 : 255 * 55 / 100);
		return (SDL_Color){ (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255 };
	}
	return (SDL_Color){ 0, 0, 0, 0 };
}

void ds_pixelmark_draw(SDL_Renderer *r, int mark, int cx, int cy, int size)
{
	px_grid g;
	SDL_BlendMode blend;
	Uint8 cr, cg, cb, ca;
	float sx = 1.0f, sy = 1.0f, sc;
	int cell, x0, y0, x, y;

	if (!ds_pixelmark_is(mark)) return;
	px_handheld(&g, mark == DS_PIXELMARK_SEND);
	SDL_RenderGetScale(r, &sx, &sy);
	sc = sx > 0.0f ? sx : 1.0f;
	/* In the panel's pixels, then back in units as it is drawn */
	cell = (int)floorf(size * sc / g.tall + 0.001f);
	if (cell < 1) cell = 1;
	x0 = (int)lroundf(cx * sc - g.w * cell / 2.0f);
	y0 = (int)lroundf(cy * sc - g.h * cell / 2.0f);
	SDL_GetRenderDrawBlendMode(r, &blend);
	SDL_GetRenderDrawColor(r, &cr, &cg, &cb, &ca);
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
	for (y = 0; y < g.h; y++)
		for (x = 0; x < g.w;) {
			const char letter = g.c[y][x];
			int run = 1;

			/* A row's cells of one color are one rect */
			while (x + run < g.w && g.c[y][x + run] == letter) run++;
			if (letter != '.') {
				const SDL_Color c = px_color(letter);
				const SDL_FRect q = { (x0 + x * cell) / sc, (y0 + y * cell) / sc, run * cell / sc, cell / sc };

				SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
				SDL_RenderFillRectF(r, &q);
			}
			x += run;
		}
	SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
	SDL_SetRenderDrawBlendMode(r, blend);
}

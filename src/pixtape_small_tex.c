/* SPDX-License-Identifier: GPL-3.0-only */
/* The small tape's textures: see pixtape_small_tex.h. */
#include "pixtape_small_tex.h"

#include "app.h"
#include "config.h"
#include "mp4c.h"
#include "mp4lib.h"
#include "nowplaying_looks.h"
#include "pixtape_small.h"

#include <math.h>
#include <stdint.h>

/* A step of the hubs: four of them are a turn, in about a second and a half */
#define PTS_STEP_MS 380

mp4t_id pts_style_now(void) { return np_tape(); }

unsigned pts_band_now(void)
{
	const char *track = mp4c_track(mp4c_now()->index);
	const int al = track ? ml_album_of(&g_mp4, track) : -1;

	/* What Now Playing holds for the album that plays (np_cover), and no
	 * more: with none there, or another album's, the band stays quiet */
	if (al < 0 || !g_np.done || g_np.album != al || g_np.rgb == CFG_NO_COLOR) return 0;
	/* 0 says "none": a black cover is the darkest color that is one */
	return g_np.rgb & 0xffffff ? g_np.rgb & 0xffffff : 0x000001;
}

static SDL_Texture *texture_of(SDL_Renderer *r, const uint32_t *cells, int w, int h)
{
	SDL_Texture *tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);

	if (!tex) return NULL;
	if (SDL_UpdateTexture(tex, NULL, cells, w * (int)sizeof *cells) != 0) { SDL_DestroyTexture(tex); return NULL; }
	SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
	SDL_SetTextureScaleMode(tex, SDL_ScaleModeNearest);
	return tex;
}

void pts_free(pts_tex *t)
{
	if (t->still) SDL_DestroyTexture(t->still);
	if (t->hubs) SDL_DestroyTexture(t->hubs);
	*t = (pts_tex){ 0 };
}

bool pts_ready(SDL_Renderer *r, pts_tex *t, int cell_px, unsigned band_rgb)
{
	/* The sheet: a row of steps for the full reel, one for the other */
	static uint32_t still[PTS_W * PTS_H], sheet[2 * PTS_HUB * PTS_STEPS * PTS_HUB], hub[PTS_HUB * PTS_HUB];
	const mp4t_id style = pts_style_now();
	int reel, step, i, j;

	if (cell_px < 1) cell_px = 1;
	/* Only Cover Band shows the cover's color: another one does not make
	 * the other styles' textures again */
	if (style != MP4T_BAND) band_rgb = 0;
	if (t->made && t->style == style && t->band_rgb == band_rgb) { t->cell = cell_px; return true; }
	pts_free(t);
	pts_cells(style, band_rgb, still);
	for (reel = 0; reel < 2; reel++)
		for (step = 0; step < PTS_STEPS; step++) {
			pts_hub(style, step, reel == 0, hub);
			for (j = 0; j < PTS_HUB; j++)
				for (i = 0; i < PTS_HUB; i++)
					sheet[(reel * PTS_HUB + j) * PTS_STEPS * PTS_HUB + step * PTS_HUB + i] = hub[j * PTS_HUB + i];
		}
	t->still = texture_of(r, still, PTS_W, PTS_H);
	t->hubs = texture_of(r, sheet, PTS_STEPS * PTS_HUB, 2 * PTS_HUB);
	if (!t->still || !t->hubs) { pts_free(t); return false; }
	t->style = style;
	t->band_rgb = band_rgb;
	t->cell = cell_px;
	t->made = true;
	return true;
}

void pts_size(int cell_px, int *w, int *h)
{
	if (cell_px < 1) cell_px = 1;
	*w = PTS_W * cell_px;
	*h = PTS_H * cell_px;
}

void pts_draw(SDL_Renderer *r, const pts_tex *t, int x, int y, unsigned played_ms)
{
	const int step = (int)(played_ms / PTS_STEP_MS % PTS_STEPS);
	float sx = 1, sy = 1, px, py, c;
	int reel;

	if (!t->made) return;
	/* On whole panel pixels: the place in units to its pixel, a cell its
	 * pixels, and back to units for the copy */
	SDL_RenderGetScale(r, &sx, &sy);
	if (sx <= 0) sx = 1;
	if (sy <= 0) sy = 1;
	px = roundf((float)x * sx);
	py = roundf((float)y * sy);
	c = (float)t->cell;
	SDL_RenderCopyF(r, t->still, NULL,
	                &(SDL_FRect){ px / sx, py / sy, PTS_W * c / sx, PTS_H * c / sy });
	for (reel = 0; reel < 2; reel++) {
		const SDL_Rect src = { step * PTS_HUB, reel * PTS_HUB, PTS_HUB, PTS_HUB };
		const float hx = px + (float)(reel ? PTS_HUB_X1 : PTS_HUB_X0) * c, hy = py + (float)PTS_HUB_Y * c;

		SDL_RenderCopyF(r, t->hubs, &src, &(SDL_FRect){ hx / sx, hy / sy, PTS_HUB * c / sx, PTS_HUB * c / sy });
	}
}

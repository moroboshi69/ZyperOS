/* SPDX-License-Identifier: GPL-3.0-only */
/* The pixel art of design/pixel/ in the launcher (src/ds/pixel.h) */
#include "ds/pixel.h"

#include "pixelart.h"   /* GENERATED: the sprites' cells and the palette */

#include <math.h>
#include <stdint.h>

typedef struct {
	const char *const *rows;
	int w, h;
	int grid;      /* its set's: the cells of the set's widest or tallest sprite */
} sprite;

#define ASK(NAME)   { PIXEL_ASKS_##NAME,  PIXEL_ASKS_##NAME##_W,  PIXEL_ASKS_##NAME##_H,  PIXEL_ASKS_CELLS }
#define STATE(NAME) { PIXEL_STORE_##NAME, PIXEL_STORE_##NAME##_W, PIXEL_STORE_##NAME##_H, PIXEL_STORE_CELLS }
#define PART(NAME)  { PIXEL_PARTS_##NAME, PIXEL_PARTS_##NAME##_W, PIXEL_PARTS_##NAME##_H, PIXEL_PARTS_CELLS }

static const sprite SPRITES[DS_PIXEL_COUNT] = {
	[DS_PIXEL_RUMBLE]   = ASK(RUMBLE),
	[DS_PIXEL_LIGHTS]   = ASK(LIGHTS),
	[DS_PIXEL_INTERNET] = ASK(INTERNET),
	[DS_PIXEL_CARD]     = ASK(CARD),
	[DS_PIXEL_FOLDER]   = ASK(FOLDER),
	[DS_PIXEL_WORLD]    = STATE(WORLD),
	[DS_PIXEL_OFFLINE]  = STATE(OFFLINE),
	[DS_PIXEL_UPDATE]   = STATE(UPDATE),
	[DS_PIXEL_TORN]     = STATE(TORN),
	[DS_PIXEL_SHUT]     = STATE(SHUT),
	[DS_PIXEL_EMPTY]    = STATE(EMPTY),
	[DS_PIXEL_STOPPED]  = STATE(STOPPED),
	[DS_PIXEL_OPEN]     = STATE(OPEN),
	[DS_PIXEL_SHUTTER]  = PART(SHUTTER),
	[DS_PIXEL_LOCK]     = PART(LOCK),
	[DS_PIXEL_SEAT]     = PART(SEAT),
	[DS_PIXEL_KEY]      = PART(KEY),
	[DS_PIXEL_KEY_DOWN] = PART(KEY_DOWN),
	[DS_PIXEL_MP4_TV] = { PIXEL_COLOR_TV, PIXEL_COLOR_TV_W, PIXEL_COLOR_TV_H, 20 },
	[DS_PIXEL_MP4_TAPE] = { PIXEL_COLOR_CASSETTE, PIXEL_COLOR_CASSETTE_W, PIXEL_COLOR_CASSETTE_H, 20 },
	[DS_PIXEL_MP4_SEARCH] = PART(MP4_SEARCH),
	[DS_PIXEL_MP4_FILMS] = PART(MP4_FILMS),
	[DS_PIXEL_MP4_SHUFFLE] = PART(MP4_SHUFFLE),
	[DS_PIXEL_MP4_ARTIST] = PART(MP4_ARTIST),
	[DS_PIXEL_MP4_SONGS] = PART(MP4_SONGS),
	[DS_PIXEL_MP4_QUEUE] = PART(MP4_QUEUE),
	[DS_PIXEL_MP4_LYRICS] = PART(MP4_LYRICS),
	[DS_PIXEL_MP4_CHAPTERS] = PART(MP4_CHAPTERS),
	[DS_PIXEL_MP4_NOW] = PART(MP4_NOW),
};

/* The most cells a side any set's grid has */
#define GRID_MAX (PIXEL_STORE_CELLS > PIXEL_ASKS_CELLS ? PIXEL_STORE_CELLS : PIXEL_ASKS_CELLS)

/* A texel a cell, drawn nearest: made the first time a sprite is drawn,
 * for the renderer that draws it */
static struct { SDL_Texture *tex; SDL_Renderer *r; } g_tex[DS_PIXEL_COUNT];

/* A letter's color as ARGB; 0, clear, for the empty cell and for a letter
 * that is no color of its own (one-color art, which this part does not
 * draw: design/tools/pixelart.py keeps it out of the header's sets) */
static uint32_t argb_of(char letter)
{
	size_t i;

	for (i = 0; i < sizeof PIXEL_PALETTE / sizeof PIXEL_PALETTE[0]; i++)
		if (PIXEL_PALETTE[i].letter == letter)
			return PIXEL_PALETTE[i].rgb < 0 ? 0 : 0xFF000000u | (uint32_t)PIXEL_PALETTE[i].rgb;
	return 0;
}

static SDL_Texture *texture_of(SDL_Renderer *r, ds_pixel p)
{
	static uint32_t px[GRID_MAX * GRID_MAX];
	const sprite *s = &SPRITES[p];
	SDL_Texture *t;
	int x, y;

	if (g_tex[p].tex && g_tex[p].r == r) return g_tex[p].tex;
	if (g_tex[p].tex) { SDL_DestroyTexture(g_tex[p].tex); g_tex[p].tex = NULL; }
	if (s->w > s->grid || s->h > s->grid) return NULL;
	for (y = 0; y < s->h; y++)
		for (x = 0; x < s->w; x++) px[y * s->w + x] = argb_of(s->rows[y][x]);
	if (!(t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, s->w, s->h)))
		return NULL;
	SDL_UpdateTexture(t, NULL, px, s->w * (int)sizeof px[0]);
	SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
	SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
	g_tex[p].tex = t;
	g_tex[p].r = r;
	return t;
}

static int cell_in(int grid, int box, float sc)
{
	const int c = (int)floorf((float)box * sc / (float)grid + 0.5f);

	return c > 1 ? c : 1;
}

int ds_pixel_grid(ds_pixel p)
{
	return p >= 0 && p < DS_PIXEL_COUNT ? SPRITES[p].grid : 0;
}

int ds_pixel_cell_of(ds_pixel p, int box, float sc)
{
	return cell_in(p >= 0 && p < DS_PIXEL_COUNT ? SPRITES[p].grid : PIXEL_ASKS_CELLS, box, sc);
}

int ds_pixel_cell(int box, float sc)
{
	return cell_in(PIXEL_ASKS_CELLS, box, sc);
}

void ds_pixel_size(ds_pixel p, int *w, int *h)
{
	const int known = p >= 0 && p < DS_PIXEL_COUNT;

	if (w) *w = known ? SPRITES[p].w : 0;
	if (h) *h = known ? SPRITES[p].h : 0;
}

/* The texture onto the panel's own pixels: at the scale of 1 a whole
 * rectangle is whole whatever the renderer, where units divided and
 * multiplied back by the scale land a hair short of the pixel, and a
 * renderer that cuts to whole pixels (the software one) then draws a
 * column less */
static void put(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *of, const SDL_Rect *d, float sx, float sy, Uint8 alpha)
{
	SDL_SetTextureAlphaMod(t, alpha);
	if (sx != 1.0f || sy != 1.0f) SDL_RenderSetScale(r, 1.0f, 1.0f);
	SDL_RenderCopy(r, t, of, d);
	if (sx != 1.0f || sy != 1.0f) SDL_RenderSetScale(r, sx, sy);
}

void ds_pixel_draw(SDL_Renderer *r, ds_pixel p, int x, int cy, int box, Uint8 alpha)
{
	float sx = 1.0f, sy = 1.0f;
	SDL_Texture *t;
	SDL_Rect d;
	int cell;

	if (p < 0 || p >= DS_PIXEL_COUNT || box <= 0 || alpha == 0 || !(t = texture_of(r, p))) return;
	SDL_RenderGetScale(r, &sx, &sy);
	if (sx <= 0.0f || sy <= 0.0f) sx = sy = 1.0f;
	cell = ds_pixel_cell_of(p, box, sx);
	d.w = SPRITES[p].w * cell;
	d.h = SPRITES[p].h * cell;
	d.x = (int)floorf((float)x * sx + 0.5f) + (SPRITES[p].grid * cell - d.w) / 2;
	d.y = (int)floorf((float)cy * sy - (float)d.h / 2.0f + 0.5f);
	put(r, t, NULL, &d, sx, sy, alpha);
}

void ds_pixel_stand(SDL_Renderer *r, ds_pixel p, int x, int foot, int cell, Uint8 alpha)
{
	float sx = 1.0f, sy = 1.0f;
	SDL_Texture *t;
	SDL_Rect d;

	if (p < 0 || p >= DS_PIXEL_COUNT || cell <= 0 || alpha == 0 || !(t = texture_of(r, p))) return;
	SDL_RenderGetScale(r, &sx, &sy);
	if (sx <= 0.0f || sy <= 0.0f) sx = sy = 1.0f;
	d.w = SPRITES[p].w * cell;
	d.h = SPRITES[p].h * cell;
	d.x = x;
	d.y = foot - d.h;
	put(r, t, NULL, &d, sx, sy, alpha);
}

void ds_pixel_part(SDL_Renderer *r, ds_pixel p, SDL_Rect part, int x, int y, int cell, Uint8 alpha)
{
	float sx = 1.0f, sy = 1.0f;
	SDL_Texture *t;
	SDL_Rect of;

	if (p < 0 || p >= DS_PIXEL_COUNT || cell <= 0 || alpha == 0) return;
	if (!SDL_IntersectRect(&part, &(SDL_Rect){ 0, 0, SPRITES[p].w, SPRITES[p].h }, &of)) return;
	if (!(t = texture_of(r, p))) return;
	SDL_RenderGetScale(r, &sx, &sy);
	if (sx <= 0.0f || sy <= 0.0f) sx = sy = 1.0f;
	put(r, t, &of, &(SDL_Rect){ x + (of.x - part.x) * cell, y + (of.y - part.y) * cell, of.w * cell, of.h * cell },
	    sx, sy, alpha);
}

void ds_pixels_free(void)
{
	int i;

	for (i = 0; i < DS_PIXEL_COUNT; i++)
		if (g_tex[i].tex) { SDL_DestroyTexture(g_tex[i].tex); g_tex[i].tex = NULL; g_tex[i].r = NULL; }
}

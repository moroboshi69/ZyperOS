/* SPDX-License-Identifier: GPL-3.0-only */
/* An app's icon as the shelf's cover (src/appicon.h) */
#include "appicon.h"

#include "appshelf.h"

#include <SDL_image.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Surface *blank(void)
{
	return SDL_CreateRGBSurfaceWithFormat(0, APPICON_SIDE, APPICON_SIDE, 32, SDL_PIXELFORMAT_ARGB8888);
}

static void fill(SDL_Surface *s, unsigned rgb)
{
	SDL_FillRect(s, NULL, 0xff000000u | rgb);
}

/* How much of pixel (x, y) is inside the plate's rounded square: 1 inside,
 * 0 outside, between on the pixel its edge crosses */
static float inside(int x, int y, float rad)
{
	const float h = APPICON_SIDE / 2.0f;
	float px = fabsf(x + 0.5f - h) - (h - rad), py = fabsf(y + 0.5f - h) - (h - rad), d;

	if (px <= 0 || py <= 0) return 1;
	d = sqrtf(px * px + py * py) - rad;
	return d <= -0.5f ? 1 : d >= 0.5f ? 0 : 0.5f - d;
}

static void round_corners(SDL_Surface *s, bool square)
{
	const float rad = APPICON_SIDE * APPICON_CORNER;
	const int reach = (int)ceilf(rad) + 1;

	if (square) return;
	for (int y = 0; y < APPICON_SIDE; y++) {
		Uint32 *row = (Uint32 *)((Uint8 *)s->pixels + y * s->pitch);

		for (int x = 0; x < APPICON_SIDE; x++) {
			float k;

			/* only the four corners' boxes have anything to cut */
			if ((x >= reach && x < APPICON_SIDE - reach) || (y >= reach && y < APPICON_SIDE - reach)) continue;
			k = inside(x, y, rad);
			if (k >= 1) continue;
			row[x] = (row[x] & 0x00ffffffu) | ((Uint32)lroundf((row[x] >> 24) * k) << 24);
		}
	}
}

static void grey_out(SDL_Surface *s)
{
	for (int y = 0; y < s->h; y++) {
		Uint32 *row = (Uint32 *)((Uint8 *)s->pixels + y * s->pitch);

		for (int x = 0; x < s->w; x++) {
			Uint32 p = row[x];
			float l = 0.2126f * (p >> 16 & 255) + 0.7152f * (p >> 8 & 255) + 0.0722f * (p & 255);
			Uint32 v = (Uint32)lroundf(l * APPICON_STOPPED_LIGHT);

			row[x] = (p & 0xff000000u) | v << 16 | v << 8 | v;
		}
	}
}

/* The maker's picture onto the plate, nearest: each of the plate's pixels
 * is one of the picture's, whole. A picture that is not square stands in
 * the middle of a plate of its first pixel's color, the plate's own. */
static bool paint(SDL_Surface *s, const char *path)
{
	SDL_Surface *raw, *pic = NULL;
	unsigned char *bytes = NULL;
	const char *why = NULL;
	int side, ox, oy, w = 0, h = 0;
	long n;

	if (!path || !path[0]) return false;
	/* The file held to an icon's rule first, from its own header, and only
	 * then decoded, as a PNG and nothing else (src/appshelf.h) */
	if ((n = apps_icon_read(path, &bytes, &w, &h, &why)) < 0) {
		if (strcmp(why, APPS_ICON_NONE)) fprintf(stderr, "apps: icon %s refused: %s\n", path, why);
		return false;
	}
	{
		SDL_RWops *rw = SDL_RWFromConstMem(bytes, (int)n);

		raw = rw ? IMG_LoadPNG_RW(rw) : NULL;
		if (rw) SDL_RWclose(rw);
	}
	if (raw) {
		pic = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
		SDL_FreeSurface(raw);
	}
	free(bytes);
	/* What was decoded is what the header said, or it is no icon */
	if (!pic || pic->w != w || pic->h != h) {
		fprintf(stderr, "apps: icon %s refused: %s\n", path, pic ? "not the size its header says" : "no PNG");
		if (pic) SDL_FreeSurface(pic);
		return false;
	}
	side = pic->w > pic->h ? pic->w : pic->h;
	ox = (side - pic->w) / 2;
	oy = (side - pic->h) / 2;
	fill(s, *(Uint32 *)pic->pixels & 0x00ffffffu);
	for (int y = 0; y < APPICON_SIDE; y++) {
		Uint32 *row = (Uint32 *)((Uint8 *)s->pixels + y * s->pitch);
		int sy = y * side / APPICON_SIDE - oy;

		if (sy < 0 || sy >= pic->h) continue;
		for (int x = 0; x < APPICON_SIDE; x++) {
			int sx = x * side / APPICON_SIDE - ox;
			Uint32 p;

			if (sx < 0 || sx >= pic->w) continue;
			p = ((Uint32 *)((Uint8 *)pic->pixels + sy * pic->pitch))[sx];
			/* A clear pixel is the plate showing: the plate is flat and
			 * whole (docs/apps.md), so nothing shows through an icon */
			if ((p >> 24) == 255) row[x] = p;
			else if (p >> 24) {
				Uint32 a = p >> 24, b = row[x];
				Uint32 r = ((p >> 16 & 255) * a + (b >> 16 & 255) * (255 - a)) / 255;
				Uint32 g = ((p >> 8 & 255) * a + (b >> 8 & 255) * (255 - a)) / 255;
				Uint32 bl = ((p & 255) * a + (b & 255) * (255 - a)) / 255;

				row[x] = 0xff000000u | r << 16 | g << 8 | bl;
			}
		}
	}
	SDL_FreeSurface(pic);
	return true;
}

/* How far (x, y) is from the segment a-b, in the plate's pixels */
static float seg(float x, float y, float ax, float ay, float bx, float by)
{
	float vx = bx - ax, vy = by - ay, wx = x - ax, wy = y - ay;
	float t = (wx * vx + wy * vy) / (vx * vx + vy * vy);

	t = t < 0 ? 0 : t > 1 ? 1 : t;
	wx -= vx * t;
	wy -= vy * t;
	return sqrtf(wx * wx + wy * wy);
}

/* The store's mark: an arrow down into a tray, Downloads' mark (DESIGN.md
 * 11.53, src/ds/glyph.h's UI_GLYPH_TO_CARD), in strokes with round ends, as
 * that one is drawn; on a surface, since no renderer is here */
static void store_mark(SDL_Surface *s, unsigned rgb)
{
	static const float L[][4] = {
		{ .50f, .26f, .50f, .58f },                               /* the arrow */
		{ .37f, .46f, .50f, .59f }, { .63f, .46f, .50f, .59f },
		{ .29f, .60f, .29f, .74f }, { .29f, .74f, .71f, .74f },   /* the tray */
		{ .71f, .74f, .71f, .60f },
	};
	const float half = APPICON_SIDE * .030f;
	const int y0 = (int)(APPICON_SIDE * .20f), y1 = (int)(APPICON_SIDE * .80f);

	for (int y = y0; y < y1; y++) {
		Uint32 *row = (Uint32 *)((Uint8 *)s->pixels + y * s->pitch);

		for (int x = y0; x < y1; x++) {
			float d = 1e9f, k;

			for (size_t i = 0; i < sizeof L / sizeof L[0]; i++) {
				float e = seg(x + 0.5f, y + 0.5f, L[i][0] * APPICON_SIDE, L[i][1] * APPICON_SIDE,
				              L[i][2] * APPICON_SIDE, L[i][3] * APPICON_SIDE);

				if (e < d) d = e;
			}
			k = d <= half - 0.5f ? 1 : d >= half + 0.5f ? 0 : half + 0.5f - d;
			if (k > 0) {
				Uint32 b = row[x];
				Uint32 r = (Uint32)lroundf((rgb >> 16 & 255) * k + (b >> 16 & 255) * (1 - k));
				Uint32 g = (Uint32)lroundf((rgb >> 8 & 255) * k + (b >> 8 & 255) * (1 - k));
				Uint32 bl = (Uint32)lroundf((rgb & 255) * k + (b & 255) * (1 - k));

				row[x] = 0xff000000u | r << 16 | g << 8 | bl;
			}
		}
	}
}

SDL_Surface *appicon_make(const appicon_order *o, const char *path, bool *plain)
{
	SDL_Surface *s = blank();
	bool drawn = false;

	if (plain) *plain = true;
	if (!s) return NULL;
	if (o->kind == APPICON_APP) drawn = paint(s, path);
	if (!drawn) fill(s, o->plate & 0xffffffu);
	if (o->kind == APPICON_STORE) store_mark(s, o->mark & 0xffffffu);
	if (o->grey) grey_out(s);
	round_corners(s, o->square);
	if (plain) *plain = !drawn;
	return s;
}

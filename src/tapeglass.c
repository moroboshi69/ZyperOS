/* SPDX-License-Identifier: GPL-3.0-only */
/* See tapeglass.h */
#include "tapeglass.h"

#include "platform.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>

/* Lines the picture is moved by, one every 12 units, straight between two; the
 * lines of the television, 120 of them, and noise, in one picture of 320 x
 * 240, a few of which are shown in turn */
#define ROWS  60
#define NW    320
#define NH    240
#define NOISE 4
#define SMEAR 0.66f                     /* of the frame's width: what a tape keeps of it */
#define APART 2.0f                      /* units between the colors */
#define WAVE  2.0f                      /* units a line is off, at most, and as the tape jumps */
#define JUMP  5.0f
#define NOISE_MS 66                     /* a new one, about as often as a clip's */
#define ROLL_MS  9000                   /* the light band, from the top to the foot */

static struct {
	bool on, still;
	SDL_Texture *frame, *noise[NOISE];
	int w, h;                       /* frame's */
	unsigned seed;
} G;

bool tapeglass_on(void) { return G.on; }
void tapeglass_still(bool still) { G.still = still; }

void tapeglass(bool on)
{
	if (on == G.on) return;
	G.on = on;
	ui_tape(on);
	/* A frame goes into a texture where this is on (the Brick's) */
	plat_draw_to_screen();
}

void tapeglass_forget(void)
{
	if (G.frame) SDL_DestroyTexture(G.frame);
	G.frame = NULL;
	for (int i = 0; i < NOISE; i++) {
		if (G.noise[i]) SDL_DestroyTexture(G.noise[i]);
		G.noise[i] = NULL;
	}
}

static unsigned any(unsigned *s) { *s = *s * 1103515245u + 12345u; return *s >> 16 & 0x7fff; }

/* A dark line of two, and on both a little light or none */
static SDL_Texture *noise_make(SDL_Renderer *r)
{
	static uint32_t px[NW * NH];
	SDL_Texture *t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, NW, NH);

	if (!t) return NULL;
	for (int y = 0; y < NH; y++)
		for (int x = 0; x < NW; x++) {
			const unsigned v = any(&G.seed) % 46, dark = y & 1 ? 58 : 0, a = dark + v;

			px[y * NW + x] = a << 24 | (a ? v * 200 / a : 0) * 0x010101u;
		}
	SDL_UpdateTexture(t, NULL, px, NW * 4);
	SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
	SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
	return t;
}

static bool ready(SDL_Renderer *r, int w, int h)
{
	const int sw = (int)((float)w * SMEAR);

	if (G.frame && (G.w != sw || G.h != h)) { SDL_DestroyTexture(G.frame); G.frame = NULL; }
	if (!G.frame) {
		if (!(G.frame = SDL_CreateTexture(r, PLAT_TARGET_FORMAT, SDL_TEXTUREACCESS_TARGET, sw, h))) {
			fprintf(stderr, "tape: no room for a frame (%s); the page is as it is\n", SDL_GetError());
			return false;
		}
		SDL_SetTextureScaleMode(G.frame, SDL_ScaleModeLinear);
		G.w = sw;
		G.h = h;
	}
	for (int i = 0; i < NOISE; i++)
		if (!G.noise[i] && !(G.noise[i] = noise_make(r))) return false;
	return true;
}

/* How far off the line at `y` of the frame is at `t`: slow waves of a few
 * sizes, and now and then, for a moment, a part of it that jumps */
static float off(float y, double t)
{
	const double beat = fmod(t, 6.1), at = fmod(floor(t / 6.1) * 0.377, 1.0);
	float d = WAVE * (float)(0.5 * sin(y * 41 + t * 7.3) + 0.3 * sin(y * 97 - t * 11.9) + 0.2 * sin(y * 211 + t * 17.1));

	if (beat < 0.14 && fabs((double)y - at) < 0.06) d += JUMP * (float)(1 - fabs((double)y - at) / 0.06);
	return d;
}

void tapeglass_draw(SDL_Renderer *r)
{
	static SDL_Vertex v[(ROWS + 1) * 2];
	static int idx[ROWS * 6];
	static const SDL_Color INK[3] = { { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 } };
	SDL_Texture *const target = SDL_GetRenderTarget(r);
	const unsigned ms = G.still ? 2500 : plat_now_ms();
	const double t = ms / 1000.0;
	SDL_BlendMode was, blend;
	SDL_ScaleMode how;
	Uint8 cr, cg, cb, ca;
	int w, h, i, k;

	if (!G.on || !target || SDL_QueryTexture(target, NULL, NULL, &w, &h) != 0 || !ready(r, w, h)) return;
	SDL_GetRenderDrawColor(r, &cr, &cg, &cb, &ca);
	SDL_GetRenderDrawBlendMode(r, &blend);
	SDL_GetTextureBlendMode(target, &was);
	SDL_GetTextureScaleMode(target, &how);
	SDL_SetTextureBlendMode(target, SDL_BLENDMODE_NONE);
	SDL_SetTextureScaleMode(target, SDL_ScaleModeLinear);
	SDL_SetRenderTarget(r, G.frame);
	SDL_RenderCopy(r, target, NULL, NULL);
	SDL_SetRenderTarget(r, target);
	SDL_SetTextureBlendMode(target, was);
	SDL_SetTextureScaleMode(target, how);

	if (!idx[1])
		for (i = 0; i < ROWS; i++) {
			const int at[6] = { i * 2, i * 2 + 1, i * 2 + 2, i * 2 + 1, i * 2 + 3, i * 2 + 2 };

			for (k = 0; k < 6; k++) idx[i * 6 + k] = at[k];
		}
	for (k = 0; k < 3; k++) {
		for (i = 0; i <= ROWS; i++) {
			const float y = (float)i / ROWS, d = (off(y, t) + APART * (float)(1 - k)) / ZYPEROS_SCREEN_W;

			for (int e = 0; e < 2; e++) {
				SDL_Vertex *p = &v[i * 2 + e];

				p->position = (SDL_FPoint){ e ? (float)w : 0, y * (float)h };
				p->color = INK[k];
				/* No point outside the picture: SDL 2 refuses one */
				p->tex_coord = (SDL_FPoint){ fminf(1, fmaxf(0, (float)e + d)), y };
			}
		}
		SDL_SetTextureBlendMode(G.frame, k ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_NONE);
		SDL_RenderGeometry(r, G.frame, v, (ROWS + 1) * 2, idx, ROWS * 6);
	}
	SDL_RenderCopy(r, G.noise[ms / NOISE_MS % NOISE], NULL, NULL);
	/* The light band, as soft above as it is below */
	{
		const float band = (float)h * 0.075f, top = (float)(ms % ROLL_MS) / ROLL_MS * ((float)h * 1.15f) - band;
		const SDL_Color none = { 255, 255, 255, 0 }, most = { 255, 255, 255, 26 };
		const SDL_Vertex b[6] = { { { 0, top }, none, { 0, 0 } }, { { (float)w, top }, none, { 0, 0 } },
		                          { { 0, top + band * 0.6f }, most, { 0, 0 } }, { { (float)w, top + band * 0.6f }, most, { 0, 0 } },
		                          { { 0, top + band }, none, { 0, 0 } }, { { (float)w, top + band }, none, { 0, 0 } } };
		static const int bi[12] = { 0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4 };

		SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
		SDL_RenderGeometry(r, NULL, b, 6, bi, 12);
	}
	SDL_SetRenderDrawBlendMode(r, blend);
	SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
}

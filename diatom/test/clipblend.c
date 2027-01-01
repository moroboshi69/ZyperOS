/* How far apart a dot of a word can be in a film's controls and in a clip's,
 * with the SDL that the launcher has here (tools/clipcontrols-check.py).
 *
 * A film's word is blended once, on the band that the same SDL laid on the
 * page. A clip's is drawn on black and on white, its alpha is what the two
 * differ by (src/clipcontrols.c), and then it is laid on the band and on the
 * page (diatom/src/clipfoot.c). Each step rounds, and not every SDL as the
 * next: on an x86_64 MMX makes s * a / 256 + d * (255 - a) / 256 of a word on
 * a screen, each half cut down, up to 3 under the exact color; an arm64 makes
 * d + (s - d) * a / 256, within 2 of it. So the most that they can be apart is
 * found and not chosen: both ways are gone here for each color of a word and
 * each alpha, and the largest difference is printed.
 *
 *   clipblend FILE RRGGBB     the launcher's parts, for the band's color and
 *       alpha, and the page beside the film, which is black itself */
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "clipfoot.h"
#include "platform.h"

static _Noreturn void bad(const char *what) { printf("%s: %s\n", what, SDL_GetError()); exit(2); }

/* The word with each color (down) and each alpha (across) on `d`, and the band on it before, with an alpha */
static void drawn(SDL_Renderer *r, SDL_Texture *t, int d, int band, int alpha, uint8_t to[256][256])
{
	static uint32_t back[256][256];
	int s, a;

	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
	SDL_SetRenderDrawColor(r, (Uint8)d, (Uint8)d, (Uint8)d, 255);
	SDL_RenderClear(r);
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(r, (Uint8)band, (Uint8)band, (Uint8)band, (Uint8)alpha);
	if (alpha && SDL_RenderFillRect(r, NULL)) bad("the band");
	if (SDL_RenderCopy(r, t, NULL, &(SDL_Rect){ 0, 0, 256, 256 })) bad("the word");
	if (SDL_RenderReadPixels(r, &(SDL_Rect){ 0, 0, 256, 256 }, SDL_PIXELFORMAT_ARGB8888, back, sizeof back[0])) bad("its dots");
	for (s = 0; s < 256; s++) for (a = 0; a < 256; a++) to[s][a] = (uint8_t)back[s][a];
}

int main(int n, char **v)
{
	static uint8_t film[256][256], black[256][256], white[256][256];
	static uint32_t px[256][256];
	SDL_Window *w;
	SDL_Renderer *r;
	SDL_Texture *t, *sheet;
	foot_head h;
	unsigned page;
	int c, k, s, a, most = 0;
	FILE *f = n == 3 ? fopen(v[1], "rb") : NULL;

	if (!f || fread(&h, sizeof h, 1, f) != 1 || h.size != sizeof h || sscanf(v[2], "%6x", &page) != 1) { printf("clipblend FILE RRGGBB\n"); return 2; }
	fclose(f);
	/* As the launcher has its screen for a shot (src/device/brick.c), and the sheet of the parts */
	if (SDL_Init(SDL_INIT_VIDEO) || !(w = SDL_CreateWindow("", 0, 0, 256, 256, SDL_WINDOW_HIDDEN)) || !(r = SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE))) bad("the screen");
	t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 256, 256);
	sheet = SDL_CreateTexture(r, PLAT_TARGET_FORMAT, SDL_TEXTUREACCESS_TARGET, 256, 256);
	for (s = 0; s < 256; s++) for (a = 0; a < 256; a++) px[s][a] = (uint32_t)a << 24 | (uint32_t)s * 0x010101u;
	if (!t || !sheet || SDL_UpdateTexture(t, NULL, px, sizeof px[0]) || SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND) || SDL_SetRenderTarget(r, sheet)) bad("the sheet");
	drawn(r, t, 0, 0, 0, black);
	drawn(r, t, 255, 0, 0, white);
	SDL_SetRenderTarget(r, NULL);
	for (c = 0; c < 3; c++) {
		const int band = h.ground[c], under = (int)(page >> c * 8 & 255), is = (int)lround(band * (h.ground[3] / 255.0));

		for (k = 0; k < 2; k++) {
			const int d = k ? under : 0;

			drawn(r, t, d, band, h.ground[3], film);
			for (s = 0; s < 256; s++) for (a = 0; a < 256; a++) {
				const int left = white[s][a] - black[s][a];            /* of what is under the word */
				const int of = (h.ground[3] * left + 127) / 255 + 255 - left;
				const int e = abs(black[s][a] + (is * left + 127) / 255 + (d * (255 - of) + 127) / 255 - film[s][a]);

				if (e > most) most = e;
			}
		}
	}
	printf("%d\n", most);
	SDL_Quit();
	return 0;
}

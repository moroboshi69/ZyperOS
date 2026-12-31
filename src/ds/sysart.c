/* SPDX-License-Identifier: GPL-3.0-only */
/* A system's pixel art in a row (src/ds/sysart.h) */
#include "ds/sysart.h"

#include "platform.h"   /* P_ROOT */

#include <SDL_image.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static struct {
	char key[32];
	SDL_Texture *tex;   /* NULL with a key: there is no such still, asked once */
	unsigned used;
} g_still[DS_SYSART_KEEP];
static unsigned g_clock;

static SDL_Texture *still_of(SDL_Renderer *r, const char *key)
{
	char path[1024];
	int i, slot = 0;

	for (i = 0; i < DS_SYSART_KEEP; i++) {
		if (g_still[i].key[0] && !strcmp(g_still[i].key, key)) {
			g_still[i].used = ++g_clock;
			return g_still[i].tex;
		}
		/* An empty one, else the one drawn longest ago (0 for an empty one) */
		if (g_still[i].used < g_still[slot].used) slot = i;
	}
	if (g_still[slot].tex) SDL_DestroyTexture(g_still[slot].tex);
	snprintf(g_still[slot].key, sizeof g_still[slot].key, "%s", key);
	g_still[slot].used = ++g_clock;
	snprintf(path, sizeof path, "%s/system-icons/%s-still.png", P_ROOT, key);
	g_still[slot].tex = IMG_LoadTexture(r, path);
	if (g_still[slot].tex) {
		SDL_SetTextureScaleMode(g_still[slot].tex, SDL_ScaleModeNearest);
		SDL_SetTextureBlendMode(g_still[slot].tex, SDL_BLENDMODE_BLEND);
	} else {
		fprintf(stderr, "sysart: %s: %s\n", path, IMG_GetError());
	}
	return g_still[slot].tex;
}

void ds_sysart_draw(SDL_Renderer *r, const char *key, int x, int cy, int size, Uint8 al)
{
	SDL_Texture *t = key && *key ? still_of(r, key) : NULL;
	float sx = 1.0f, sy = 1.0f, sc;
	SDL_FRect d;

	if (!t) return;
	SDL_RenderGetScale(r, &sx, &sy);
	sc = sx > 0.0f ? sx : 1.0f;
	d.x = roundf(x * sc) / sc;
	d.y = roundf((cy - size / 2.0f) * sc) / sc;
	d.w = d.h = roundf(size * sc) / sc;
	SDL_SetTextureAlphaMod(t, al);
	SDL_RenderCopyF(r, t, NULL, &d);
	SDL_SetTextureAlphaMod(t, 255);
}

void ds_sysart_free(void)
{
	int i;

	for (i = 0; i < DS_SYSART_KEEP; i++)
		if (g_still[i].tex) SDL_DestroyTexture(g_still[i].tex);
	memset(g_still, 0, sizeof g_still);
}

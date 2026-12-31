/* SPDX-License-Identifier: GPL-3.0-only */
/* See offpanel.h. */
#include "offpanel.h"
#include "platform.h"

SDL_Surface *offpanel(SDL_Renderer *r, int w, int h, ds_rgb on, void (*draw)(SDL_Renderer *r, void *ctx), void *ctx)
{
	SDL_Texture *t, *was = SDL_GetRenderTarget(r);
	const bool clipped = SDL_RenderIsClipEnabled(r);
	SDL_Surface *s = NULL;
	SDL_Rect clip, view;
	float sx, sy;
	int lw, lh;

	if (w < 1 || h < 1 || !(t = SDL_CreateTexture(r, PLAT_TARGET_FORMAT, SDL_TEXTUREACCESS_TARGET, w, h))) return NULL;
	SDL_RenderGetLogicalSize(r, &lw, &lh);
	SDL_RenderGetScale(r, &sx, &sy);
	SDL_RenderGetViewport(r, &view);
	SDL_RenderGetClipRect(r, &clip);
	if (SDL_SetRenderTarget(r, t) == 0) {
		SDL_RenderSetLogicalSize(r, 0, 0);
		SDL_RenderSetScale(r, 1, 1);
		SDL_RenderSetViewport(r, NULL);
		SDL_RenderSetClipRect(r, NULL);
		SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
		SDL_SetRenderDrawColor(r, on.r, on.g, on.b, 255);
		SDL_RenderClear(r);
		SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
		draw(r, ctx);
		s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
		if (s && SDL_RenderReadPixels(r, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) != 0) {
			SDL_FreeSurface(s);
			s = NULL;
		}
		SDL_SetRenderTarget(r, was);
		SDL_RenderSetLogicalSize(r, lw, lh);
		SDL_RenderSetScale(r, sx, sy);
		SDL_RenderSetViewport(r, &view);
		SDL_RenderSetClipRect(r, clipped ? &clip : NULL);
	}
	SDL_DestroyTexture(t);
	return s;
}

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RG35XXSP_STILL_H
#define ZYPEROS_RG35XXSP_STILL_H

#include <SDL.h>
#include "rg35xxsp_hdmi.h"

/* SDL_RenderReadPixels intersects the requested rect with the viewport.
 * An empty intersection returns success without writing a pixel. A still
 * written with the full raster's pitch must actually contain that raster. */
static inline bool rg35xxsp_still_bytes(int w, int h, size_t *bytes)
{
	rg35xxsp_raster raster;

	if (!rg35xxsp_raster_read(0, w, h, &raster)) return false;
	*bytes = (size_t)w * (size_t)h * 4;
	return true;
}

static inline bool rg35xxsp_still_matches(SDL_Renderer *ren, SDL_Texture *target, int w, int h)
{
	SDL_Rect view = { 0 };
	float sx = 0.0f, sy = 0.0f;
	int rw = 0, rh = 0;

	if (!ren || SDL_GetRenderTarget(ren) != target ||
	    SDL_GetRendererOutputSize(ren, &rw, &rh) != 0 || rw != w || rh != h)
		return false;
	/* GetViewport reports logical coordinates. With scaling, their equality
	 * to the output's pixel dimensions would not prove a full read. */
	SDL_RenderGetScale(ren, &sx, &sy);
	SDL_RenderGetViewport(ren, &view);
	return sx == 1.0f && sy == 1.0f &&
	       view.x == 0 && view.y == 0 && view.w == w && view.h == h;
}

/* The caller owns a zero-initialized buffer and publishes it only on true.
 * Do not change the renderer's viewport or scale to make a still succeed. */
static inline bool rg35xxsp_still_read(SDL_Renderer *ren, SDL_Texture *target,
                                     int w, int h, void *px, size_t bytes)
{
	SDL_Rect rect = { 0, 0, w, h };
	size_t n;

	if (!px || !rg35xxsp_still_bytes(w, h, &n) || n != bytes ||
	    !rg35xxsp_still_matches(ren, target, w, h))
		return false;
	if (SDL_RenderReadPixels(ren, &rect, SDL_PIXELFORMAT_XRGB8888, px, w * 4) != 0)
		return false;
	return rg35xxsp_still_matches(ren, target, w, h);
}

#endif

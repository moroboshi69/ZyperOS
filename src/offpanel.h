/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_OFFPANEL_H
#define ZYPEROS_OFFPANEL_H

/* A small picture drawn with the launcher's own type and marks and never
 * shown: for a program that shows it itself. While a game has the panel too. */
#include "design.h"

#include <SDL.h>

/* w x h pixels, a pixel a unit, `draw`n on `on`: ARGB8888 and opaque, the
 * caller's to free; NULL where it could not be made. The renderer is left as it
 * was. */
SDL_Surface *offpanel(SDL_Renderer *r, int w, int h, ds_rgb on, void (*draw)(SDL_Renderer *r, void *ctx), void *ctx);

#endif

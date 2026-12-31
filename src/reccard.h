/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RECCARD_H
#define ZYPEROS_RECCARD_H

/* What a recording or a stream shows in place of a private screen (DESIGN.md
 * 11.61): Zyper, "One Moment" and why, in the player's language; the reason
 * alone where the look has Zyper off. Always dark, whatever the theme. The
 * capture puts it in the picture (src/zycap/card.h). */
#include <SDL.h>

/* Drawn, the caller's to free; NULL where it could not be */
SDL_Surface *reccard_draw(SDL_Renderer *r);
/* Its file (CAP_CARD) as the language and the look are now, before a capture is
 * started. Written once for each. */
void reccard_ready(SDL_Renderer *r);
/* The same card for a share over a port that cannot be shown, with why:
 * CAP_CARD_PORT, before the launcher leaves for a port */
void reccard_port_ready(SDL_Renderer *r);
SDL_Surface *reccard_port_draw(SDL_Renderer *r);

#endif

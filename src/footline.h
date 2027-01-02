/* SPDX-License-Identifier: GPL-3.0-only */
/* The bottom line of the media app, one on every screen of it (DESIGN.md
 * 11.93): B, A, one of START, L2/R2 and Up/Down, MENU, Y and X, each in a
 * place of its own. A key a screen has no use for leaves its place empty and
 * moves no other. */
#ifndef ZYPEROS_FOOTLINE_H
#define ZYPEROS_FOOTLINE_H

#include <SDL.h>

#include "keyhints.h"

/* `n` of them in any order, on the middle `cy`. Words too long for their
 * places, in some language, share the line's room in the same order. */
void footline_draw(SDL_Renderer *r, const key_hint *h, int n, int cy, Uint8 alpha);
/* ...Album's pages: the same order, MENU and Y placed for its words, which
 * are longer */
void footline_album(SDL_Renderer *r, const key_hint *h, int n, int cy, Uint8 alpha);

/* ...over a strip of pictures, which leaves room for one row: the last of `h`
 * that do not fit in the row are left out, and Help has them all */
void footline_album_row(SDL_Renderer *r, const key_hint *h, int n, int cy, Uint8 alpha);

#endif

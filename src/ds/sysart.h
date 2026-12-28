/* SPDX-License-Identifier: GPL-3.0-only */
/* A system's pixel art small, in a row that is about one of its games: the
 * home's own still of it (design/systems/system-icons, the picture
 * src/home.c draws for every system out of focus), its cells unsmoothed and
 * its square on whole pixels of the panel. A still is read the first time it
 * is drawn and kept until the launcher ends or DS_SYSART_KEEP newer ones
 * came. Part of the design system (src/ds/, DESIGN.md "Where each part
 * lives"). */
#ifndef ZYPEROS_DS_SYSART_H
#define ZYPEROS_DS_SYSART_H

#include <SDL.h>

#define DS_SYSART_KEEP 16

/* `key` the art's (home_art_key of a system's tag): NULL, or one with no
 * still, draws nothing. Its left at `x`, its middle at `cy`, `size` square,
 * at `al`. */
void ds_sysart_draw(SDL_Renderer *r, const char *key, int x, int cy, int size, Uint8 al);

/* Every still freed (ui_quit) */
void ds_sysart_free(void);

#endif

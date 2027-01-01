/* SPDX-License-Identifier: GPL-3.0-only */
/* What is said in a video, over its picture (DESIGN.md 11.93): white with a
 * black edge in either theme, since what is under it is the picture's and
 * not the theme's. In any language the launcher's faces have, whatever it is
 * in itself (ui_sub_face). Part of the design system (src/ds/, DESIGN.md
 * "Where each part lives"). */
#ifndef ZYPEROS_DS_CAPTION_H
#define ZYPEROS_DS_CAPTION_H

#include <SDL.h>

typedef enum { DS_CAPTION_SMALL, DS_CAPTION_MEDIUM, DS_CAPTION_LARGE, DS_CAPTION_SIZES } ds_caption_size;

/* `text`, its lines parted by '\n', centered with its last line's foot at
 * `foot`. A text with a line too wide for the screen is parted again. */
void ds_caption_draw(SDL_Renderer *r, const char *text, ds_caption_size size, int foot);

#endif

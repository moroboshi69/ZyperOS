/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SAVER_CARD_H
#define ZYPEROS_SAVER_CARD_H

/* The card at the foot of a screensaver that says what is on the screen
 * (DESIGN.md 11.37): Game Videos' game, and Album's picture, in the
 * screensaver and in its slideshow. A box of pixel art (src/pixelbox.h), the
 * game's console standing in it on its system's color, the system in the
 * quiet line over the name, and Zyper looking over it. */
#include "config.h"
#include "pixelbox.h"

#include <SDL.h>
#include <stdbool.h>

/* What it says. NULL or "" for one there is not: a card has only the lines
 * and the console it has words and a picture for. */
typedef struct {
	const char *name;
	const char *sys;      /* its system; left out where it is the name too */
	const char *when;     /* the picture's day and time, beside the system
	                       * where both fit, else on a line of its own under
	                       * the name */
	const char *tag;      /* the console's (home_art_key) */
	unsigned    accent;   /* the system's color */
	bool        one_line; /* a long name stays on one line, its console
	                       * smaller for it (Album); else it takes two */
} saver_card_words;

/* What it keeps from one frame to the next */
typedef struct {
	pixelbox     box;
	SDL_Texture *art, *head;
	int          art_w, art_h;
	char         art_tag[CFG_STR];   /* the one `art` is of */
} saver_card;

/* Where all of it is for these words, its console and Zyper too: a cover
 * goes clear of that */
SDL_Rect saver_card_place(SDL_Renderer *r, saver_card *c, const saver_card_words *w);
/* It, `alpha` of the way in; `now` for Zyper's eyes */
void saver_card_draw(SDL_Renderer *r, saver_card *c, const saver_card_words *w, float alpha, unsigned now);
/* Whether his eyes are shut at `now`: a frame is due when that changes */
bool saver_card_blinks(unsigned now);
/* The time at the top's left, as tall as the keys' box across from it, for a
 * show that has no keys (Album); nothing on a handheld whose clock was never
 * set */
void saver_time_draw(SDL_Renderer *r, pixelbox *b);
void saver_card_free(saver_card *c);

#endif

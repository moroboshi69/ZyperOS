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
	pixelbox     box, time_box;
	SDL_Texture *art, *head;
	int          art_w, art_h;
	char         art_tag[CFG_STR];   /* the one `art` is of */
} saver_card;

/* Where all of it is for these words, its console and Zyper too: a cover
 * goes clear of that */
SDL_Rect saver_card_place(SDL_Renderer *r, saver_card *c, const saver_card_words *w);
/* It and the time over the picture, `in` of the way in, 0 to 1 (saver_tell,
 * src/saver.h): the card comes up from under the screen's foot with Zyper on
 * it, the time down from over its top. `now` for his eyes. */
void saver_card_draw(SDL_Renderer *r, saver_card *c, const saver_card_words *w, float in, unsigned now);

/* The boxes at the top: how tall both are in cells, the time's at the left
 * and the keys' across from it; where the time's is, none on a handheld whose
 * clock was never set; and what is drawn after this goes up with them, `in`
 * of the way in, until the view it had is set again */
int      saver_top_cells(void);
SDL_Rect saver_time_place(void);
SDL_Rect saver_top_slide(SDL_Renderer *r, float in);
void     saver_slide_end(SDL_Renderer *r, const SDL_Rect *was);

/* Whether his eyes are shut at `now`: a frame is due when that changes */
bool saver_card_blinks(unsigned now);
void saver_card_free(saver_card *c);

#endif

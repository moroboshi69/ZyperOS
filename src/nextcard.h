/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_NEXTCARD_H
#define ZYPEROS_NEXTCARD_H

#include <stdbool.h>

/* The card that names the next episode (DESIGN.md 11.93): up for the last
 * NC_BEFORE_S of an episode that another follows. A plays that one now, B
 * hides the card and the video then stops at its end, and with neither the
 * next one starts by itself.
 *
 * Hidden, it stays hidden for the rest of that video; going back before the
 * last NC_BEFORE_S, or another video, takes the answer back. A video not twice
 * as long as the card's time has none: it would be up for most of it.
 *
 * Pure, the place given: tools/nextcard-check.c holds it. */

#define NC_BEFORE_S 20

typedef struct {
	int  index;            /* the video it is of, by its place in the queue */
	bool hidden;           /* B hid it: the video stops at its end */
	int  left;             /* the seconds it says; 0 while it is not up */
} nextcard;

/* No card, nothing answered */
void nc_reset(nextcard *c);
/* The card away without an answer (the lock, a page over the player): B's
 * answer for this video stays */
void nc_away(nextcard *c);
/* The player as it is: video `index`, `at` of `len` seconds in (0: not
 * known), `next` another one follows by itself. True while the card is up. */
bool nc_see(nextcard *c, int index, double at, double len, bool next);
/* B: true when there was a card to hide */
bool nc_hide(nextcard *c);

#endif

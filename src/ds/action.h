/* SPDX-License-Identifier: GPL-3.0-only */
/* The action button (DESIGN.md 11.104): the one filled button a page has,
 * which A presses. A menu row tall with radius-row's corners, its word in
 * **menu** with A's glyph before it, as B's is before a question's safe
 * answer (11.3). It says what A does now and shows how far that is:
 *
 *   DS_ACT_FILL   the **accent** fill, its word in **on-accent**: the
 *                    thing to do (Get, Update)
 *   DS_ACT_QUIET  **raised**, its word in **text**: done, and A only
 *                    opens it (Open)
 *   DS_ACT_RING   **raised**, a ring that fills from the top in
 *                    **accent-ink** on **track** where A's glyph was, and
 *                    beside it the percent in **meta**, its digits of one
 *                    width, or a word (Paused, Checking); the ring's arc in
 *                    **warning** for a wait
 *
 * A word too wide for the button's least width makes the button wider, as
 * far as the caller gives it room; past that it is set in **meta**. The
 * small form is the short head's of a scrolled page: lower, in **meta**.
 *
 * Part of the design system (src/ds/, DESIGN.md "Where each part lives"):
 * it lays out and draws; which word and what A does are the caller's. */
#ifndef ZYPEROS_DS_ACTION_H
#define ZYPEROS_DS_ACTION_H

#include <SDL.h>
#include <stdbool.h>

typedef enum { DS_ACT_FILL, DS_ACT_QUIET, DS_ACT_RING } ds_action_kind;

typedef struct {
	ds_action_kind kind;
	const char *word;   /* its word; NULL beside a ring for the percent */
	int percent;        /* 0 to 100, beside a ring with no word */
	float fill;         /* the ring, of a turn */
	bool warn;          /* the ring's arc in **warning** */
	bool small;         /* the short head's form */
} ds_action;

/* How tall it is, and how wide for its word: the form's own width, or what
 * the word needs where that is more, `most` at most (0: no most) */
int ds_action_height(const ds_action *b);
int ds_action_width(const ds_action *b, int most);

/* Drawn in `q` (ds_action_width by ds_action_height). `k`: how far a change
 * of what it says has come, 0 to 1 (eased by the caller, in **quick**): it
 * starts pressed in, as a question's answer is pressed, and comes back. */
void ds_action_draw(SDL_Renderer *r, const ds_action *b, SDL_Rect q, float k);

#endif

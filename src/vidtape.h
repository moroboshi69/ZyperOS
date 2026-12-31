/* SPDX-License-Identifier: GPL-3.0-only */
/* VHS Effect over a video (DESIGN.md 11.93): the picture, the player's words,
 * its keys and its Details as a video tape shows them, with the look a game's
 * rewind has (diatom/src/tapelook.h, whose code this is built from). The time
 * bar is lit as the words are and stays straight. */
#ifndef ZYPEROS_VIDTAPE_H
#define ZYPEROS_VIDTAPE_H

#include "ds/bottom_menu.h"

/* Whether it is on, for a clip of a game (on until turned off) or for a film
 * (off until turned on), kept; and turned */
bool vidtape_on(bool clip);
void vidtape_turn(bool clip);

typedef enum { VT_PLAY, VT_STILL, VT_JOG, VT_REW, VT_FF, VT_SLOW, VT_SET_START, VT_SET_END } vt_kind;

#define VT_KEYS 8

typedef struct {
	vt_kind     kind;
	float       ctl;            /* 0 to 1: how much of the controls is on */
	double      at, len, rate;  /* the second, the length, the speed */
	double      from, to;       /* the part that loops or is set, `to` 0 for none */
	const char *title;
	const char *key[VT_KEYS][2]; /* two rows of four: the key and its word */
	SDL_Rect    pic, src;       /* where the picture stands on the screen, and what part of it */
} vt_view;

/* One frame of it over the whole screen, in place of the picture and of all
 * that is drawn over it. True while it moves by itself. */
bool vidtape_draw(SDL_Renderer *r, const vt_view *v);
/* Details on the next frames, over the picture; NULL as it closes */
void vidtape_menu(const ds_bottom_menu *m);
/* A page of Help over all of it (src/mp4help.h), its lines from the top down:
 * words in the player's language and the recorder's own letters for buttons,
 * each from its letter `x` on, of VT_WIDE. NULL as it closes. */
#define VT_WIDE 50
#define VT_RUNS 12
#define VT_LINES 16
typedef struct { const char *s; bool key; int x; } vt_run;
typedef struct { vt_run run[VT_RUNS]; int n; bool head; } vt_line;
typedef struct {
	const char *title;
	char        place[12];
	vt_line     line[VT_LINES];
	int         n, sel;         /* the line under the cursor, -1 for none */
	float       k;              /* how much of it is there, as one page turns to another */
	const char *key[4][2];
} vt_help;
void vidtape_help(const vt_help *h);
/* How many letters wide `s` is */
int vidtape_width(const char *s);
/* The player opens: nothing of the last one is on it. With `still`, a shot's:
 * all of it in its place */
void vidtape_reset(bool still);

#endif

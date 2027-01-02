/* SPDX-License-Identifier: GPL-3.0-only */
/* Loop and Trim's panel (DESIGN.md 11.68), at the top of a clip that stands:
 * what is asked for, where the clip is, and the keys. Its rules are
 * diatom/src/clipcut.h's. A recorded clip's is drawn here; a clip's is put
 * together in Diatom from the same parts (src/clipcontrols.c), and with VHS
 * Effect on both are drawn by diatom/src/tapelook.h, from the same lines. */
#ifndef ZYPEROS_CUTPANEL_H
#define ZYPEROS_CUTPANEL_H

#include <SDL.h>
#include <SDL_ttf.h>

#include "../diatom/src/clipcut.h"

#define CUT_X     64                     /* the player's own (NPV_X) */
#define CUT_H     166
#define CUT_MARK  (SDL_Color){ 240, 160, 0, 255 }   /* an end that is set, on the bar */

/* Line `i` of step `step`, its keys in brackets; `saves`: a clip can be made here */
void cut_words(int step, int i, bool saves, char *out, size_t n);
/* The last heading, "3. Ready: %s to %s", cut at its times */
typedef struct { char s[3][64]; } cut_ready;
void cut_ready_words(cut_ready *c);
const char *cut_head(int step);
TTF_Font *cut_head_font(void);
int cut_head_cy(void);

/* The panel with its top at `y`, without the times (and without the last
 * step's heading) for the parts of it */
void cut_panel_ground(SDL_Renderer *r, int step, bool saves, int y);
/* ...and all of it `up` of the way down, standing at second `at` */
void cut_panel_draw(SDL_Renderer *r, const clip_cut *c, double at, bool saves, float up);
/* A time to the hundredth */
void cut_time(double sec, char *out, size_t n);

#endif

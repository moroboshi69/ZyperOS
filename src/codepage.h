/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_CODEPAGE_H
#define ZYPEROS_CODEPAGE_H

/* A page that lets somebody in from a phone or a computer: Zyper beside the
 * heading, what the page waits for under it, a QR code on its tile at the
 * left, and beside it the steps, or the address and the PIN. The one drawing of
 * these for Private Network's sign-in (src/mesh_screen.c), Immich's
 * (src/immich_screen.c), File Transfer's PIN (src/xfer_screen.c) and Share
 * Screen (src/sharepanel.c); DESIGN.md 11.35, 11.96 and 11.98. */

#include <SDL.h>
#include <stdbool.h>

#include "app.h"
#include "ds/page.h"
#include "hotfit.h"

/* The page's top (page_top), and its frame with one edge for the whole page:
 * what stands under Zyper begins where he does, and ends as far from the right */
ds_page_frame codepage_top(app *a, float smile);

/* What the line under the heading does while the page waits: nothing, three
 * dots going round after it, or one dot, still, as somebody is there */
typedef enum { CODEPAGE_STILL, CODEPAGE_WAITS, CODEPAGE_HERE } codepage_state;
void codepage_head(SDL_Renderer *r, const ds_page_frame *pf, const char *title, const char *sub, codepage_state st,
                   unsigned now);

/* The code's tile at the page's left, from the body's top; its side. `url` ""
 * before there is a code: its tile, as large as most of them. `open` for a code
 * that is anybody's, or whose page has a mark of its own (Share Screen's); any
 * other is hidden from a recording and from who watches. */
int codepage_code(SDL_Renderer *r, const ds_page_frame *pf, const char *url, bool open);
/* Where what stands beside a tile of `side` begins */
int codepage_beside(const ds_page_frame *pf, int side);

/* A PIN, a key a digit, from (x, y): **raised** in an **edge** frame, the digit
 * in **title** **text**, as the browser's four boxes take it (its size, and
 * the places of the page: src/hotfit.h) */
void codepage_pin(SDL_Renderer *r, int x, int y, const char *pin);
int codepage_pin_w(const char *pin);

/* The page "What You Need" (DESIGN.md 11.98), for whatever needs something of
 * the player's own first: a code at the left and three steps beside it, and
 * where the line under the code goes; and that line, `warn` in the warning's
 * color */
int  need_steps_draw(SDL_Renderer *r, const ds_page_frame *pf, const char *url, bool open, char text[3][160]);
void need_line_draw(SDL_Renderer *r, const ds_page_frame *pf, const char *line, int cy, bool warn);

#endif

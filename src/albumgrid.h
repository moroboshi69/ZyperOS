/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_ALBUMGRID_H
#define ZYPEROS_ALBUMGRID_H

/* Album's grid as numbers (DESIGN.md 11.68): where each picture and each
 * album sits on the canvas, where a press of the d-pad goes, how far the
 * grid has to scroll, and which cells are near the window. No SDL and no
 * file: src/album_screen.c draws from it, and tools/album-check.c holds it
 * (make check-album). Its sizes are src/ds/layout.h's DS_ALBUM_*.
 *
 * Everything is in the canvas's units, y from the top of the grid's own
 * content (0 is its first heading, or its first row's room), not of the
 * screen: the page draws a cell at DS_ALBUM_TOP + y - the scroll.
 *
 * Three pictures in a row on a 1024-wide canvas, 288 units each and 16
 * apart; zoomed out five, seven, then ten, 6 apart. Each cell is a screen's
 * shape, 4:3, and has the whole of its picture. A wider canvas
 * has as many of about that size as fill it, and a taller one a taller
 * window. The albums are four in a row there, 206
 * by 154, 24 apart, each with the room of its name under it. */
#include <stdbool.h>

typedef struct { int x, y, w, h, row, col; } alb_cell;
/* A heading: its top, and the first picture under it */
typedef struct { int y, item; } alb_headpos;
typedef struct {
	alb_cell *cell;
	int n;
	alb_headpos *head;
	int nhead;
	int height;        /* of the whole content */
	int cols;
	int view_h;        /* the window's height on this canvas */
	bool albums;
} alb_layout;

/* The grid's zooms, the nearest first; each is also how its headings group
 * the days (src/album.h's alb_group, the same number). And about how wide a
 * picture is at one. */
#define ALB_ZOOMS 4
#define ALB_ZOOM_SHIPS 1                 /* the games' Grid view (src/gamegrid.h) */
#define ALB_ZOOM_ALBUM 0                 /* Album's own */
int alb_zoom_tile(int zoom);
/* ...and how far apart they are */
int alb_gap(int tile);

/* The pictures: key[i] is picture i's heading (alb_head.key), a new heading
 * wherever it changes; `flat` for a grid with no headings at all (an
 * album's); `tile` about how wide each is (alb_zoom_tile). False with no
 * memory; `out` is then empty. */
bool alb_lay_photos(const long *key, int n, bool flat, int tile, int canvas_w, int canvas_h, alb_layout *out);
bool alb_lay_albums(int n, int canvas_w, int canvas_h, alb_layout *out);
void alb_lay_free(alb_layout *l);

/* Where a press goes from `cur`: dx -1 or 1 along the order (Right at a
 * row's end goes on to the next row), dy -1 or 1 to the row over or under,
 * in the same column or that row's last. -1 at an end. */
int alb_move(const alb_layout *l, int cur, int dx, int dy);
/* The scroll that has `cur` in sight, changed from `top` only as far as it
 * must be: a picture keeps the room of a heading over it and a little under
 * it, an album a little over it and the room of its name under it. */
int alb_aim(const alb_layout *l, int cur, int top);
/* How much of the window shows at `top`: all of it, or as far as the row or
 * the heading whose first line alone would show under the last whole one */
int alb_shown(const alb_layout *l, int top);
/* The cells within a picture's height of the window at `top`: the first and
 * the last (last < first for none). These are the ones worth a texture. */
void alb_window(const alb_layout *l, int top, int *first, int *last);
/* The heading that has scrolled off the window's top at `top`, the one the
 * page keeps in sight as a pill; -1 for none */
int alb_head_at(const alb_layout *l, int top);

/* A picture of w x h in a room: with `whole`, at the largest whole number
 * of times its size that fits (a screenshot's pixels stay square and
 * sharp); otherwise, and when not even once fits, as large as fits at its
 * own shape. */
void alb_fit(int w, int h, int room_w, int room_h, bool whole, int *ow, int *oh);

/* The viewer's zoom: `step` times the size alb_fit gives, 1 the whole of it,
 * so a screenshot's pixels stay whole at every step */
#define ALB_STEPS 4
void alb_zoom_fit(int w, int h, int room_w, int room_h, bool whole, int step, int *ow, int *oh);
/* How far a side of `size` can move either way from its middle in a room,
 * its edge never coming inside the room's: 0 where it fits */
int alb_pan_most(int size, int room);

/* The tabs' row, which is the top bar's too: its free room is from `x0` to
 * `x1`, between the clock and the marks, and changes with the marks, the
 * language and the canvas. The names and the two keys beside them stand in
 * the middle of the screen, or as near to it as that room lets them. Where
 * they are too wide for it they close up, then go to the smaller face, then
 * the open tab stands alone between its keys, cut to what is left. */
#define ALB_TABS_MOST 6
typedef struct {
	bool small;                 /* the smaller face */
	int  first, n;              /* the tabs that are drawn */
	int  x[ALB_TABS_MOST];      /* where each starts, by its number */
	int  w;                     /* the most the open one may be wide */
	int  prev, next;            /* where the two keys start */
} alb_tabs_row;
/* `w` and `small` the `n` names' widths in the two faces, the `open` one's as
 * it is drawn open; `prev` and `next` the keys' widths */
void alb_tabs_fit(const int *w, const int *small, int n, int open, int prev, int next, int x0, int x1,
                  int canvas_w, alb_tabs_row *out);
/* Where a line `w` wide starts: in the middle of the screen, or as near to it
 * as the room lets it; at the room's start when it is wider than that */
int alb_line_x(int w, int x0, int x1, int canvas_w);

#endif

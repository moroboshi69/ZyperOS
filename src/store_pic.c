/* SPDX-License-Identifier: GPL-3.0-only */
/* The pictures of the store's states (src/store_pic.h) */
#include "store_pic.h"

#include "design.h"
#include "ds/layout.h"
#include "ds/mark.h"
#include "look.h"
#include "theme.h"
#include "ui.h"
#include "zyperdraw.h"

#include <math.h>

/* How Zyper is beside a state's thing: a tilt and a tongue, each one he has
 * already. At rest; the rig's failure, read from the rig itself halfway
 * through its hold, as the low-battery screen's shot reads it; and the
 * other way with his tongue in, the File Transfer page's wrong PIN. */
typedef enum { ZP_REST, ZP_FAILS, ZP_AWAY } zyper_pose;

static void pose_of(zyper_pose z, float *tilt, float *tongue)
{
	*tilt = ZYPER_TILT_DEG;
	*tongue = 1.0f;
	if (z == ZP_FAILS) {
		zr_rig rig;
		zr_pose p;

		zr_init(&rig, 0, 1);
		zr_fails(&rig, 0);
		p = zr_pose_at(&rig, DS_MS_HOLD_ZYPER_FAIL / 2);
		*tilt = p.tilt;
		*tongue = p.tongue;
	} else if (z == ZP_AWAY) {
		*tilt = ZYPER_WRONG_TILT_DEG;
		*tongue = 0.0f;
	}
}

/* Each state's thing, which side of him it stands on, and his look. He
 * looks away from a thing at his left: the sheet he does not take. */
static const struct { ds_pixel thing; bool left; zyper_pose z; } SCENE[] = {
	[STORE_PIC_NONE]         = { DS_PIXEL_NONE,    false, ZP_REST },
	[STORE_PIC_LOADING]      = { DS_PIXEL_OPEN,    false, ZP_REST },
	[STORE_PIC_OFFLINE]      = { DS_PIXEL_OFFLINE, false, ZP_FAILS },
	[STORE_PIC_FAILED]       = { DS_PIXEL_WORLD,   false, ZP_FAILS },
	[STORE_PIC_REFUSED]      = { DS_PIXEL_TORN,    true,  ZP_AWAY },
	[STORE_PIC_NEEDS_SYSTEM] = { DS_PIXEL_UPDATE,  false, ZP_REST },
	[STORE_PIC_NO_STORE]     = { DS_PIXEL_SHUT,    false, ZP_FAILS },
	[STORE_PIC_EMPTY]        = { DS_PIXEL_EMPTY,   false, ZP_REST },
	[STORE_PIC_NONE_INSTALLED] = { DS_PIXEL_SEAT,  false, ZP_REST },
	[STORE_PIC_CLOSED]       = { DS_PIXEL_SHUT,    false, ZP_REST },
};

static bool known(store_pic p)
{
	return p > STORE_PIC_NONE && (size_t)p < sizeof SCENE / sizeof SCENE[0];
}

/* ---- what moves ------------------------------------------------------------------- */

/* One step of every loop, near the twelve a second of Zyper's own. A loop
 * is where its part is at each step, in cells; it starts as its state comes
 * up and goes round. */
#define STEP_MS 80
#define STEPS(l) ((int)(sizeof (l) / sizeof (l)[0]))

/* The shutter's rows up out of its window's eleven: it runs up, past where
 * it stops, and holds; it comes down, and jumps a cell as it lands */
static const signed char SHUTTER[] = {
	0, 1, 2, 4, 6, 8, 9, 9, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 2, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
/* The world's rows that have their color, from its foot: it wells up,
 * sloshes, and sinks again */
static const signed char LEVEL[] = {
	0, 0, 0, 0, 0, 0, 0, 0, 2, 5, 9, 13, 15, 16, 15, 14, 15, 15, 15, 15, 15, 14, 11, 7, 3, 0, 1, 0, 0, 0, 0, 0, 0, 0,
};
/* The key's cells over its seat: it hovers, drops, bounces and sits; it is
 * pressed a cell in (1) and goes up again */
static const signed char KEY[] = {
	-7, -7, -7, -8, -8, -8, -7, -7, -7, -8, -6, -3, 0, -1, -2, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	1, -2, -5, -7, -8, -8,
};
/* How far out the lock's last row is of its first, in cells: a tug, and it
 * swings less each time */
static const signed char LOCK[] = {
	0, 0, 0, 0, 0, 0, 0, 1, 2, 2, 1, 0, -1, -2, -2, -1, 0, 1, 1, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
/* The full bar, in hundredths of its width, and the card over it, in the
 * panel's pixels up: the bar comes to its end and bumps the card */
static const signed char BAR[] = {
	62, 62, 62, 62, 62, 62, 66, 76, 90, 100, 100, 97, 95, 97, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100,
	100, 100, 100, 100, 100, 100, 100, 100,
};
static const signed char BUMP[STEPS(BAR)] = { [9] = 1, [10] = 2, [11] = 1 };

/* The box an app's place on the Apps symbol takes: the seats' two rows, and
 * over them the room the key hovers in */
#define SEATS_W  21
#define SEATS_H  29
#define SEAT_PITCH 11
#define SEAT_TOP 8

static const signed char *loop_of(store_pic p, int *n)
{
	switch (p) {
	case STORE_PIC_LOADING:        *n = STEPS(SHUTTER); return SHUTTER;
	case STORE_PIC_OFFLINE:        *n = STEPS(LEVEL);   return LEVEL;
	case STORE_PIC_NONE_INSTALLED: *n = STEPS(KEY);     return KEY;
	case STORE_PIC_CLOSED:         *n = STEPS(LOCK);    return LOCK;
	default:                       *n = 0;              return NULL;
	}
}

static int step_of(int n, unsigned at_ms)
{
	return (int)(at_ms / STEP_MS % (unsigned)n);
}

/* Milliseconds from `at_ms` to the first step at which the loop's part is
 * not where it is now */
static unsigned next_move(const signed char *loop, int n, unsigned at_ms)
{
	const int i = step_of(n, at_ms);
	int k = 1;

	while (k < n && loop[(i + k) % n] == loop[i]) k++;
	return (unsigned)k * STEP_MS - at_ms % STEP_MS;
}

static void thing_size(store_pic p, int *w, int *h)
{
	ds_pixel_size(SCENE[p].thing, w, h);
	if (p == STORE_PIC_NONE_INSTALLED) { *w = SEATS_W; *h = SEATS_H; }
}

/* A state's thing at `at_ms`, its left at `x` and its foot on `foot`, in
 * the panel's own pixels, a cell `c` of them */
static void thing_draw(SDL_Renderer *r, store_pic p, int x, int foot, int c, unsigned at_ms)
{
	const ds_pixel thing = SCENE[p].thing;
	int n, w, h, top, at, i;
	const signed char *loop = loop_of(p, &n);

	thing_size(p, &w, &h);
	top = foot - h * c;
	at = loop ? loop[step_of(n, at_ms)] : 0;
	if (p != STORE_PIC_NONE_INSTALLED) ds_pixel_stand(r, thing, x, foot, c, 255);
	switch (p) {
	case STORE_PIC_LOADING:
		/* the window is the shutter's own size, four cells in and seven down */
		ds_pixel_size(DS_PIXEL_SHUTTER, &w, &h);
		ds_pixel_part(r, DS_PIXEL_SHUTTER, (SDL_Rect){ 0, at, w, h - at }, x + 4 * c, top + 7 * c, c, 255);
		break;
	case STORE_PIC_OFFLINE:
		/* the outline's own row with the first */
		if (at > 0)
			ds_pixel_part(r, DS_PIXEL_WORLD, (SDL_Rect){ 0, h - 1 - at, w, at + 1 }, x, top + (h - 1 - at) * c, c, 255);
		break;
	case STORE_PIC_NONE_INSTALLED:
		for (i = 0; i < 4; i++)
			ds_pixel_part(r, DS_PIXEL_SEAT, (SDL_Rect){ 0, 0, SEATS_W, SEATS_H }, x + i % 2 * SEAT_PITCH * c,
			              top + (SEAT_TOP + i / 2 * SEAT_PITCH) * c, c, 255);
		ds_pixel_part(r, at > 0 ? DS_PIXEL_KEY_DOWN : DS_PIXEL_KEY, (SDL_Rect){ 0, 0, SEATS_W, SEATS_H },
		              x + SEAT_PITCH * c, top + (SEAT_TOP + at) * c, c, 255);
		break;
	case STORE_PIC_CLOSED:
		/* The sprite's own lock goes under the shutter's rows, and one
		 * that swings hangs a cell higher, a row at a time */
		ds_pixel_size(DS_PIXEL_SHUTTER, &w, &h);
		ds_pixel_part(r, DS_PIXEL_SHUTTER, (SDL_Rect){ 0, 4, w, 5 }, x + 4 * c, top + 13 * c, c, 255);
		ds_pixel_size(DS_PIXEL_LOCK, &w, &h);
		for (i = 0; i < h; i++) {
			/* a half goes to the even cell, so the rows step out one
			 * after the other */
			const int out = (int)lrintf((float)(at * i) / (float)(h - 1));

			ds_pixel_part(r, DS_PIXEL_LOCK, (SDL_Rect){ 0, i, w, 1 }, x + (8 + out) * c, top + (12 + i) * c, c, 255);
		}
		break;
	default:
		break;
	}
}

/* ---- the front's pictures ---------------------------------------------------------- */

int store_pic_height(store_pic p)
{
	return known(p) ? DS_STORE_SAY_ART : 0;
}

bool store_pic_moves(store_pic p, unsigned at_ms, unsigned *next)
{
	int n;
	const signed char *loop = loop_of(p, &n);

	if (!loop) return false;
	*next = next_move(loop, n, at_ms);
	return true;
}

static float scale_of(SDL_Renderer *r)
{
	float sx = 1.0f, sy = 1.0f;

	SDL_RenderGetScale(r, &sx, &sy);
	return sx > 0.0f ? sx : 1.0f;
}

void store_pic_draw(app *a, store_pic p, int cx, int top, unsigned at_ms)
{
	SDL_Renderer *r = a->r;
	const float sc = scale_of(r), h = (float)DS_PAGE_ZYPER_H;
	const float cy = (float)top + DS_STORE_SAY_ART / 2.0f;
	float tilt, tongue, zcx = (float)cx;
	int tw = 0, th = 0, cell = 1, gap, n;
	SDL_Rect zb;

	if (!known(p)) return;
	thing_size(p, &tw, &th);
	if (look_zyper_off()) {
		/* The thing alone, at the cell it has beside him, on his line */
		zy_grid(h, sc, &n, &cell);
		thing_draw(r, p, (int)lroundf((float)cx * sc) - tw * cell / 2, (int)lroundf((cy + h / 2.0f) * sc), cell, at_ms);
		return;
	}
	pose_of(SCENE[p].z, &tilt, &tongue);
	if (!zyper_cells_box(r, zcx, cy, h, tilt, tongue, &zb, &cell)) return;
	gap = (int)lroundf(DS_STORE_SAY_GAP * sc / (float)cell);
	if (gap < 1) gap = 1;
	/* The two as one picture about cx: he steps aside by half of what the
	 * thing and the gap add, on his own whole pixels */
	{
		const int span = (gap + tw) * cell;
		const float mid = (float)zb.x + (float)zb.w / 2.0f + (SCENE[p].left ? -1.0f : 1.0f) * (float)span / 2.0f;

		zcx += ((float)cx * sc - mid) / sc;
		if (!zyper_cells_box(r, zcx, cy, h, tilt, tongue, &zb, &cell)) return;
	}
	zyper_shadow_draw(r, zcx, cy, h, tilt, 1.0f);
	draw_zyper(r, zcx, cy, h, tilt, tongue, 0.0f, 255);
	thing_draw(r, p, SCENE[p].left ? zb.x - (gap + tw) * cell : zb.x + zb.w + gap * cell, zb.y + zb.h, cell, at_ms);
}

/* ---- an app's page ----------------------------------------------------------------- */

int store_pic_row_width(void)
{
	return DS_APP_ASK_ART;
}

int store_pic_row_height(bool full)
{
	return full ? DS_APP_ASK_ART + DS_RELATED + DS_BAR : DS_APP_ASK_ART;
}

unsigned store_pic_full_next(unsigned at_ms)
{
	const unsigned bar = next_move(BAR, STEPS(BAR), at_ms), bump = next_move(BUMP, STEPS(BUMP), at_ms);

	return bar < bump ? bar : bump;
}

void store_pic_row_draw(SDL_Renderer *r, ds_pixel thing, bool full, int x, int cy, unsigned at_ms)
{
	if (!full) {
		ds_pixel_draw(r, thing, x, cy, DS_APP_ASK_ART, 255);
		return;
	}
	/* No room: the card, and under it a bar as wide, full, in warning, as
	 * Storage shows a card that is full. The bar comes to its end and bumps
	 * the card off it. */
	{
		const int h = store_pic_row_height(true), i = step_of(STEPS(BAR), at_ms);
		const float sc = scale_of(r);

		ds_pixel_draw(r, DS_PIXEL_CARD, x, cy - h / 2 + DS_APP_ASK_ART / 2 - (int)lroundf((float)BUMP[i] / sc),
		              DS_APP_ASK_ART, 255);
		ds_bar_in(r, &(SDL_Rect){ x, cy + h / 2 - DS_BAR, DS_APP_ASK_ART, DS_BAR }, DS_APP_ASK_ART * BAR[i] / 100,
		          ui_col(theme()->track, 255), ui_col(theme()->warning, 255));
	}
}

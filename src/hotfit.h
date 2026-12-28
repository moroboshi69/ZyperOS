/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_HOTFIT_H
#define ZYPEROS_HOTFIT_H

/* The places of the hotspot screen (src/hotpanel.c, DESIGN.md 11.16) and of a
 * page that lets somebody in by a code (src/codepage.c), and how an address
 * that a person copies by eye goes beside Share Screen's code (11.96): whole
 * and still, never cut, faded or sliding. And the line under the title of
 * Share Screen's other pages (src/sharepanel.c), which keeps the same rule. No
 * drawing here and no font, so tools/hotfit-check.c holds it. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "design.h"
#include "ds/layout.h"
#include "linebreak.h"

/* Everything starts 6 grid steps in from the left, as the lab drew it */
#define HOT_LEFT     (6 * DS_GRID)
#define HOT_TITLE_Y  (7 * DS_GRID)       /* the title's line */
#define HOT_SUB_Y    (17 * DS_GRID)      /* the line under it */
#define HOT_CODE_Y   (26 * DS_GRID)      /* the code's tile */
/* One module of the code is 12 units: half again the grid step, so the code is
 * 444 units, 5.5 cm on the Pixel 2, which a phone reads from arm's length.
 * On the panel that is 7.5 pixels, so every other module's edge falls between
 * two pixels; tools/qr-check.c's reading is of a picture at the panel's own
 * size for that reason. Four modules of light around it, as the standard asks. */
#define HOT_MODULE   12
#define HOT_QUIET    4
/* The column beside the code: its gap from the code, where it starts, and
 * each of its three entries' step down it */
#define HOT_GAP      (8 * DS_GRID)
#define HOT_COL_Y    (27 * DS_GRID)
#define HOT_STEP     (15 * DS_GRID)
#define HOT_ROWS_Y   (73 * DS_GRID)      /* Phones, then Now under it */
#define HOT_ROW_STEP (6 * DS_GRID)

/* The column's width beside a code of `modules` a side, on a canvas `canvas_w` wide */
static inline int hotfit_room(int canvas_w, int modules)
{
	return canvas_w - 2 * HOT_LEFT - (modules + 2 * HOT_QUIET) * HOT_MODULE - HOT_GAP;
}

/* ---- a page that lets somebody in (src/codepage.h) ---- */

/* Its left edge, Zyper's own, and as far from the right */
#define CODEPAGE_EDGE (DS_PAGE_ZYPER_X - DS_PAGE_ZYPER_H / 2)
/* The code's tile: as many whole units a module as 360 has room for */
#define CODEPAGE_SIDE 360
#define CODEPAGE_GAP  (5 * DS_GRID)
static inline int hotfit_code_side(int modules)
{
	const int across = modules + 2 * HOT_QUIET;

	return across * (CODEPAGE_SIDE / across);
}
/* The room beside it on a canvas `canvas_w` wide */
static inline int hotfit_beside(int canvas_w, int modules)
{
	return canvas_w - 2 * CODEPAGE_EDGE - hotfit_code_side(modules) - CODEPAGE_GAP;
}
/* A PIN's key, one a digit, and the gap between two */
#define CODEPAGE_KEY_W   (10 * DS_GRID)
#define CODEPAGE_KEY_H   (12 * DS_GRID)
#define CODEPAGE_KEY_GAP (2 * DS_GRID)
/* The words in the PIN's place, where no PIN is taken any more */
#define CODEPAGE_NO_PIN_LINES 4
/* An address under its name fits over the PIN and its name at the code's foot */
static inline bool hotfit_over_pin(int modules, int address_h)
{
	return 2 * DS_LINE_META + address_h + DS_GRID + CODEPAGE_KEY_H <= hotfit_code_side(modules);
}

/* How wide `s` is with its digits tabular, in **menu** or, `small`, in **meta** */
typedef int (*hotfit_width)(void *ctx, bool small, const char *s);

typedef struct {
	bool small;                  /* in **meta** */
	int  lines;                  /* 1 or 2 */
	char line[2][64];
} hotfit;

/* An address "host:port/way" in `room`: one line in **menu**; else two there,
 * the host and then ":port/way"; else the same two in **meta**, the smallest
 * a value is. */
static inline hotfit hotfit_address(const char *s, int room, hotfit_width width, void *ctx)
{
	const char *port = strrchr(s, ':');
	hotfit f = { .lines = 1 };

	snprintf(f.line[0], sizeof f.line[0], "%s", s);
	if (width(ctx, false, s) <= room || !port || port == s) return f;
	f.lines = 2;
	snprintf(f.line[0], sizeof f.line[0], "%.*s", (int)(port - s), s);
	snprintf(f.line[1], sizeof f.line[1], "%s", port);
	f.small = width(ctx, false, f.line[0]) > room || width(ctx, false, f.line[1]) > room;
	return f;
}

/* The height those lines take */
static inline int hotfit_height(const hotfit *f)
{
	return f->small ? f->lines * DS_LINE_META : f->lines == 1 ? DS_TYPE_MENU : f->lines * DS_LINE_MENU;
}

/* No text here takes more lines than this */
#define HOT_LINES 2

/* Whether `lines` hold all of `text`: lb_fill puts dots where a word or the
 * last line did not fit. Spaces are not compared, a break takes one. */
static inline bool hotfit_all(const char *text, char lines[][LB_LINE], int n)
{
	for (int i = 0; i < n; i++)
		for (const char *p = lines[i]; *p; p++) {
			if (*p == ' ') continue;
			while (*text == ' ') text++;
			if (*text++ != *p) return false;
		}
	while (*text == ' ') text++;
	return !*text;
}

/* `say`, a sentence with a TV's `name` at its %s, into `out`, for `most` lines
 * `room` wide: the name whole where all of it fits, else the name alone
 * shortened, with dots at its end, by as little as makes it fit. The sentence
 * round it is never cut. The name's start stays, and with it the tag that
 * marks the frame (src/private.h). True when all of `out` fits. */
static inline bool hotfit_named(char *out, size_t size, const char *say, const char *name, int room, int most,
                                lb_width_fn width, void *ctx)
{
	char lines[LB_MAX_LINES][LB_LINE], cut[LB_LINE];
	size_t n;

	snprintf(cut, sizeof cut, "%s", name);
	n = strlen(cut);
	for (;;) {
		snprintf(out, size, say, cut);
		if (hotfit_all(out, lines, lb_fill(out, room, most, width, ctx, lines))) return true;
		/* A character less, and no space or mark before the dots, as lb_fit has them */
		if (n) n--;
		while (n && ((unsigned char)name[n] & 0xC0) == 0x80) n--;
		while (n && strchr(" ,;:-", name[n - 1])) n--;
		if (n < 2) return false;
		snprintf(cut, sizeof cut, "%.*s...", (int)(n < sizeof cut - 4 ? n : sizeof cut - 4), name);
	}
}

#endif

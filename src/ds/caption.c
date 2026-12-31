/* SPDX-License-Identifier: GPL-3.0-only */
/* What is said in a video, over its picture (src/ds/caption.h) */
#include "ds/caption.h"

#include "design.h"
#include "platform.h"
#include "ds/layout.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

/* More lines than this at once cover the picture: the rest is cut */
#define LINES 6
/* The edge, of the letters' size */
#define EDGE_OF 16

static const int SIZE[DS_CAPTION_SIZES] = { DS_VIDEO_SUB_SMALL, DS_VIDEO_SUB, DS_VIDEO_SUB_LARGE };

/* Laid out as what is said changes, not each frame */
static struct {
	char text[1024];
	int  size, width, n;
	char lines[LINES][LB_LINE];
} g_cap = { .size = -1 };

static void lay(TTF_Font *f, const char *text, int size)
{
	const int room = ZYPEROS_SCREEN_W - 2 * DS_MARGIN;
	char one[sizeof g_cap.text];
	const char *p, *end;
	bool wide = false, turns = false;

	if (g_cap.size == size && g_cap.width == room && !strncmp(g_cap.text, text, sizeof g_cap.text - 1)) return;
	snprintf(g_cap.text, sizeof g_cap.text, "%s", text);
	g_cap.size = size;
	g_cap.width = room;
	g_cap.n = 0;
	for (p = text; *p; p = *end ? end + 1 : end) {
		end = p + strcspn(p, "\n");
		snprintf(one, sizeof one, "%.*s", (int)(end - p), p);
		wide = wide || ui_text_width(f, one) > room;
		turns = turns || *p == '-';
	}
	/* The file parted it for its own letters' size: at ours it is one text,
	 * parted where it fits, but for two people's lines, each its own */
	if (wide && !turns) {
		char *q;

		snprintf(one, sizeof one, "%s", text);
		for (q = one; *q; q++) if (*q == '\n') *q = ' ';
		g_cap.n = ui_balance_lines(f, one, room, LINES, g_cap.lines);
		return;
	}
	for (p = text; *p && g_cap.n < LINES; p = *end ? end + 1 : end) {
		end = p + strcspn(p, "\n");
		snprintf(one, sizeof one, "%.*s", (int)(end - p), p);
		g_cap.n += ui_balance_lines(f, one, room, LINES - g_cap.n, g_cap.lines + g_cap.n);
	}
}

void ds_caption_draw(SDL_Renderer *r, const char *text, ds_caption_size size, int foot)
{
	static const int AT[8][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
	const int pt = SIZE[size], step = pt * 5 / 4, e = (pt + EDGE_OF / 2) / EDGE_OF, diag = e * 7 / 10;
	const SDL_Color ink = { 255, 255, 255, 255 }, edge = { 0, 0, 0, 255 };
	TTF_Font *f = ui_sub_face(pt);
	int i, k;

	if (!f || !text[0]) return;
	lay(f, text, size);
	/* Every line's edge first: one line's never lies over another's letters */
	for (k = 0; k <= 8; k++)
		for (i = 0; i < g_cap.n; i++) {
			const int d = k < 4 ? e : diag;
			const int y = ui_cap_y(f, foot - step * (g_cap.n - i) + step / 2);

			if (k < 8) ui_text(r, f, g_cap.lines[i], ZYPEROS_SCREEN_W / 2 + AT[k][0] * d, y + AT[k][1] * d, 0, edge);
			else       ui_text(r, f, g_cap.lines[i], ZYPEROS_SCREEN_W / 2, y, 0, ink);
		}
}

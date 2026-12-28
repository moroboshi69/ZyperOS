/* SPDX-License-Identifier: GPL-3.0-only */
/* See codepage.h. */
#include "codepage.h"

#include <stdio.h>
#include <string.h>

#include "design.h"
#include "ds/layout.h"
#include "hotpanel.h"      /* the code's tile */
#include "linebreak.h"
#include "platform.h"
#include "theme.h"
#include "ui.h"
#include "usbdrive_screen.h"   /* page_top */

#define STEP_DISC  (ui_font_line(UI_F_META) + DS_GRID)
#define DOT        (3 * DS_GRID / 2)

ds_page_frame codepage_top(app *a, float smile)
{
	ds_page_frame pf = page_top(a, smile);

	pf.x0 = CODEPAGE_EDGE;
	pf.x1 = ZYPEROS_SCREEN_W - CODEPAGE_EDGE;
	pf.body.x = pf.x0;
	pf.body.w = pf.x1 - pf.x0;
	pf.body.y += 2 * DS_GRID;
	pf.body.h -= 2 * DS_GRID;
	return pf;
}

/* The dots are src/linkpanel.c's */
void codepage_head(SDL_Renderer *r, const ds_page_frame *pf, const char *title, const char *sub, codepage_state st,
                   unsigned now)
{
	static const float A[3] = { 1.0f, 0.6f, 0.3f };
	const int n = st == CODEPAGE_WAITS ? 3 : st == CODEPAGE_HERE ? 1 : 0;
	int i, x;

	ds_page_head(r, pf, *sub ? DS_HEAD_SUB : DS_HEAD_BALANCED, title, sub, UI_GLYPH_COUNT, now);
	x = pf->head_x + ui_text_width(ui_font(UI_F_META), sub) + 2 * DS_GRID;
	for (i = 0; i < n && x + DOT <= pf->x1; i++, x += DOT + DS_GRID)
		ui_round_rect(r, &(SDL_Rect){ x, DS_PAGE_SUB_Y - DOT / 2, DOT, DOT }, DOT / 2,
		              ui_col(theme()->accent_ink, n == 1 ? 255 : (Uint8)(255.0f * A[(i - (int)(now / 300 % 3) + 3) % 3])));
}

int codepage_code(SDL_Renderer *r, const ds_page_frame *pf, const char *url, bool open)
{
	const int modules = hotpanel_code_modules(url[0] ? url : "https://login.tailscale.com/a/1a2b3c4d5e6f");
	const int side = hotfit_code_side(modules), cell = side / (modules + 2 * HOT_QUIET), top = pf->body.y;

	if (url[0] && open) hotpanel_code_in_open(r, pf->x0, top, 0, cell, url);
	else if (url[0]) hotpanel_code(r, pf->x0, top, cell, url);
	else hotpanel_code_none(r, pf->x0, top, (modules + 2 * HOT_QUIET) * cell);
	return side;
}

int codepage_beside(const ds_page_frame *pf, int side) { return pf->x0 + side + CODEPAGE_GAP; }

int codepage_pin_w(const char *pin)
{
	const int n = (int)strlen(pin);

	return n * CODEPAGE_KEY_W + (n - 1) * CODEPAGE_KEY_GAP;
}

void codepage_pin(SDL_Renderer *r, int x, int y, const char *pin)
{
	const ds_theme *t = theme();
	TTF_Font *f = ui_font(UI_F_TITLE);

	for (; *pin; pin++, x += CODEPAGE_KEY_W + CODEPAGE_KEY_GAP) {
		SDL_Rect k = { x, y, CODEPAGE_KEY_W, CODEPAGE_KEY_H };
		char d[2] = { *pin, '\0' };

		ui_round_rect(r, &k, DS_RADIUS_KEY, ui_col(t->edge, 255));
		ui_round_rect(r, &(SDL_Rect){ k.x + DS_FRAME, k.y + DS_FRAME, k.w - DS_FRAME * 2, k.h - DS_FRAME * 2 },
		              DS_RADIUS_KEY - DS_FRAME, ui_col(t->raised, 255));
		ui_text(r, f, d, k.x + k.w / 2, ui_cap_y(f, k.y + k.h / 2), 0, UI_TEXT);
	}
}

/* A code at the left and three steps beside it; where the line under the code
 * goes. Before the code is there its tile is, as large as most of them. */
int need_steps_draw(SDL_Renderer *r, const ds_page_frame *pf, const char *url, bool open, char text[3][160])
{
	TTF_Font *fm = ui_font(UI_F_META), *fn = ui_face_at(DS_TYPE_SUPPORT, true);
	const int side = codepage_code(r, pf, url, open), top = pf->body.y, line_h = STEP_DISC;
	const int x = codepage_beside(pf, side), tx = x + STEP_DISC + 2 * DS_GRID;
	char lines[3][2][LB_LINE], line[8];
	int n[3], i, k, y, gap = side;

	/* The steps from the code's top to its foot, the same air between each
	 * two; a line is as tall as its number's disc, so the words' first line
	 * is always level with the number */
	for (i = 0; i < 3; i++) {
		n[i] = ui_balance_lines(fm, text[i], pf->x1 - tx, 2, lines[i]);
		if (n[i] < 1) n[i] = 1;
		if (n[i] > 1) ui_fit_drawn(text[i]);
		gap -= n[i] * line_h;
	}
	gap /= 2;
	for (i = 0, y = top; i < 3; y += n[i] * line_h + gap, i++) {
		snprintf(line, sizeof line, "%d", i + 1);
		ui_round_rect(r, &(SDL_Rect){ x, y, STEP_DISC, STEP_DISC }, STEP_DISC / 2, ui_col(theme()->raised, 255));
		if (fn) ui_text(r, fn, line, x + STEP_DISC / 2, ui_cap_y(fn, y + STEP_DISC / 2), 0, UI_TEXT);
		for (k = 0; k < n[i]; k++)
			ui_text(r, fm, lines[i][k], tx, ui_cap_y(fm, y + k * line_h + STEP_DISC / 2), -1, UI_TEXT_SOFT);
	}
	return top + side + 5 * DS_GRID;
}

/* The line under the code, from its left edge: smaller where it is wider than
 * the page, and none where it still is, one nobody would type */
void need_line_draw(SDL_Renderer *r, const ds_page_frame *pf, const char *line, int cy, bool warn)
{
	TTF_Font *f = ui_font(UI_F_META);

	if (ui_text_width(f, line) > pf->x1 - pf->x0 && ui_face_at(DS_TYPE_SUPPORT, false)) f = ui_face_at(DS_TYPE_SUPPORT, false);
	if (ui_text_width(f, line) > pf->x1 - pf->x0) return;
	ui_text(r, f, line, pf->x0, ui_cap_y(f, cy), -1, warn ? ui_col(theme()->warning, 255) : UI_TEXT_DIM);
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* The bottom menu. See src/ds/bottom_menu.h. */
#include "ds/bottom_menu.h"

#include "ds/focus.h"
#include "ds/glyph.h"
#include "ds/layout.h"
#include "ds/mark.h"
#include "ds/panel.h"
#include "home.h"
#include "platform.h"   /* ZYPEROS_SCREEN_W, ZYPEROS_SCREEN_H */
#include "theme.h"
#include "ui.h"

#include <math.h>

static int in_sight(int nrows, int most)
{
	if (most < 1) most = DS_BOTTOM_ROWS;
	return nrows < most ? nrows : most;
}

static int first_of(int first, int sel, int nrows, int most)
{
	int n = in_sight(nrows, most);

	if (first > nrows - n) first = nrows - n;
	if (first < sel - n + 1) first = sel - n + 1;
	if (first > sel) first = sel;
	return first > 0 ? first : 0;
}

int ds_bottom_menu_first(int first, int sel, int nrows) { return first_of(first, sel, nrows, 0); }
int ds_bottom_menu_top(const ds_bottom_menu *m) { return first_of(m->first, m->sel, m->nrows, m->most); }

ds_bottom_lay ds_bottom_menu_place(const ds_bottom_menu *m, int w, int h)
{
	ds_bottom_lay l = { 0 };
	int y = DS_BOTTOM_TOP;

	l.title_y = y + DS_BOTTOM_TITLE / 2;
	y += DS_BOTTOM_TITLE;
	for (int k = 0; k < m->nlines && k < DS_BOTTOM_LINES; k++, y += DS_BOTTOM_LINE)
		l.line_y[k] = y + DS_BOTTOM_LINE / 2;
	l.rule_y = y + DS_BOTTOM_RULE_AT;
	l.row_y = y + DS_BOTTOM_ROWS_AT;
	l.row_h = m->pics ? DS_BOTTOM_ROW_PIC : m->most ? DS_BOTTOM_ROW_CLOSE : DS_BOTTOM_ROW;
	y = l.row_y + in_sight(m->nrows, m->most) * l.row_h + DS_BOTTOM_FOOT;
	if (m->nkeys) {
		l.keys_y = y - DS_BOTTOM_FOOT / 2 + DS_BOTTOM_KEYS / 2;
		y += DS_BOTTOM_KEYS;
	}
	l.panel = (SDL_Rect){ DS_BOTTOM_SIDE, h - y, w - 2 * DS_BOTTOM_SIDE, y };
	return l;
}

SDL_Rect ds_bottom_menu_pic(const ds_bottom_menu *m, int w, int h, int k)
{
	const ds_bottom_lay l = ds_bottom_menu_place(m, w, h);

	return (SDL_Rect){ l.panel.x + DS_BOTTOM_PAD, l.panel.y + l.row_y + (k - m->first) * l.row_h + (l.row_h - DS_BOTTOM_PIC_H) / 2, DS_BOTTOM_PIC_W, DS_BOTTOM_PIC_H };
}

ds_bottom_lay ds_bottom_menu_layout(int nlines, int nrows, int w, int h)
{
	return ds_bottom_menu_place(&(ds_bottom_menu){ .nlines = nlines, .nrows = nrows }, w, h);
}

/* A row's marks, ending at `right`: how wide they are, with their numbers or
 * without. Drawn when `r` is. */
#define MARK 40
static int marks(SDL_Renderer *r, TTF_Font *f, const ds_bottom_row *q, bool numbers, int right, int cy, int ty, SDL_Color ink)
{
	int w = 0;

	for (int k = q->nof - 1; k >= 0; k--) {
		if (numbers) {
			char n[16];

			SDL_snprintf(n, sizeof n, "%d", q->of[k].n);
			if (r) ui_text(r, f, n, right - w, ty, 1, ink);
			w += ui_text_width(f, n) + 8;
		}
		if (r) ui_glyph_draw(r, q->of[k].mark, right - w - MARK / 2, cy, MARK, ink);
		w += MARK + (k ? 16 : 0);
	}
	return w;
}

void ds_bottom_menu_draw(SDL_Renderer *r, const ds_bottom_menu *m, unsigned now)
{
	TTF_Font *title = ui_face_at(DS_BOTTOM_TITLE_SIZE, true), *meta = page_font(PAGE_META);
	TTF_Font *rowf = ui_face_at(DS_BOTTOM_ROW_SIZE, false);
	ds_bottom_lay l = ds_bottom_menu_place(m, ZYPEROS_SCREEN_W, ZYPEROS_SCREEN_H);
	float in = !m->at || now - m->at >= DS_MS_MOVE ? 1 : ds_out((float)(now - m->at) / (float)DS_MS_MOVE);
	int x = l.panel.x, w = l.panel.w, y = l.panel.y + (int)lroundf((float)DS_BOTTOM_RISE * (1 - in));
	int n = in_sight(m->nrows, m->most), first = ds_bottom_menu_top(m);
	char name[192];

	ui_scrim(r, 0);
	/* Its foot's corners are under the screen's edge, risen or rising */
	ui_panel(r, &(SDL_Rect){ x, y, w, l.panel.h + DS_RADIUS_PANEL + DS_BOTTOM_RISE }, DS_RADIUS_PANEL);
	ui_fit_text(title, m->title, name, sizeof name, w - 2 * DS_BOTTOM_PAD);
	ui_text(r, title, name, x + DS_BOTTOM_PAD, ui_cap_y(title, y + l.title_y), -1, UI_TEXT);
	for (int k = 0; k < m->nlines && k < DS_BOTTOM_LINES; k++)
		ui_text(r, meta, m->line[k], x + DS_BOTTOM_PAD, ui_cap_y(meta, y + l.line_y[k]), -1, UI_TEXT_DIM);
	ds_panel_rule(r, x + DS_BOTTOM_PAD, y + l.rule_y, w - 2 * DS_BOTTOM_PAD, ui_col(theme()->edge, 255));
	/* The upper one's foot is on the first row's edge: the rows go over it */
	if (first > 0)
		ds_more(r, (float)x + (float)w / 2, (float)(y + l.rule_y + DS_RULE + DS_BOTTOM_MORE_UP), true, UI_TEXT_DIM);
	if (first + n < m->nrows)
		ds_more(r, (float)x + (float)w / 2, (float)(y + l.row_y + n * l.row_h + DS_BOTTOM_MORE_DOWN), false, UI_TEXT_DIM);
	for (int k = 0; k < n; k++) {
		const ds_bottom_row *q = &m->row[first + k];
		int ry = y + l.row_y + k * l.row_h, cy = ui_cap_y(rowf, ry + l.row_h / 2), room = w - 2 * DS_BOTTOM_PAD, x0 = x + DS_BOTTOM_PAD;
		bool on = first + k == m->sel;
		SDL_Color over = ui_col(theme()->on_accent, q->dead ? 140 : 255);

		if (on)
			ui_round_rect(r, &(SDL_Rect){ x + DS_BOTTOM_FILL_IN, ry, w - 2 * DS_BOTTOM_FILL_IN, l.row_h },
			              DS_RADIUS_ROW, ui_col(theme()->accent, 255));
		if (first + k + 1 == m->check) {
			const int side = ui_cap_height(rowf) * 6 / 5;

			ui_glyph_draw(r, UI_GLYPH_CHECK, x + w - DS_BOTTOM_PAD - side / 2, ry + l.row_h / 2, side, on ? over : UI_TEXT);
			room -= side + DS_BOTTOM_VALUE_GAP;
		}
		if (q->value) {
			ui_text(r, rowf, q->value, x + w - DS_BOTTOM_PAD, cy, 1, on ? over : UI_TEXT_DIM);
			room -= ui_text_width(rowf, q->value) + DS_BOTTOM_VALUE_GAP;
		}
		if (q->nof) {
			const int all = marks(NULL, rowf, q, true, 0, 0, 0, over);
			const bool numbers = ui_text_width(rowf, q->word) + DS_BOTTOM_VALUE_GAP + all <= room;

			room -= marks(r, rowf, q, numbers, x + w - DS_BOTTOM_PAD, ry + l.row_h / 2, cy, on ? over : UI_TEXT_DIM) + DS_BOTTOM_VALUE_GAP;
		}
		if (m->pics) {
			const SDL_Rect box = { x0, ry + (l.row_h - DS_BOTTOM_PIC_H) / 2, DS_BOTTOM_PIC_W, DS_BOTTOM_PIC_H };
			SDL_Rect to = box;
			int pw = 0, ph = 0;

			ui_round_rect(r, &box, 6, ui_col(theme()->raised, 255));
			if (q->pic && !SDL_QueryTexture(q->pic, NULL, NULL, &pw, &ph) && pw > 0 && ph > 0) {
				if (pw * box.h > ph * box.w) to.h = ph * box.w / pw, to.y += (box.h - to.h) / 2;
				else to.w = pw * box.h / ph, to.x += (box.w - to.w) / 2;
				SDL_RenderCopy(r, q->pic, NULL, &to);
			} else if (!q->pic && q->pic_mark > 0 && q->pic_mark < UI_GLYPH_COUNT) {
				ui_glyph_draw(r, q->pic_mark, box.x + box.w / 2, box.y + box.h / 2, 52, UI_TEXT_DIM);
			}
			x0 += box.w + 24;
			room -= box.w + 24;
		}
		ui_fit_text(rowf, q->word, name, sizeof name, room);
		ui_text(r, rowf, name, x0, cy, -1, on ? over : q->dead ? UI_TEXT_DIM : UI_TEXT_SOFT);
	}
	for (int k = 0, at = x + DS_BOTTOM_PAD; k < m->nkeys; k++) {
		page_hint(r, m->key[k].key, m->key[k].label, at, y + l.keys_y, false, false);
		at += page_hint_width(m->key[k].key, m->key[k].label, false) + DS_HINTS_GAP;
	}
}

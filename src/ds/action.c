/* SPDX-License-Identifier: GPL-3.0-only */
/* The action button (src/ds/action.h) */
#include "ds/action.h"

#include "design.h"
#include "ds/gauge.h"    /* ds_ring_fill */
#include "ds/layout.h"
#include "theme.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>

int ds_action_height(const ds_action *b)
{
	return b->small ? DS_ACTION_SMALL_H : DS_MENU_ROW;
}

static int mark_w(const ds_action *b)
{
	if (b->kind == DS_ACT_RING) return b->small ? DS_ACTION_RING_SMALL : DS_ACTION_RING;
	return b->small ? DS_HINT_GLYPH : DS_CONFIRM_GLYPH;
}

static const char *word_of(const ds_action *b, char *buf, size_t n)
{
	if (b->word) return b->word;
	snprintf(buf, n, "%d%%", b->percent < 0 ? 0 : b->percent > 100 ? 100 : b->percent);
	return buf;
}

/* The word's face: menu, or meta in the small form and beside a ring, and
 * for a word that does not fit `room` in menu */
static TTF_Font *face(const ds_action *b, const char *word, int room)
{
	TTF_Font *fm = ui_font(UI_F_MENU), *fs = ui_font(UI_F_META);

	if (b->small || b->kind == DS_ACT_RING) return fs;
	return room > 0 && ui_text_width(fm, word) > room ? fs : fm;
}

static int need(const ds_action *b, TTF_Font *f, const char *word)
{
	int w = b->word ? ui_text_width(f, word) : ui_text_tabular_width(f, "100%");

	return 2 * DS_ACTION_PAD + mark_w(b) + DS_CONFIRM_GLYPH_GAP + w;
}

int ds_action_width(const ds_action *b, int most)
{
	char pct[8];
	const char *word = word_of(b, pct, sizeof pct);
	int least = b->small ? DS_ACTION_SMALL_W : DS_ACTION_W, w;

	w = need(b, face(b, word, 0), word);
	if (w < least) w = least;
	if (most > 0 && w > most) {
		/* In meta before it is wider than its room */
		w = need(b, ui_font(UI_F_META), word);
		if (w < least) w = least;
		if (w > most) w = most;
	}
	return w;
}

void ds_action_draw(SDL_Renderer *r, const ds_action *b, SDL_Rect q, float k)
{
	const ds_theme *thm = theme();
	char pct[8];
	const char *word = word_of(b, pct, sizeof pct);
	const int m = mark_w(b), room = q.w - 2 * DS_ACTION_PAD - m - DS_CONFIRM_GLYPH_GAP;
	TTF_Font *f = face(b, word, room);
	const bool fill = b->kind == DS_ACT_FILL;
	const SDL_Color ink = fill ? ui_col(thm->on_accent, 255) : UI_TEXT;
	const int ww = b->word ? ui_text_width(f, word) : ui_text_tabular_width(f, word);
	int total = m + DS_CONFIRM_GLYPH_GAP + ww, x, mid;
	SDL_Rect s = q;

	if (k < 0.0f) k = 0.0f;
	if (k < 1.0f) {
		/* Pressed in, and back, about its middle (a question's answer's press) */
		float sc = DS_CONFIRM_PRESS / 100.0f + (1.0f - DS_CONFIRM_PRESS / 100.0f) * k;

		s.w = (int)lroundf(q.w * sc);
		s.h = (int)lroundf(q.h * sc);
		s.x = q.x + (q.w - s.w) / 2;
		s.y = q.y + (q.h - s.h) / 2;
	}
	ui_round_rect(r, &s, DS_RADIUS_ROW, ui_col(fill ? thm->accent : thm->raised, 255));
	x = q.x + (q.w - total) / 2;
	mid = q.y + q.h / 2;
	if (b->kind == DS_ACT_RING) {
		const float rad = (m - DS_ACTION_RING_STROKE) / 2.0f;
		float turn = b->fill < 0.0f ? 0.0f : b->fill > 1.0f ? 1.0f : b->fill;

		ds_ring_fill(r, x + m / 2.0f, (float)mid, rad, DS_ACTION_RING_STROKE, 1.0f, ui_col(thm->track, 255));
		if (turn > 0.0f)
			ds_ring_fill(r, x + m / 2.0f, (float)mid, rad, DS_ACTION_RING_STROKE, turn,
			             ui_col(b->warn ? thm->warning : thm->accent_ink, 255));
	} else {
		ui_button(r, "A", x + m / 2, mid, m, UI_BUTTON_ON_ACCENT);
	}
	x += m + DS_CONFIRM_GLYPH_GAP;
	if (b->word) ui_text(r, f, word, x, ui_cap_y(f, mid), -1, ink);
	else ui_text_tabular(r, f, word, x, ui_cap_y(f, mid), -1, ink);
}

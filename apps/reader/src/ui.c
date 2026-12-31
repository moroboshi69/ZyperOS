/* SPDX-License-Identifier: MIT */
/* ui.c: the few parts every screen of the reader draws with, made from the
 * system's tokens: a lift under what is in focus, a screen's heading, A's
 * word, a menu panel and its rows. */
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "find.h"

zy_color ui_mix(zy_color a, zy_color b, float t)
{
	zy_color c = { (unsigned char)((float)a.r + ((float)b.r - (float)a.r) * t), (unsigned char)((float)a.g + ((float)b.g - (float)a.g) * t),
		(unsigned char)((float)a.b + ((float)b.b - (float)a.b) * t), 255 };

	return c;
}

zy_color ui_fade(zy_color c, float alpha)
{
	c.a = (unsigned char)(alpha <= 0 ? 0 : alpha >= 1 ? 255 : alpha * 255);
	return c;
}

/* What lifts the thing in focus off the ground: in the light theme a soft
 * shadow under it, in the dark one a light around it (DESIGN.md 7) */
void ui_lift(reader *a, int x, int y, int w, int h, int radius)
{
	const zy_theme *th = zy_theme_of(a->app);

	/* A row's lift is a third of a cover's (focus-small) */
	int small = h < 100, drop = small ? 5 : 14;

	for (int i = small ? 3 : 6; i >= 1; i--) {
		int grow = i * (small ? 3 : 5);

		if (th->dark)
			zy_fill_round(a->app, x - grow, y - grow, w + 2 * grow, h + 2 * grow, radius + grow, ui_fade(th->text, 0.022f));
		else
			zy_fill_round(a->app, x - grow / 2, y - grow / 2 + drop, w + grow, h + grow, radius + grow / 2, ui_fade(th->ink, small ? 0.03f : 0.035f));
	}
}

void ui_heading(reader *a, const char *left, const char *right)
{
	const zy_theme *th = zy_theme_of(a->app);
	const zy_screen *sc = zy_screen_of(a->app);
	int w = 0;

	zy_text(a->app, ZY_TEXT_SUPPORT, ZY_MARGIN, 134, th->text_soft, left);
	if (right && right[0]) {
		zy_text_size(a->app, ZY_TEXT_SUPPORT, right, &w, NULL);
		zy_text(a->app, ZY_TEXT_SUPPORT, sc->units_w - ZY_MARGIN - w, 134, th->text_dim, right);
	}
}

/* A's glyph, lit, and what A does, at the right of the line whose middle is y */
void ui_action(reader *a, int y, const char *word)
{
	const zy_theme *th = zy_theme_of(a->app);
	const zy_screen *sc = zy_screen_of(a->app);
	int w = 0;

	zy_text_size(a->app, ZY_TEXT_SUPPORT, word, &w, NULL);
	zy_glyph(a->app, ZY_A, sc->units_w - ZY_MARGIN - w - 14 - 40, y - 20, 40, true);
	zy_text(a->app, ZY_TEXT_SUPPORT, sc->units_w - ZY_MARGIN - w, y - ZY_TYPE_SUPPORT * 2 / 5, th->text_soft, word);
}

/* Words in the screen's middle, the top of their first line at y. They are
 * wrapped where they are wider than the screen less its margins: a sentence
 * in German, a screen as narrow as it is high. Returns the height they
 * took, for what stands under them. */
int ui_centered(reader *a, zy_text_role role, int y, zy_color color, const char *words)
{
	return zy_text_box(a->app, role, ZY_MARGIN, y, zy_screen_of(a->app)->units_w - 2 * ZY_MARGIN, ZY_TEXT_CENTER, color, words);
}

/* A menu panel (DESIGN.md 11.3): the surface in its edge, its heading and
 * the rule under it */
void ui_panel(reader *a, int x, int y, int w, int h, const char *heading)
{
	const zy_theme *th = zy_theme_of(a->app);
	int tw = 0;

	ui_lift(a, x, y, w, h, ZY_RADIUS_PANEL);
	zy_fill_round(a->app, x, y, w, h, ZY_RADIUS_PANEL, th->edge);
	zy_fill_round(a->app, x + 3, y + 3, w - 6, h - 6, ZY_RADIUS_PANEL - 3, th->surface);
	zy_text_size(a->app, ZY_TEXT_LABEL, heading, &tw, NULL);
	zy_text(a->app, ZY_TEXT_LABEL, x + (w - tw) / 2, y + 30, th->text_soft, heading);
	zy_fill_round(a->app, x + 56, y + 108, w - 112, 2, 1, th->edge);
}

/* A panel's width: the system's, or as much of a narrow screen as leaves
 * its edge to be seen (a screen as wide as it is high is 768 units) */
int ui_panel_w(reader *a)
{
	const int most = zy_screen_of(a->app)->units_w - 48;

	return ZY_PANEL_W < most ? ZY_PANEL_W : most;
}

/* A row of a panel, 72 high: its label, its value at the right, the accent
 * under it in focus. Where the two do not fit side by side (a long word in
 * German, a narrow panel) the value has what it needs up to half the row
 * and the label the rest, and the one that is longer than its place slides
 * in focus and ends in dots out of it: the value is never over the label. */
void ui_row(reader *a, int x, int y, int w, const char *label, const char *value, bool focus)
{
	const zy_theme *th = zy_theme_of(a->app);
	zy_color ink = focus ? th->on_accent : th->text_soft;
	const int room = w - 52, gap = 24, ty = y + 36 - ZY_TYPE_MENU * 2 / 5;
	int lw = 0, vw = 0, lroom = room, vroom = 0;

	if (focus)
		zy_fill_round(a->app, x, y, w, 72, ZY_RADIUS_ROW, th->accent);
	zy_text_size(a->app, ZY_TEXT_MENU, label, &lw, NULL);
	if (value) {
		zy_text_size(a->app, ZY_TEXT_MENU, value, &vw, NULL);
		vroom = lw + gap + vw <= room ? vw : vw <= room / 2 ? vw : lw + gap <= room / 2 ? room - gap - lw : room / 2;
		lroom = room - gap - vroom;
	}
	zy_text_fit(a->app, ZY_TEXT_MENU, x + 26, ty, lroom, ink, label, focus ? ZY_FIT_SLIDE : ZY_FIT_ELLIPSIS);
	if (value)
		zy_text_fit(a->app, ZY_TEXT_MENU, x + w - 26 - (vw < vroom ? vw : vroom), ty, vroom, focus ? th->on_accent : th->text_dim, value,
		            focus ? ZY_FIT_SLIDE : ZY_FIT_ELLIPSIS);
}

/* The face a book's name under the shelf is written in: the system's
 * SemiBold at meta's size (DESIGN.md 4, game-title) */
zy_font *ui_name_face(reader *a)
{
	static zy_font *font;
	static zy_app *of;

	if (of != a->app) {
		font = zy_font_open(a->app, NULL, 37, ZY_FONT_BOLD);
		of = a->app;
	}
	return font;
}

/* Where the letter `at` of a UTF-8 text starts, in bytes */
static size_t letter_at(const char *text, size_t at)
{
	size_t i = 0;

	for (; text[i] && at; at--)
		for (i++; ((unsigned char)text[i] & 0xC0) == 0x80; i++)
			;
	return i;
}

/* `text` cut to the `lines` a place `w` wide has for it, with the sign that
 * more follows: at a word where it has words, at a letter where it has none
 * (a text in Chinese or Japanese has no spaces); from malloc, NULL with no
 * memory */
char *ui_fit_lines(reader *a, zy_text_role role, const char *text, int w, int lines)
{
	static const int line_of[ZY_TEXT_ROLES] = { ZY_LINE_TITLE, ZY_LINE_LABEL, ZY_LINE_MENU, ZY_LINE_META, ZY_LINE_SUPPORT, ZY_LINE_CHROME };
	const int room = lines * line_of[role];
	size_t n = strlen(text), fits = 0, over = 0, keep, word;
	char *out = malloc(n + 4);

	if (!out)
		return NULL;
	memcpy(out, text, n + 1);
	if (zy_text_box(a->app, role, 0, 0, w, ZY_TEXT_MEASURE, zy_theme_of(a->app)->text, out) <= room)
		return out;
	/* The most letters that fit with the sign after them, found by halves:
	 * `fits` letters do, `over` do not */
	for (size_t i = 0; i < n; i++)
		over += ((unsigned char)text[i] & 0xC0) != 0x80;
	while (over - fits > 1) {
		size_t mid = fits + (over - fits) / 2;

		keep = letter_at(text, mid);
		memcpy(out, text, keep);
		memcpy(out + keep, "\xE2\x80\xA6", 4);
		if (zy_text_box(a->app, role, 0, 0, w, ZY_TEXT_MEASURE, zy_theme_of(a->app)->text, out) <= room)
			fits = mid;
		else
			over = mid;
	}
	keep = letter_at(text, fits);
	/* Not in the middle of a word: back to the space before it, where one is near */
	for (word = keep; word > 0 && keep - word < 32 && text[word - 1] != ' ';)
		word--;
	if (text[keep] != ' ' && word > 0 && text[word - 1] == ' ') {
		while (word > 0 && text[word - 1] == ' ')
			word--;
		if (word > 0)
			keep = word;
	}
	while (keep > 0 && text[keep - 1] == ' ')
		keep--;
	memcpy(out, text, keep);
	memcpy(out + keep, "\xE2\x80\xA6", 4);
	return out;
}

/* A key and its word inside a panel, as the legend writes one at the
 * screen's foot: at *x, its middle at y; *x moves past it */
void ui_key_word(reader *a, int *x, int y, int button, const char *word)
{
	const zy_theme *th = zy_theme_of(a->app);

	*x += zy_glyph(a->app, button, *x, y - 16, 32, false) + 12;
	*x += zy_text(a->app, ZY_TEXT_CHROME, *x, y - ZY_TYPE_CHROME * 2 / 5, th->text_soft, word) + 32;
}

/* One line that slides where it is longer than its place (ZY_FIT_SLIDE).
 * A slide moves only as the screen is drawn again: the loop asks the SDK
 * after each frame whether one does (zy_sliding). */
void ui_slide(reader *a, zy_text_role role, int x, int y, int w, zy_color color, const char *text)
{
	zy_text_fit(a->app, role, x, y, w, color, text, ZY_FIT_SLIDE);
}

void ui_slide_face(reader *a, zy_font *face, float x, float y, float w, zy_color color, const char *text)
{
	(void)a;
	zy_font_fit(face, x, y, w, color, text, ZY_TO_END, ZY_FIT_SLIDE);
}

bool ui_no_job(reader *a, zy_button_id button)
{
	if (button != ZY_X && button != ZY_Y && button != ZY_START)
		return false;
	zy_sound(a->app, ZY_SOUND_DENY);
	return true;
}

void ui_words(reader *a, const char *key, const char *one, const char *two, char *out, size_t room)
{
	const char *t = T(key);
	size_t w = 0;

	while (*t && w + 1 < room) {
		const char *with = strncmp(t, "{1}", 3) == 0 ? one : strncmp(t, "{2}", 3) == 0 ? two : NULL;

		if (with) {
			size_t n = strlen(with);

			/* What does not fit is cut at a whole character */
			if (n > room - 1 - w)
				n = bk_utf8_whole(with, room - 1 - w);
			memcpy(out + w, with, n);
			w += n;
			t += 3;
		} else {
			out[w++] = *t++;
		}
	}
	out[w] = 0;
}

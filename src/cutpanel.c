/* SPDX-License-Identifier: GPL-3.0-only */
/* See cutpanel.h */
#include "cutpanel.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "canvas.h"
#include "ds/layout.h"
#include "home.h"
#include "i18n.h"
#include "nowplaying_screen.h"
#include "theme.h"
#include "ui.h"

#include "../diatom/src/tapelook.h"

static const int LINE_CY[2] = { 84, 130 };
#define ITEMS   44                       /* between two keys with words of their own */

TTF_Font *cut_head_font(void) { return ui_face_at(34, true); }
int cut_head_cy(void) { return DS_CUT_HEAD_MID; }

const char *cut_head(int step) { return T(step ? S_ALBUM_CUT_END : S_ALBUM_CUT_START); }

void cut_ready_words(cut_ready *c)
{
	const char *s = T(S_ALBUM_CUT_READY);

	memset(c, 0, sizeof *c);
	for (int i = 0; i < 3; i++) {
		const char *end = strstr(s, "%s");
		const int n = i < 2 && end ? (int)(end - s) : (int)strlen(s);

		snprintf(c->s[i], sizeof c->s[i], "%.*s", n, s);
		if (i == 2 || !end) break;
		s = end + 2;
	}
}

void cut_words(int step, int i, bool saves, char *out, size_t n)
{
	char save[96] = "";

	if (step < 2 && i == 0) { snprintf(out, n, "%s", T(S_ALBUM_CUT_MOVE)); return; }
	if (saves) snprintf(save, sizeof save, "\t[X] %s", T(S_ALBUM_CUT_SAVE));
	if (step == 0) snprintf(out, n, "[UP] %s\t[A] %s\t[B] %s", T(S_MP4_SET_START), T(S_ALBUM_CUT_WHOLE), T(S_KEYBOARD_CANCEL));
	else if (step == 1) snprintf(out, n, "[DOWN] %s\t[A] %s%s\t[B] %s", T(S_MP4_SET_END), T(S_ALBUM_CUT_PLAY), save, T(S_KEYBOARD_CANCEL));
	else if (i == 0) snprintf(out, n, "[A] %s%s\t[B] %s", T(S_ALBUM_CUT_PLAY), save, T(S_KEYHINT_CLOSE));
	else snprintf(out, n, "[UP] %s\t[DOWN] %s", T(S_ALBUM_CUT_NEW_START), T(S_ALBUM_CUT_NEW_END));
}

void cut_time(double sec, char *out, size_t n)
{
	const int t = sec > 0 ? (int)(sec * 100 + .01) : 0;

	snprintf(out, n, "%d:%02d.%02d", t / 6000, t / 100 % 60, t % 100);
}

/* A line from `x`, or with `r` NULL only how wide it is */
static int line(SDL_Renderer *r, TTF_Font *f, const char *s, int x, int cy, SDL_Color c)
{
	static const struct { const char *in, *key; } SIGN[] = { { "LEFT", "<" }, { "RIGHT", ">" }, { "UP", "^" }, { "DOWN", "v" } };
	char piece[96];
	int kind, was = 0;
	const int x0 = x;

	while ((kind = deck_piece(&s, piece, sizeof piece))) {
		const char *key = piece;

		if (kind == 3) { x += ITEMS; was = 0; continue; }
		if (was) x += kind == 2 && was == 2 ? DS_GRID : 12;
		if (kind == 2) {
			for (size_t i = 0; i < SDL_arraysize(SIGN); i++)
				if (!strcmp(piece, SIGN[i].in)) key = SIGN[i].key;
			if (r) ui_button(r, key, x + ui_button_width(key, DS_HINT_GLYPH) / 2, cy, DS_HINT_GLYPH, UI_BUTTON_PLAIN);
			x += ui_button_width(key, DS_HINT_GLYPH);
		} else {
			if (r) ui_text(r, f, piece, x, ui_cap_y(f, cy), -1, c);
			x += ui_text_width(f, piece);
		}
		was = kind;
	}
	return x - x0;
}

void cut_panel_ground(SDL_Renderer *r, int step, bool saves, int y)
{
	char said[256];

	ui_round_rect(r, &(SDL_Rect){ 0, y, ZYPEROS_SCREEN_W, DS_CUT_H }, 0, ui_col(theme()->surface, (Uint8)(255 * NP_VIDEO_BAND)));
	if (step < 2) ui_text(r, cut_head_font(), cut_head(step), DS_MARGIN, ui_cap_y(cut_head_font(), y + DS_CUT_HEAD_MID), -1, UI_TEXT);
	for (int i = 0; i < 2; i++) {
		int size = 28;

		cut_words(step, i, saves, said, sizeof said);
		/* A language whose words are longer has them a little smaller */
		while (size > 18 && line(NULL, ui_face_at(size, false), said, 0, 0, UI_TEXT) > ZYPEROS_SCREEN_W - 2 * DS_MARGIN) size -= 2;
		line(r, ui_face_at(size, false), said, DS_MARGIN, y + LINE_CY[i], UI_TEXT);
	}
}

void cut_panel_draw(SDL_Renderer *r, const clip_cut *c, double at, bool saves, float up)
{
	TTF_Font *f = cut_head_font();
	const int step = cut_step(c), y = -(int)lroundf((1 - up) * DS_CUT_H), cy = ui_cap_y(f, y + DS_CUT_HEAD_MID);
	char when[24];
	cut_ready w;
	int x = DS_MARGIN;

	if (up <= 0) return;
	cut_panel_ground(r, step, saves, y);
	if (up < 1) return;
	cut_time(at, when, sizeof when);
	ui_text_tabular(r, f, when, ZYPEROS_SCREEN_W - DS_MARGIN, cy, 1, UI_TEXT);
	if (step < 2) return;
	cut_ready_words(&w);
	for (int i = 0; i < 3; i++) {
		if (w.s[i][0]) ui_text(r, f, w.s[i], x, cy, -1, UI_TEXT);
		x += ui_text_width(f, w.s[i]);
		if (i == 2) break;
		cut_time(i ? c->to : c->from, when, sizeof when);
		ui_text_tabular(r, f, when, x, cy, -1, UI_TEXT);
		x += ui_text_tabular_width(f, when);
	}
}

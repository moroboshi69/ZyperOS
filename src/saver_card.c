/* SPDX-License-Identifier: GPL-3.0-only */
/* The card at a screensaver's foot. See src/saver_card.h. */
#include "saver_card.h"

#include "app.h"
#include "cartlabel.h"
#include "clock_saver.h"
#include "ds/focus.h"
#include "home.h"
#include "platform.h"
#include "ui.h"
#include "zyper.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define GAP 12               /* between two of its lines */

bool saver_card_blinks(unsigned now)
{
	return now % 4300u < 130;
}

/* The console's picture for the game's box: the whole pixels of the panel each
 * of its own takes for it to be as near `ART_MOST` high as they come, 0 for a
 * system with none */
#define ART_MOST 168

static int art_of(SDL_Renderer *r, saver_card *c, const char *tag)
{
	int m;

	if (strcmp(c->art_tag, tag)) {
		const char *key = home_art_key(tag);
		char path[LIB_PATH * 2];

		if (c->art) SDL_DestroyTexture(c->art);
		c->art = NULL;
		snprintf(c->art_tag, sizeof c->art_tag, "%s", tag);
		if (key && key[0]) {
			snprintf(path, sizeof path, "%s/system-icons/%s-still.png", P_ROOT, key);
			c->art = load_image(r, path, &c->art_w, &c->art_h, NULL);
		}
		if (c->art) SDL_SetTextureScaleMode(c->art, SDL_ScaleModeNearest);
	}
	if (!c->art || c->art_h < 1) return 0;
	m = (int)lroundf(ART_MOST * ds_focus_k() / (float)c->art_h);
	return m < 1 ? 1 : m;
}

/* Zyper looks over the game's box (DESIGN.md 11.37): he stands behind it, on its own cells, his head up,
 * and only the HEAD_ROWS of his head that are over its top show: his ears, his eyes and his nose.
 * (x, box_top) is where his picture's left edge and the box's top are. */
#define HEAD_ROWS 11
#define HEAD_COLS 27   /* his picture's cells before his head begins: his tail's tip stays behind the box */
#define HEAD_FIRST 14   /* ...and the rows of it over his head's top, his head up */

static void head_draw(SDL_Renderer *r, saver_card *c, float x, float box_top, float u, unsigned now)
{
	uint8_t cells[ZY_BODY_ROWS][ZY_BODY_COLS];
	uint32_t px[ZY_BODY_ROWS * ZY_BODY_COLS];
	const zy_body_pose pose = { .squash = 1, .pitch = .8f, .shut = saver_card_blinks(now) };
	/* To the box's top and no row short of it: the box is drawn after him, over what is under its top */
	const SDL_Rect over = { (int)(x + (float)HEAD_COLS * u), 0, ZYPEROS_SCREEN_W, (int)box_top + ((float)(int)box_top < box_top) };

	if (!c->head) {
		c->head = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, ZY_BODY_COLS, ZY_BODY_ROWS);
		if (!c->head) return;
		SDL_SetTextureScaleMode(c->head, SDL_ScaleModeNearest);
		SDL_SetTextureBlendMode(c->head, SDL_BLENDMODE_BLEND);
	}
	zy_body(&pose, now, cells);
	zy_outline(&cells[0][0], ZY_BODY_COLS, ZY_BODY_ROWS, ZY_BODY_COLS);
	for (int i = 0; i < ZY_BODY_ROWS * ZY_BODY_COLS; i++) {
		const uint8_t of = cells[i / ZY_BODY_COLS][i % ZY_BODY_COLS];

		px[i] = of ? 0xFF000000u | zy_rgb[of] : 0;
	}
	SDL_UpdateTexture(c->head, NULL, px, ZY_BODY_COLS * (int)sizeof *px);
	SDL_RenderSetClipRect(r, &over);
	SDL_RenderCopyF(r, c->head, NULL, &(SDL_FRect){ x, box_top - (float)(HEAD_FIRST + HEAD_ROWS) * u, (float)ZY_BODY_COLS * u, (float)ZY_BODY_ROWS * u });
	SDL_RenderSetClipRect(r, NULL);
}

/* Everything's place, worked out from the words: the cover's keeping clear
 * and the drawing are the same sums */
typedef struct {
	float     u;              /* a cell */
	float     x, y;           /* the box's corner */
	int       w, h, tile;     /* its cells, and those the console stands on */
	bool      console, head;
	bool      small;          /* its name in the smaller face, `names` lines of `name` */
	float     head_x;
	SDL_FRect stand;          /* the console */
	int       names;
	char      over[512], name[2][LB_LINE], under[256];
	SDL_Rect  q;
} card_at;

static const char *said(const char *s)
{
	return s ? s : "";
}

static card_at place(SDL_Renderer *r, saver_card *c, const saver_card_words *w)
{
	card_at at = { .u = pixelbox_cell() };
	const float u = at.u;
	/* In cells: from the screen's edge, and round the words */
	const int edge = pixelbox_cells(48), pad = pixelbox_cells(26), padv = pixelbox_cells(18);
	const int line_m = ui_font_line(UI_F_META), line_l = ui_font_line(UI_F_LABEL);
	TTF_Font *fl = ui_font(UI_F_LABEL), *fm = ui_font(UI_F_META), *ft = ui_face_at(34, true);
	/* A screen of ZyperOS's own is of "ZyperOS" in both */
	const char *sys = strcmp(said(w->sys), said(w->name)) ? said(w->sys) : "", *when = said(w->when);
	SDL_FPoint art = { 0, 0 };
	int maxw, wide, high;

	/* A name of one line has the console as large as leaves it the room, down
	 * to a pixel for a pixel */
	for (int m = art_of(r, c, said(w->tag));; m--) {
		at.console = m > 0;
		art = (SDL_FPoint){ (float)(c->art_w * m) / ds_focus_k(), (float)(c->art_h * m) / ds_focus_k() };
		at.tile = at.console ? pixelbox_cells(art.x) + 2 : 0;
		maxw = ZYPEROS_SCREEN_W - (int)((float)(2 * edge + 2 * pad + at.tile) * u);
		at.small = ui_text_width(fl, said(w->name)) > maxw;
		if (!w->one_line || !at.small || m <= 1) break;
	}
	snprintf(at.over, sizeof at.over, "%s%s%s", sys, sys[0] && when[0] ? " \xc2\xb7 " : "", when);
	if (sys[0] && when[0] && ui_text_width(fm, at.over) > maxw) {
		ui_fit_text(fm, sys, at.over, sizeof at.over, maxw);
		ui_fit_text(fm, when, at.under, sizeof at.under, maxw);
	} else {
		char all[sizeof at.over];

		snprintf(all, sizeof all, "%s", at.over);
		ui_fit_text(fm, all, at.over, sizeof at.over, maxw);
	}
	/* A long name goes on two lines of the game's own title, or on one of it,
	 * cut where even that is too long */
	at.names = 1;
	if (at.small && w->one_line) ui_fit_text(ft, w->name, at.name[0], sizeof at.name[0], maxw);
	else if (at.small) at.names = ui_balance_lines(ft, w->name, maxw, 2, at.name);
	wide = at.small ? 0 : ui_text_width(fl, said(w->name));
	for (int i = 0; at.small && i < at.names; i++) wide = SDL_max(wide, ui_text_width(ft, at.name[i]));
	if (at.over[0]) wide = SDL_max(wide, ui_text_width(fm, at.over));
	if (at.under[0]) wide = SDL_max(wide, ui_text_width(fm, at.under));
	high = (at.over[0] ? line_m + GAP : 0) + (at.small ? at.names * DS_LINE_META : line_l) + (at.under[0] ? GAP + line_m : 0);
	at.w = pixelbox_cells((float)wide) + 2 * pad + at.tile;
	at.h = 2 * padv + pixelbox_cells((float)high);
	at.x = (float)edge * u;
	at.y = floorf((float)ZYPEROS_SCREEN_H / u - (float)(edge + at.h)) * u;
	/* It stands on the box's foot, its head over the top of it where it is
	 * the taller */
	at.stand = (SDL_FRect){ at.x + 2 * u, at.y + (float)(at.h - 3) * u - art.y, art.x, art.y };
	at.q = (SDL_Rect){ (int)at.x, (int)(at.console && at.stand.y < at.y ? at.stand.y : at.y), (int)((float)(at.w + 1) * u) + 1, 0 };
	at.q.h = (int)(at.y + (float)(at.h + 1) * u) + 1 - at.q.y;
	/* Zyper's head is over the box's right end, where the box is wide enough to keep him clear of the
	 * console; a cover keeps clear of him as it does of the box */
	at.head_x = at.x + (float)(at.w - ZY_BODY_COLS - 1) * u;
	at.head = at.head_x + (float)HEAD_COLS * u >= at.stand.x + at.stand.w + 2 * u;
	if (at.head && at.y - (float)HEAD_ROWS * u < (float)at.q.y) {
		at.q.h += at.q.y - (int)(at.y - (float)HEAD_ROWS * u);
		at.q.y = (int)(at.y - (float)HEAD_ROWS * u);
	}
	return at;
}

SDL_Rect saver_card_place(SDL_Renderer *r, saver_card *c, const saver_card_words *w)
{
	return place(r, c, w).q;
}

/* All that is drawn after this is `by` units lower, in whole pixels of the
 * panel, so a box, its words and its console go as one picture and each keeps
 * its own pixels */
static SDL_Rect slide(SDL_Renderer *r, float by)
{
	SDL_Rect was, view;
	float sx, sy;

	SDL_RenderGetScale(r, &sx, &sy);
	SDL_RenderSetScale(r, 1, 1);
	SDL_RenderGetViewport(r, &was);
	view = was;
	view.y += (int)lroundf(by * sy);
	SDL_RenderSetViewport(r, &view);
	SDL_RenderSetScale(r, sx, sy);
	return was;
}

void saver_slide_end(SDL_Renderer *r, const SDL_Rect *was)
{
	float sx, sy;

	SDL_RenderGetScale(r, &sx, &sy);
	SDL_RenderSetScale(r, 1, 1);
	SDL_RenderSetViewport(r, was);
	SDL_RenderSetScale(r, sx, sy);
}

int saver_top_cells(void)
{
	/* The keys' two lines, and the time as tall as that */
	const int keys = 2 * pixelbox_cells(18) + pixelbox_cells(DS_HINT_GLYPH + DS_LINE_META);

	return SDL_max(keys, pixelbox_time_h());
}

SDL_Rect saver_time_place(void)
{
	const float u = pixelbox_cell(), at = (float)pixelbox_cells(48) * u;
	struct tm tm;

	if (!clock_saver_time(&tm)) return (SDL_Rect){ 0 };
	return (SDL_Rect){ (int)at, (int)at, (int)((float)(pixelbox_time_w(&tm, g_clock24, pixelbox_cells(26)) + 1) * u) + 1,
	                   (int)((float)(saver_top_cells() + 1) * u) + 1 };
}

SDL_Rect saver_top_slide(SDL_Renderer *r, float in)
{
	return slide(r, (in - 1) * (float)(pixelbox_cells(48) + saver_top_cells() + 2) * pixelbox_cell());
}

static void time_draw(SDL_Renderer *r, saver_card *c, float in)
{
	const float at = (float)pixelbox_cells(48) * pixelbox_cell();
	struct tm tm;
	SDL_Rect was;

	if (!clock_saver_time(&tm)) return;
	was = saver_top_slide(r, in);
	pixelbox_time(r, &c->time_box, at, at, saver_top_cells(), pixelbox_cells(26), &tm, g_clock24);
	saver_slide_end(r, &was);
}

void saver_card_draw(SDL_Renderer *r, saver_card *c, const saver_card_words *w, float in, unsigned now)
{
	const SDL_Color text = UI_TEXT, dim = UI_TEXT_DIM;
	TTF_Font *fl = ui_font(UI_F_LABEL), *fm = ui_font(UI_F_META), *ft = ui_face_at(34, true);
	card_at at;
	SDL_Rect was;
	int x, y;

	if (in <= 0) return;
	time_draw(r, c, in);
	at = place(r, c, w);
	was = slide(r, (1 - in) * (float)(ZYPEROS_SCREEN_H - at.q.y + 1));
	x = (int)(at.x + (float)(at.tile + pixelbox_cells(26)) * at.u);
	y = (int)(at.y + (float)pixelbox_cells(18) * at.u);
	if (at.head) head_draw(r, c, at.head_x, at.y, at.u, now);
	pixelbox_draw(r, &c->box, at.x, at.y, at.w, at.h, at.tile, at.console ? ui_sys_mark(w->accent) : 0, 255);
	if (at.console) SDL_RenderCopyF(r, c->art, NULL, &at.stand);
	/* The system in the quiet line over the name, as a notice says its
	 * heading over its body */
	if (at.over[0]) {
		ui_text(r, fm, at.over, x, ui_line_y(UI_F_META, y), -1, dim);
		y += ui_font_line(UI_F_META) + GAP;
	}
	if (!at.small) ui_text(r, fl, said(w->name), x, ui_line_y(UI_F_LABEL, y), -1, text);
	for (int i = 0; at.small && i < at.names; i++)
		ui_text(r, ft, at.name[i], x, ui_cap_y(ft, y + i * DS_LINE_META + DS_LINE_META / 2), -1, text);
	y += (at.small ? at.names * DS_LINE_META : ui_font_line(UI_F_LABEL)) + GAP;
	if (at.under[0]) ui_text(r, fm, at.under, x, ui_line_y(UI_F_META, y), -1, dim);
	saver_slide_end(r, &was);
}

void saver_card_free(saver_card *c)
{
	if (c->art) SDL_DestroyTexture(c->art);
	if (c->head) SDL_DestroyTexture(c->head);
	pixelbox_free(&c->box);
	pixelbox_free(&c->time_box);
	memset(c, 0, sizeof *c);
}

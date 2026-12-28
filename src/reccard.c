/* SPDX-License-Identifier: GPL-3.0-only */
/* See reccard.h. */
#include "reccard.h"

#include "border_pic.h"
#include "capshare.h"
#include "ds/layout.h"
#include "i18n.h"
#include "linebreak.h"
#include "look.h"
#include "offpanel.h"
#include "platform.h"
#include "ui.h"
#include "zyperdraw.h"

#include <stdio.h>
#include <unistd.h>

#define SAYS  2     /* sentences, each from a line of its own */
#define LINES 2     /* of one of them */
#define W (DS_REC_CARD_TEXT + 2 * DS_REC_CARD_EDGE)

typedef struct {
	char line[SAYS * LINES][LB_LINE];
	int  n, h;
	bool zyper;
} card;

static int wide(void *f, const char *s) { return ui_text_width(f, s); }

static card made(const str_id *why, int says)
{
	card c = { .zyper = !look_zyper_off() };

	for (int i = 0; i < says; i++)
		c.n += lb_balance(T(why[i]), DS_REC_CARD_TEXT, LINES, wide, ui_font(UI_F_META), c.line + c.n);
	c.h = 2 * DS_REC_CARD_EDGE + c.n * DS_REC_CARD_LINE;
	if (c.zyper) c.h += DS_REC_CARD_ZYPER + 2 * DS_REC_CARD_GAP + DS_LINE_TITLE;
	return c;
}

static void middle(SDL_Renderer *r, TTF_Font *f, const char *s, int y, SDL_Color col)
{
	ui_text(r, f, s, W / 2, ui_cap_y(f, y), 0, col);
}

static void draw(SDL_Renderer *r, void *ctx)
{
	const ds_theme *t = &DS_THEME[DS_DARK];
	const card *c = ctx;
	int y = DS_REC_CARD_EDGE;

	if (c->zyper) {
		draw_zyper(r, W / 2.0f, y + DS_REC_CARD_ZYPER / 2.0f, DS_REC_CARD_ZYPER, ZYPER_TILT_DEG, 1.0f, 0.0f, 255);
		y += DS_REC_CARD_ZYPER + DS_REC_CARD_GAP;
		middle(r, ui_font(UI_F_TITLE), T(S_HOTKEYS_REC_CARD_HEAD), y + DS_LINE_TITLE / 2, ui_col(t->text, 255));
		y += DS_LINE_TITLE + DS_REC_CARD_GAP;
	}
	for (int i = 0; i < c->n; i++)
		middle(r, ui_font(UI_F_META), c->line[i], y + i * DS_REC_CARD_LINE + DS_REC_CARD_LINE / 2, ui_col(t->text_soft, 255));
}

SDL_Surface *reccard_draw(SDL_Renderer *r)
{
	const str_id why[] = { S_HOTKEYS_REC_CARD };
	card c = made(why, 1);

	return offpanel(r, W, c.h, DS_THEME[DS_DARK].ink, draw, &c);
}

/* Whole or not at all, at `to` */
static bool written(SDL_Surface *s, const char *to)
{
	char part[256];
	bool ok;

	snprintf(part, sizeof part, "%s.part", to);
	ok = s && border_write_dtov(s, part) && rename(part, to) == 0;
	if (s) SDL_FreeSurface(s);
	return ok;
}

SDL_Surface *reccard_port_draw(SDL_Renderer *r)
{
	const str_id why[SAYS] = { S_SCREENSHARE_CARD_PORT, S_SCREENSHARE_CARD_PORT_BACK };
	card c = made(why, SAYS);

	return offpanel(r, W, c.h, DS_THEME[DS_DARK].ink, draw, &c);
}

void reccard_port_ready(SDL_Renderer *r)
{
	if (!written(reccard_port_draw(r), plat_flag(CAP_CARD_PORT)))
		fprintf(stderr, "share: no card for a port that cannot be shown: a plain one\n");
}

void reccard_ready(SDL_Renderer *r)
{
	static int had = -1;
	const int now = (int)i18n_lang() * 2 + look_zyper_off();
	const char *to = plat_flag(CAP_CARD);

	if (had == now && access(to, F_OK) == 0) return;
	if (written(reccard_draw(r), to)) had = now;
	else fprintf(stderr, "record: no card for a private screen: the video has a plain one\n");
}

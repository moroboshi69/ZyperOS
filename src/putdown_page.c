/* SPDX-License-Identifier: GPL-3.0-only */
/* See putdown_page.h. */
#include "putdown_page.h"

#include "design.h"
#include "dmodepreview.h"
#include "ds/preview.h"
#include "ds/tabs.h"
#include "hover_sweep.h"
#include "i18n.h"
#include "idle.h"
#include "linebreak.h"
#include "menu_panel.h"
#include "menu_pick.h"
#include "panel.h"
#include "platform.h"
#include "putdown.h"
#include "putdown_home.h"
#include "saver.h"
#include "saver_pick.h"
#include "sys_menu.h"
#include "theme.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

/* ---- the rows --------------------------------------------------------------- */

typedef enum { PP_SAVER, PP_SHOWS, PP_PLAY, PP_CABLE, PP_OFF, PP_NONE } pp_row;

#define PP_MAX    8
#define PP_LIST   10     /* the longest ladder, and a time an older card kept */
#define PP_NOTES  2      /* a note's lines: what the panel has room for on a 4:3 screen */

/* A game's and a menu's end: Never last, as Until a Press is */
static const int OFF_LADDER[] = { 30, 60, 120, 300, 600, 0 };
#define OFF_N ((int)(sizeof OFF_LADDER / sizeof OFF_LADDER[0]))

typedef struct { const char *lab[PP_LIST]; char buf[PP_LIST][48]; } pp_words;

static struct {
	app          *a;
	ds_tabs       tabs;
	int           sel;
	pp_row        id[PP_MAX];
	menu_choice   choice[PP_MAX];
	unsigned char sound[PP_MAX];
	int           n;
} g_pp;

static const char *tab_name(int i)
{
	return T(i == PUTDOWN_TAB_HOME ? S_PUTDOWN_HOME : i == PUTDOWN_TAB_CHARGER ? S_PUTDOWN_CHARGER : S_PUTDOWN_GAME);
}

static void after_label(int s, char *out, size_t n)
{
	if (s <= 0)      snprintf(out, n, "%s", T(S_MENU_OFF));
	else if (s < 60) snprintf(out, n, T(S_PUTDOWN_AFTER_SECS), s);
	else             snprintf(out, n, T(S_PUTDOWN_AFTER_MINS), s / 60);
}

/* A length of time; an older card's can be 1 min 30 s (1.1.2's 30 s and
 * 2 min), said to the second it is not: in seconds */
static void time_label(int s, char *out, size_t n)
{
	if (s >= 3600)       snprintf(out, n, "%s", T(S_PUTDOWN_HOUR));
	else if (s % 60)     snprintf(out, n, T(S_SYSMENU_AUTO_OFF_SECS), s);
	else                 snprintf(out, n, T(S_SYSMENU_AUTO_OFF_MINS), s / 60);
}

static void play_label(int s, char *out, size_t n)
{
	if (s == PUTDOWN_UNTIL_PRESS) snprintf(out, n, "%s", T(S_PUTDOWN_UNTIL_PRESS));
	else                          time_label(s, out, n);
}

static menu_choice choice_of(const pp_words *w, int n, int cur)
{
	return (menu_choice){ .n = (unsigned char)n, .cur = (unsigned char)cur, .labels = w->lab };
}

static void add(menu_row *rows, pp_row id, int label, menu_choice c)
{
	const int n = g_pp.n++;

	g_pp.id[n] = id;
	g_pp.choice[n] = c;
	g_pp.sound[n] = c.n == 2 || id == PP_SHOWS ? MENU_SND_RING : MENU_SND_ENDS;
	rows[n] = (menu_row){ T(label), c.labels[c.cur], true };
}

/* Screensaver's, in the page's words or in MENU's */
static menu_choice saver_choice(pp_words *w, void (*say)(int s, char *out, size_t n))
{
	int s = 0, n = 0, cur = 0, t;

	for (;;) {
		if (s == g_saver_s) cur = n;
		say(s, w->buf[n], sizeof w->buf[n]);
		w->lab[n] = w->buf[n];
		n++;
		if ((t = saver_step(s, 1)) == s || n >= PP_LIST) break;
		s = t;
	}
	return choice_of(w, n, cur);
}

static void add_saver(menu_row *rows)
{
	static pp_words w;

	add(rows, PP_SAVER, S_SYSMENU_SCREENSAVER, saver_choice(&w, after_label));
}

static void add_play(menu_row *rows)
{
	static pp_words w;
	/* From the lowest up, the time an older card has between two of them in
	 * its place: the steps Left and Right take from it */
	int s = putdown_play_step(1, -1), n = 0, cur = 0;

	for (;;) {
		const int next = putdown_play_step(s, 1);

		if (s == g_saver_play_s) cur = n;
		play_label(s, w.buf[n], sizeof w.buf[n]);
		w.lab[n] = w.buf[n];
		n++;
		if (s == PUTDOWN_UNTIL_PRESS || n >= PP_LIST) break;
		s = g_saver_play_s > s && (next == PUTDOWN_UNTIL_PRESS || g_saver_play_s < next) ? g_saver_play_s : next;
	}
	add(rows, PP_PLAY, S_PUTDOWN_PLAYS, choice_of(&w, n, cur));
}

static menu_choice off_choice(const app *a)
{
	static pp_words w;
	int cur = 0;

	for (int i = 0; i < OFF_N; i++) {
		if (OFF_LADDER[i] == a->auto_off) cur = i;
		sys_menu_auto_off_label(OFF_LADDER[i], w.buf[i], sizeof w.buf[i]);
		w.lab[i] = w.buf[i];
	}
	return choice_of(&w, OFF_N, cur);
}

static void add_off(menu_row *rows, const app *a) { add(rows, PP_OFF, S_PUTDOWN_OFF_AFTER, off_choice(a)); }

menu_choice putdown_menu_saver(void)
{
	static pp_words w;
	menu_choice c = saver_choice(&w, sys_menu_saver_label);

	c.own = true;
	return c;
}

menu_choice putdown_menu_off(const app *a)
{
	menu_choice c = off_choice(a);

	c.own = true;
	return c;
}

static void add_note(menu_row *rows, int max, const char *text)
{
	static char line[PP_NOTES][LB_LINE];
	const int k = ui_balance_lines(ui_font(UI_F_MENU), text, menu_std_width(g_pp.a), PP_NOTES, line);   /* as the panel draws a body row */

	if (g_pp.n + 1 + k > max || g_pp.n + 1 + k > PP_MAX) return;
	g_pp.id[g_pp.n] = PP_NONE;
	g_pp.choice[g_pp.n] = (menu_choice){ 0 };
	rows[g_pp.n++] = MENU_RULE;
	for (int i = 0; i < k; i++) {
		g_pp.id[g_pp.n] = PP_NONE;
		g_pp.choice[g_pp.n] = (menu_choice){ 0 };
		rows[g_pp.n++] = MENU_BODY(line[i]);
	}
	if (k > 1) ui_fit_drawn(text);     /* drawn in lines, so said whole to the host's check */
}

static bool g_shot_needs_off;     /* a shot as such a handheld */

/* How it ends on the cable: a handheld whose charger cannot end a charge
 * while it is on turns off once it is full (DESIGN.md 11.25) */
static int charger_note(void)
{
	const bool full = plat_charge_needs_off() || g_shot_needs_off;

	if (g_saver_s > 0 && (g_saver_cable || g_saver_play_s == PUTDOWN_UNTIL_PRESS))
		return full ? S_PUTDOWN_CHARGER_FULL_NOTE : S_PUTDOWN_CHARGER_PRESS_NOTE;
	return full ? S_PUTDOWN_CHARGER_DARK_NOTE : S_PUTDOWN_CHARGER_NOTE;
}

static int build(void *ctx, menu_row *rows, int max, const char **heading)
{
	const app *a = g_pp.a;
	menu_choice c;

	(void)ctx;
	g_pp.n = 0;
	*heading = tab_name(g_pp.tabs.at);
	switch (g_pp.tabs.at) {
	case PUTDOWN_TAB_HOME:
		add_saver(rows);
		if (g_saver_s > 0) {
			c = saver_shows_choice();
			c.title = T(S_SYSMENU_SAVER_SHOWS);
			add(rows, PP_SHOWS, S_PUTDOWN_SHOWS, c);
			add_play(rows);
		} else {
			add_off(rows, a);
		}
		break;
	case PUTDOWN_TAB_CHARGER: {
		static const char *lab[2];

		lab[0] = T(S_PUTDOWN_SAME_TIME);
		lab[1] = T(S_PUTDOWN_UNTIL_PRESS);
		add(rows, PP_CABLE, S_PUTDOWN_PLAYS, (menu_choice){ .n = 2, .cur = g_saver_cable, .labels = lab });
		if (g_saver_s <= 0) {
			/* No screensaver to play: nothing to choose */
			rows[0].value = "";
			rows[0].live = false;
			g_pp.choice[0] = (menu_choice){ 0 };
		}
		/* Neither ends it: the home stays lit, and the picture says so */
		if (g_saver_s > 0 || a->auto_off > 0)
			add_note(rows, max, T(charger_note()));
		break;
	}
	default:
		add_off(rows, a);
		add_note(rows, max, T(a->auto_off > 0 ? S_PUTDOWN_GAME_NOTE : S_PUTDOWN_GAME_NEVER_NOTE));
		break;
	}
	return g_pp.n;
}

bool putdown_off_step(app *a, int d)
{
	int at = 0;

	for (int i = 0; i < OFF_N; i++)
		if (OFF_LADDER[i] == a->auto_off) at = i;
	at += d;
	if (at < 0 || at >= OFF_N) return false;
	a->auto_off = OFF_LADDER[at];
	auto_off_save(a->auto_off);
	/* From now: a shorter time does not inherit a countdown already spent */
	a->idle.since_ms = plat_now_ms();
	return true;
}

bool putdown_saver_step(int d)
{
	const int was = g_saver_s;

	g_saver_s = saver_step(was, d);
	if (g_saver_s == was) return false;
	saver_save(g_saver_s);
	return true;
}

static menu_result on_key(app *a, void *ctx, in_button key, int sel)
{
	const int d = key == IN_RIGHT ? 1 : key == IN_LEFT ? -1 : 0;
	const pp_row id = sel >= 0 && sel < g_pp.n ? g_pp.id[sel] : PP_NONE;
	const int play = g_saver_play_s;

	(void)ctx;
	if (key == IN_L1 || key == IN_R1) {
		ds_tabs_turn(&g_pp.tabs, key == IN_R1 ? 1 : -1, anim_now());
		menu_cursor_to(0);
		moved_sound(a, key);
		redraw_now();
		return MENU_STAY;
	}
	if (id == PP_CABLE && g_saver_s > 0 && d) {
		g_saver_cable = !g_saver_cable;
		putdown_cable_save(g_saver_cable);
		return MENU_CHANGED;
	}
	if (!d) return MENU_STAY;
	switch (id) {
	case PP_SAVER:
		return putdown_saver_step(d) ? MENU_CHANGED : MENU_STAY;
	case PP_SHOWS:
		saver_shows_set((saver_shows)(((int)g_saver_shows + (d > 0 ? 1 : SAVER_SHOWS - 1)) % SAVER_SHOWS));
		return MENU_CHANGED;
	case PP_PLAY:
		g_saver_play_s = putdown_play_step(g_saver_play_s, d);
		if (g_saver_play_s == play) return MENU_STAY;
		putdown_play_save(g_saver_play_s);
		return MENU_CHANGED;
	case PP_OFF:
		return putdown_off_step(a, d) ? MENU_CHANGED : MENU_STAY;
	default:
		return MENU_STAY;
	}
}

static void at_row(app *a, void *ctx, int sel)
{
	(void)a; (void)ctx;
	g_pp.sel = sel;
}

/* ---- the line of pictures ---------------------------------------------------- */

typedef enum { PIC_HOME, PIC_SAVER, PIC_GAME, PIC_DARK, PIC_OFF } pp_pic;

typedef struct {
	pp_pic pic;
	bool   dim, line;       /* the light down; the line a game shows */
	char   cap[48];
} pp_step;

#define PIC_W      DS_PUTDOWN_PIC_W    /* a small screen, 4:3, and its caption under it */
#define PIC_H      (PIC_W * 3 / 4)
#define PIC_CAP    14
#define PIC_GAP    DS_PUTDOWN_PIC_GAP  /* the most between two, the dots in it */
#define PIC_FOOT   12       /* over the rows */
#define PIC_STEPS  4
#define DOT        8

static pp_step *put(pp_step *s, int *n, pp_pic pic)
{
	s = &s[(*n)++];
	*s = (pp_step){ .pic = pic };
	return s;
}

static void say(pp_step *s, int id) { snprintf(s->cap, sizeof s->cap, "%s", T(id)); }

/* What the tab's place does with nobody at it, as src/putdown.h has it */
static int steps_of(const app *a, int tab, pp_step *s)
{
	const bool cable = tab == PUTDOWN_TAB_CHARGER;
	const int play = cable && g_saver_cable ? PUTDOWN_UNTIL_PRESS : g_saver_play_s;
	pp_step *k;
	int n = 0;

	if (tab == PUTDOWN_TAB_GAME || g_saver_s <= 0) {
		const pp_pic pic = tab == PUTDOWN_TAB_GAME ? PIC_GAME : PIC_HOME;

		k = put(s, &n, pic);
		if (a->auto_off <= 0) {
			say(k, S_PUTDOWN_NEVER_OFF);
			return n;
		}
		sys_menu_auto_off_label(a->auto_off, k->cap, sizeof k->cap);
		k = put(s, &n, pic);
		k->line = pic == PIC_GAME;
		k->dim = !k->line;
		snprintf(k->cap, sizeof k->cap, T(k->line ? S_PUTDOWN_LAST_SECS : S_PUTDOWN_DIM_SECS), (int)((k->line ? IDLE_LINE_MS : PUTDOWN_DIM_MS) / 1000));
	} else {
		k = put(s, &n, PIC_HOME);
		sys_menu_auto_off_label(g_saver_s, k->cap, sizeof k->cap);
		k = put(s, &n, PIC_SAVER);
		if (play != PUTDOWN_UNTIL_PRESS) time_label(play, k->cap, sizeof k->cap);
		else if (cable) { say(k, S_PUTDOWN_UNTIL_PRESS); return n; }
		else snprintf(k->cap, sizeof k->cap, T(S_PUTDOWN_LEFT), SAVER_MIN_BATTERY);
		k = put(s, &n, PIC_SAVER);
		k->dim = true;
		snprintf(k->cap, sizeof k->cap, T(S_PUTDOWN_DIM_SECS), (int)(PUTDOWN_DIM_MS / 1000));
	}
	/* The power goes off on battery alone, and never at Never */
	k = put(s, &n, cable || a->auto_off <= 0 ? PIC_DARK : PIC_OFF);
	say(k, k->pic == PIC_DARK ? S_PUTDOWN_DARK : S_PUTDOWN_OFF);
	return n;
}

/* The power mark, nine cells a side */
static void power_mark(SDL_Renderer *r, const SDL_Rect *in)
{
	static const short MARK[9] = { 0x010, 0x054, 0x092, 0x111, 0x111, 0x101, 0x082, 0x044, 0x038 };
	const int c = in->h / 20, x = in->x + (in->w - 9 * c) / 2, y = in->y + (in->h - 9 * c) / 2;
	const ds_rgb k = theme_at(DS_DARK)->text_dim;

	SDL_SetRenderDrawColor(r, k.r, k.g, k.b, 255);
	for (int j = 0; j < 9; j++)
		for (int i = 0; i < 9; i++)
			if (MARK[j] >> (8 - i) & 1) SDL_RenderFillRect(r, &(SDL_Rect){ x + i * c, y + j * c, c, c });
}

static void picture(app *a, const pp_step *s, const SDL_Rect *q, bool on)
{
	SDL_Renderer *r = a->r;
	SDL_Rect in;

	if (on) {
		const int o = DS_FRAME * 2;

		ui_round_rect(r, &(SDL_Rect){ q->x - o, q->y - o, q->w + 2 * o, q->h + 2 * o }, DS_RADIUS_ROW + o, ui_col(theme()->accent_ink, 255));
	}
	if (s->pic == PIC_GAME) {
		dmode_preview_draw(a, NULL, 0, 0, 0, 4, 3, 0, q->x, q->y, q->w, q->h);
		in = (SDL_Rect){ q->x + DS_FRAME, q->y + DS_FRAME, q->w - 2 * DS_FRAME, q->h - 2 * DS_FRAME };
	} else if (s->pic == PIC_SAVER) {
		saver_pick_draw(r, (int)g_saver_shows, q);
		in = (SDL_Rect){ q->x + DS_FRAME, q->y + DS_FRAME, q->w - 2 * DS_FRAME, q->h - 2 * DS_FRAME };
	} else {
		in = ds_preview_screen_begin(r, q);
		if (s->pic == PIC_HOME) home_small_draw(a, &in);
		if (s->pic == PIC_OFF) power_mark(r, &in);
	}
	/* The toast's place, at the top (src/toastplace.h) */
	if (s->line) ui_round_rect(r, &(SDL_Rect){ in.x + in.w / 5, in.y + in.h / 16, in.w * 3 / 5, in.h / 7 }, 4, ui_col(theme()->surface, 255));
	if (s->dim) {
		SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
		SDL_SetRenderDrawColor(r, 0, 0, 0, 168);
		SDL_RenderFillRect(r, &in);
	}
	ds_preview_screen_end(r, q);
}

/* The picture the row under the cursor is about */
static int lit_of(pp_row id)
{
	return id == PP_SHOWS || id == PP_PLAY || id == PP_CABLE ? 1 : id == PP_NONE ? -1 : 0;
}

/* How wide the caption at `cx` may be, in the middle under its picture: up to
 * the words beside it, `step` away, and half the panel's padding at the ends */
static int cap_room(const SDL_Rect *q, int cx, int step, const int *w, int i, int n)
{
	const int l = i > 0 ? step - w[i - 1] / 2 - DS_GRID : cx - q->x + menu_pad() / 2;
	const int r = i + 1 < n ? step - w[i + 1] / 2 - DS_GRID : q->x + q->w + menu_pad() / 2 - cx;

	return 2 * (l < r ? l : r);
}

static void strip(app *a, const SDL_Rect *q)
{
	SDL_Renderer *r = a->r;
	TTF_Font *f = ui_font(UI_F_META);
	pp_step s[PIC_STEPS];
	const int n = steps_of(a, g_pp.tabs.at, s), lit = g_pp.sel >= 0 && g_pp.sel < g_pp.n ? lit_of(g_pp.id[g_pp.sel]) : -1;
	int gap = n > 1 ? (q->w - 4 - n * PIC_W) / (n - 1) : 0, x, said[PIC_STEPS];

	if (gap > PIC_GAP) gap = PIC_GAP;
	x = q->x + (q->w - n * PIC_W - (n - 1) * gap) / 2;
	for (int i = 0; i < n; i++) said[i] = ui_text_width(f, s[i].cap);
	for (int i = 0; i < n; i++, x += PIC_W + gap) {
		char cap[64];

		picture(a, &s[i], &(SDL_Rect){ x, q->y, PIC_W, PIC_H }, i == lit);
		ui_fit_text(f, s[i].cap, cap, sizeof cap, cap_room(q, x + PIC_W / 2, PIC_W + gap, said, i, n));
		ui_text(r, f, cap, x + PIC_W / 2, ui_line_y(UI_F_META, q->y + PIC_H + PIC_CAP), 0, i == lit ? UI_TEXT : UI_TEXT_SOFT);
		if (i + 1 < n) {
			const int dots = (gap - 12) / (2 * DOT) < 5 ? (gap - 12) / (2 * DOT) : 5, w = dots * 2 * DOT - DOT;
			const ds_rgb c = theme()->text_dim;

			SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
			for (int d = 0; d < dots; d++)
				SDL_RenderFillRect(r, &(SDL_Rect){ x + PIC_W + (gap - w) / 2 + d * 2 * DOT, q->y + (PIC_H - DOT) / 2, DOT, DOT });
		}
	}
}

/* ---- the page ---------------------------------------------------------------- */

static menu_style style_of(app *a, putdown_tab on)
{
	memset(&g_pp, 0, sizeof g_pp);
	g_pp.a = a;
	g_pp.tabs = (ds_tabs){ .at = (int)on, .from = (int)on, .count = PUTDOWN_TABS, .name = tab_name };
	return (menu_style){ .fixed_w = menu_std_width(a), .accent = MENU_ZYPEROS, .sound = g_pp.sound, .choices = g_pp.choice,
	                     .tabs = &g_pp.tabs, .at = at_row, .header = strip,
	                     .header_h = PIC_H + PIC_CAP + DS_LINE_META + PIC_FOOT + menu_pad() / 2 };
}

void putdown_page(app *a, putdown_tab on)
{
	const menu_style st = style_of(a, on);

	menu_run(a, &st, build, on_key, NULL);
	saver_pick_free();
}

const menu_choice *putdown_page_shot(app *a, putdown_tab tab, int sel, bool needs_off)
{
	const menu_style st = style_of(a, tab);
	menu_row rows[PP_MAX];
	const char *h;
	int n;

	g_shot_needs_off = needs_off;
	n = build(NULL, rows, PP_MAX, &h);
	g_pp.sel = sel >= 0 && sel < n ? sel : 0;
	menu_draw_styled(a, &st, h, rows, n, g_pp.sel);
	return g_pp.choice[g_pp.sel].n ? &g_pp.choice[g_pp.sel] : NULL;
}

static int sweep(app *a, void *ctx, menu_row *rows, int max, const menu_choice **choices)
{
	const char *h;

	(void)a; (void)ctx;
	*choices = g_pp.choice;
	return build(NULL, rows, max, &h);
}

void putdown_hover_sweep(app *a)
{
	style_of(a, PUTDOWN_TAB_HOME);
	hover_sweep_page(a, "putdown", sweep, NULL);
}

void putdown_rows_report(app *a)
{
	menu_row rows[PP_MAX];
	const char *h;

	style_of(a, PUTDOWN_TAB_HOME);
	for (int t = 0; t < PUTDOWN_TABS; t++) {
		g_pp.tabs.at = t;
		menu_rows_print("putdown", rows, build(NULL, rows, PP_MAX, &h), g_pp.sound, g_pp.choice);
	}
}

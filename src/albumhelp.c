/* SPDX-License-Identifier: GPL-3.0-only */
/* See albumhelp.h */
#include "albumhelp.h"

#ifdef ZYPEROS_DESK
#include "device/desk.h"   /* desk_note_focus: tools/desk's `state` */
#endif

#include "album_state.h"
#include "aout_route.h"
#include "ds/focus.h"
#include "ds/layout.h"
#include "footline.h"
#include "home.h"
#include "i18n.h"
#include "linebreak.h"
#include "mp4_screen.h"
#include "mp4c.h"
#include "mpage.h"
#include "nowplaying_screen.h"
#include "panel.h"
#include "platform.h"
#include "sheetdoor.h"
#include "theme.h"
#include "tourdevice.h"
#include "ui.h"
#include "uisound.h"
#include "usbdrive_screen.h"
#include "zyperdraw.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* ---- what it says ------------------------------------------------------------------ */

typedef struct { str_id title, says; } part;
#define PARTS 5
typedef struct { str_id title; part part[PARTS]; } page;
#define PAGES 12

static const page PAGE[HELP_SECTIONS][PAGES] = {
	[HELP_ALBUM] = {
		{ S_HELP_T_BUTTONS, { { S_HELP_T_WHILE_BROWSING, S_HELP_WHILE_BROWSING }, { S_HELP_T_PICTURE_OPEN, S_HELP_PICTURE_OPEN }, { S_HELP_T_SHOW_ON, S_HELP_SHOW_ON } } },
		{ S_HELP_T_SHOTS_CLIPS, { { S_HELP_T_TAKE_A_SCREENSHOT, S_HELP_TAKE_A_SCREENSHOT }, { S_HELP_T_SAVE_REWIND, S_HELP_SAVE_REWIND }, { S_HELP_T_RECORD, S_HELP_RECORD }, { S_HELP_T_WATCH_A_CLIP, S_HELP_WATCH_A_CLIP }, { S_HELP_T_SAVED_CLIPS, S_HELP_SAVED_CLIPS } } },
		{ S_HELP_T_ADD_PHOTOS, { { S_HELP_T_YOUR_OWN_PHOTOS, S_HELP_YOUR_OWN_PHOTOS }, { S_HELP_T_IMMICH, S_HELP_IMMICH } } },
		{ S_HELP_T_SEARCH_AND_SORT, { { S_MP4_SEARCH, S_HELP_SEARCH }, { S_HELP_T_SORT, S_HELP_SORT }, { S_ALBUM_ONLY_GAME, S_HELP_ONLY_GAME }, { S_HELP_T_ICONS, S_HELP_ICONS } } },
		{ S_HELP_T_ZOOM_AND_SHORTCUTS, { { S_ALBUM_ZOOM, S_HELP_ZOOM }, { S_ALBUM_SHORTCUTS, S_HELP_SHORTCUTS } } },
		{ S_HELP_T_FAVORITES_SEVERAL, { { S_LIBRARY_FAVORITES, S_HELP_FAVORITES }, { S_ALBUM_SEVERAL, S_HELP_SELECT_SEVERAL } } },
		{ S_HELP_T_SHOW, { { S_HELP_T_SHOW, S_HELP_SHOW } } },
		{ S_SPEED_VHS, { { S_SPEED_VHS, S_HELP_VHS_EFFECT } } },
		{ S_ALBUM_PLAY_PICTURE, { { S_ALBUM_PLAY_PICTURE, S_HELP_PLAY_PICTURE } } },
		{ S_HELP_T_COVER, { { S_HELP_T_COVER, S_HELP_COVER } } },
		{ S_HELP_T_DELETE_AND_RESTORE, { { S_HELP_T_DELETE_AND_RESTORE, S_HELP_DELETE_AND_RESTORE } } },
		{ S_HELP_T_COPY, { { S_HELP_T_OVER_WI_FI, S_HELP_OVER_WI_FI }, { S_ALBUM_TO_PHONE, S_HELP_SEND_TO_PHONE } } },
	},
	[HELP_CLIPS] = {
		{ S_HELP_T_BUTTONS, { { S_HELP_T_CLIP_PLAYS, S_HELP_CLIP_PLAYS }, { S_HELP_T_SAVE_A_FRAME, S_HELP_SAVE_A_FRAME } } },
		{ S_HELP_T_ABOUT_CLIPS, { { S_HELP_T_SAVE_REWIND, S_HELP_SAVE_REWIND }, { S_HELP_T_RECORD, S_HELP_RECORD }, { S_HELP_T_SAVED_CLIPS, S_HELP_SAVED_CLIPS }, { S_HELP_T_CLIP_DAMAGED, S_HELP_CLIP_DAMAGED } } },
		{ S_HELP_T_SLOW_FRAMES, { { S_HELP_T_SLOW_MOTION, S_HELP_SLOW_MOTION }, { S_HELP_T_FRAMES, S_HELP_FRAMES } } },
		{ S_ALBUM_CLIP_HERE, { { S_ALBUM_CLIP_HERE, S_HELP_PLAY_FROM_HERE } } },
		{ S_ALBUM_LOOP_TRIM, { { S_ALBUM_LOOP_TRIM, S_HELP_LOOP_AND_TRIM }, { S_HELP_T_BUTTONS_FOR_MOVING, S_HELP_BUTTONS_FOR_MOVING } } },
		{ S_SPEED_VHS, { { S_SPEED_VHS, S_HELP_VHS_EFFECT } } },
		{ S_HELP_T_SAVE_AND_SHARE, { { S_ALBUM_SAVE_FRAME, S_HELP_SAVE_FRAME }, { S_HELP_T_RENAME, S_HELP_RENAME }, { S_ALBUM_EXPORT_CLIP, S_HELP_EXPORT_CLIP }, { S_HELP_T_COPY, S_HELP_OVER_WI_FI } } },
		{ S_HELP_T_SLEEP_LOCK, { { S_MP4_SLEEP, S_HELP_SLEEP_TIMER }, { S_HELP_T_LOCK, S_HELP_LOCK } } },
		{ S_HELP_T_DELETE_AND_RESTORE, { { S_HELP_T_DELETE_AND_RESTORE, S_HELP_DELETE_AND_RESTORE } } },
	},
};

/* The row, and what is told of it, in whichever section says that */
static const struct { str_id row, says; } ROW[] = {
	{ S_ALBUM_SHOW, S_HELP_SHOW }, { S_SYSMENU_MP4_MUSIC, S_HELP_SHOW }, { S_ALBUM_SHOW_EACH, S_HELP_SHOW }, { S_ALBUM_SHOW_ORDER, S_HELP_SHOW },
	{ S_ALBUM_SEVERAL, S_HELP_SELECT_SEVERAL }, { S_ALBUM_SELECT_ALL, S_HELP_SELECT_SEVERAL }, { S_ALBUM_UNSELECT_ALL, S_HELP_SELECT_SEVERAL },
	{ S_SYSMENU_SORT_BY, S_HELP_SORT }, { S_MP4_SEARCH, S_HELP_SEARCH }, { S_ALBUM_ONLY_GAME, S_HELP_ONLY_GAME },
	{ S_LIBRARY_FAVORITES, S_HELP_FAVORITES }, { S_ALBUM_FAV_ADD, S_HELP_FAVORITES }, { S_ALBUM_FAV_REMOVE, S_HELP_FAVORITES },
	{ S_ALBUM_DELETED, S_HELP_DELETE_AND_RESTORE }, { S_GAMEMENU_DELETE_YES, S_HELP_DELETE_AND_RESTORE },
	{ S_ALBUM_RESTORE, S_HELP_DELETE_AND_RESTORE }, { S_ALBUM_FOREVER, S_HELP_DELETE_AND_RESTORE },
	{ S_ALBUM_ZOOM, S_HELP_ZOOM }, { S_ALBUM_SHORTCUTS, S_HELP_SHORTCUTS }, { S_SPEED_VHS, S_HELP_VHS_EFFECT }, { S_IMMICH_SAVE, S_HELP_IMMICH },
	{ S_ALBUM_PLAY, S_HELP_PLAY_PICTURE }, { S_ALBUM_PLAY_PICTURE, S_HELP_PLAY_PICTURE }, { S_ALBUM_PLAY_LEFT, S_HELP_PLAY_PICTURE },
	{ S_ALBUM_PLAY_START, S_HELP_PLAY_PICTURE }, { S_MEDIA_USE, S_HELP_COVER }, { S_ALBUM_TO_PHONE, S_HELP_SEND_TO_PHONE },
	{ S_ALBUM_CLIP_HERE, S_HELP_PLAY_FROM_HERE }, { S_MP4_SPEED, S_HELP_SLOW_MOTION }, { S_ALBUM_LOOP_TRIM, S_HELP_LOOP_AND_TRIM },
	{ S_ALBUM_SAVE_OPTIONS, S_HELP_SAVE_FRAME }, { S_ALBUM_SAVE_FRAME, S_HELP_SAVE_FRAME }, { S_ALBUM_EXPORT_CLIP, S_HELP_EXPORT_CLIP },
	{ S_ALBUM_RENAME_CLIP, S_HELP_RENAME }, { S_MP4_SLEEP, S_HELP_SLEEP_TIMER }, { S_UPDATE_TRY_AGAIN, S_HELP_CLIP_DAMAGED },
};
/* ...and the Immich row, which is a name and no string */
#define IMMICH_ROW "Immich"

const char *help_name(help_section s) { return T(s == HELP_ALBUM ? S_ALBUM_HELP : S_ALBUM_CLIPS_HELP); }

/* No string of the table is number 0's (src/i18n_ids.h: About's) */
static int pages_of(help_section s)
{
	int n = 0;

	while (n < PAGES && PAGE[s][n].title) n++;
	return n;
}

static int parts_of(const page *p)
{
	int n = 0;

	while (n < PARTS && p->part[n].title) n++;
	return n;
}

static bool find_says(help_section s, str_id says, int *at, int *in)
{
	for (int i = 0; i < pages_of(s); i++)
		for (int k = 0; k < parts_of(&PAGE[s][i]); k++)
			if (PAGE[s][i].part[k].says == says) { *at = i; *in = k; return true; }
	return false;
}

static bool find(help_section s, const char *word, int *at, int *in)
{
	if (word && !strcmp(word, IMMICH_ROW)) return find_says(s, S_HELP_IMMICH, at, in);
	for (size_t r = 0; word && r < SDL_arraysize(ROW); r++)
		if (!strcmp(word, T(ROW[r].row)) && find_says(s, ROW[r].says, at, in)) return true;
	return false;
}

bool help_has(help_section s, const char *word)
{
	int i, k;

	return find(s, word, &i, &k);
}

/* ---- a page laid out ----------------------------------------------------------------- */

/* A line in sight is words, buttons and marks one after another; a line of the
 * page, which the focus stands on, is as many of those as it takes. */
typedef struct { const char *key, *s; int mark, x, w; } piece;
typedef struct { int y, first, n; } row;
/* The buttons that are lit together, and whether they stand for one another
 * ("L1/R1") or go down together ("MENU and L1") */
#define TOGETHER 4
typedef struct { const char *key[TOGETHER]; int n; bool either; } group;
typedef struct { int y, high, first, n, g, ng; bool head, step; } para;
#define PARAS  60
#define ROWS   200
#define PIECES 700
#define GROUPS 160
#define POOL   (24 * 1024)

static struct {
	help_section s;
	int page, lang, w;
	bool made;
	para para[PARAS];
	row row[ROWS];
	piece piece[PIECES];
	group group[GROUPS];
	char pool[POOL];
	int npara, n, np, ng, used;
	int high, at[PARTS];       /* all of it, and the first line of each part */
} L;

#define BODY      28
#define BODY_LINE 38
#define HEAD      29
#define HEAD_LINE 38
#define KEY       32
#define PAD       9        /* over and under a line, inside its focus */
#define HEAD_OVER 20
#define HEAD_UNDER 6
#define STEP_IN   34
#define KEYS_IN   128
#define GAP       20       /* from a line's bar to its words */
#define SIDE      44
/* The handheld's column, at the right edge, with the buttons' names under it */
#define DEV_SIDE  28
#define LIT_Y  (DS_HELP_DEV_TOP + DS_HELP_DEV_H + 48)

static const td_model *model(void) { return plat_profile()->model; }
static int page_right(void) { return ZYPEROS_SCREEN_W - (model() ? DEV_SIDE + DS_HELP_DEV_W + 28 : 64); }

static TTF_Font *body_font(void) { return ui_face_at(BODY, false); }
static TTF_Font *head_font(void) { return ui_face_at(HEAD, true); }

/* The button or the mark at `s`, "[L2]" or "[CLIP]", its bytes in *n; `*mark`
 * is the mark's kind and -1 for a button */
static const char *button(const char *s, int *n, int *mark)
{
	static const struct { const char *in, *key; int mark; } B[] = {
		{ "[A]", "A", -1 }, { "[B]", "B", -1 }, { "[X]", "X", -1 }, { "[Y]", "Y", -1 },
		{ "[L1]", "L1", -1 }, { "[R1]", "R1", -1 }, { "[L2]", "L2", -1 }, { "[R2]", "R2", -1 },
		{ "[START]", "START", -1 }, { "[SELECT]", "SELECT", -1 }, { "[MENU]", "MENU", -1 },
		{ "[LEFT]", "<", -1 }, { "[RIGHT]", ">", -1 }, { "[UP]", "^", -1 }, { "[DOWN]", "v", -1 },
		{ "[SHOT]", "", ALB_K_SHOT }, { "[CLIP]", "", ALB_K_CLIP }, { "[REC]", "", ALB_K_VIDEO }, { "[PHOTO]", "", ALB_K_PHOTO },
	};

	if (*s != '[') return NULL;
	for (size_t i = 0; i < SDL_arraysize(B); i++) {
		*n = (int)strlen(B[i].in);
		if (!strncmp(s, B[i].in, (size_t)*n)) { *mark = B[i].mark; return B[i].key; }
	}
	return NULL;
}

static unsigned td_of(const char *key)
{
	static const struct { const char *key; td_key k; } OF[] = {
		{ "A", TD_A }, { "B", TD_B }, { "X", TD_X }, { "Y", TD_Y }, { "L1", TD_L1 }, { "R1", TD_R1 }, { "L2", TD_L2 }, { "R2", TD_R2 },
		{ "START", TD_START }, { "SELECT", TD_SELECT }, { "MENU", TD_MENU },
	};

	for (size_t i = 0; i < SDL_arraysize(OF); i++)
		if (!strcmp(key, OF[i].key)) return 1u << OF[i].k;
	return 1u << TD_DPAD;
}

static int key_w(const char *key, int mark) { return mark >= 0 ? KEY + 4 : ui_button_width(key, KEY); }

static const char *keep(const char *s, int n)
{
	char *to = L.pool + L.used;

	if (n < 0 || L.used + n + 1 > POOL) return "";
	memcpy(to, s, (size_t)n);
	to[n] = 0;
	L.used += n + 1;
	return to;
}

/* What is drawn of the bytes [from, to) of a paragraph, whose buttons are one
 * character each (paragraph): put down from `x` on, or, with `x` under 0, measured */
typedef struct { char s[1200]; const char *key[1200]; int mark[1200]; int n; } text;

static int put(const text *t, int from, int to, TTF_Font *f, int x)
{
	int w = 0;

	while (to > from && t->s[to - 1] == ' ') to--;
	while (from < to) {
		piece p = { .mark = -1 };
		int end = from;

		if (t->key[from]) {
			p.key = t->key[from];
			p.mark = t->mark[from];
			p.w = key_w(p.key, p.mark);
			end = from + 3;
		} else {
			char some[sizeof t->s];

			while (end < to && !t->key[end]) end++;
			memcpy(some, t->s + from, (size_t)(end - from));
			some[end - from] = 0;
			p.w = ui_text_width(f, some);
			if (x >= 0) p.s = keep(some, end - from);
		}
		if (x >= 0 && L.np < PIECES) {
			p.x = x + w;
			L.piece[L.np++] = p;
		}
		w += p.w;
		from = end;
	}
	return w;
}

/* A line may end before byte i: after a space, or as Chinese and Japanese
 * break, for which a button is a letter of theirs; never at the / between two */
static bool breaks(const text *t, int i)
{
	if (t->s[i - 1] == ' ') return t->s[i] != ' ';
	if (((unsigned char)t->s[i] & 0xc0) == 0x80 || t->s[i] == '/' || t->s[i - 1] == '/') return false;
	return lb_breaks_at(t->s, (size_t)i);
}

static void begin_row(int y)
{
	if (L.n < ROWS) L.row[L.n++] = (row){ .y = y, .first = L.np };
}

/* The bytes of `s` from `x`, on as many rows as they take from `y` down; the
 * first may have been begun. Where the next row would be. */
static int words(const char *s, int n, TTF_Font *f, int x, int right, int y, int high, bool begun)
{
	static text t;
	int start = 0, last = 0, i;

	t.n = 0;
	for (i = 0; i < n && t.n < (int)sizeof t.s - 4;) {
		int k, mark = -1;
		const char *key = button(s + i, &k, &mark);

		t.key[t.n] = t.key[t.n + 1] = t.key[t.n + 2] = key;
		if (key) {
			t.mark[t.n] = mark;
			memcpy(t.s + t.n, "\xe4\xb8\x80", 3);
			t.n += 3;
			i += k;
		} else t.s[t.n++] = s[i++];
	}
	t.s[t.n] = 0;
	for (i = 1; i <= t.n; i++) {
		if (i < t.n && !breaks(&t, i)) continue;
		if (put(&t, start, i, f, -1) > right - x && last > start) {
			if (!begun) begin_row(y);
			begun = false;
			put(&t, start, last, f, x);
			y += high;
			start = last;
		}
		last = i;
	}
	if (!begun) begin_row(y);
	put(&t, start, t.n, f, x);
	return y + high;
}

/* The buttons a line starts with, before its first space; 0 for none */
static int keys_end(const char *s, int n)
{
	int i = 0, k, mark;

	while (i < n && button(s + i, &k, &mark)) {
		i += k;
		if (i < n && s[i] == '/') i++;
	}
	return i && i < n && s[i] == ' ' ? i : 0;
}

static bool is_step(const char *s) { return isdigit((unsigned char)s[0]) && s[1] == '.' && s[2] == ' '; }

static int line_end(const char *s) { return (int)strcspn(s, "\n"); }

/* The buttons a line of the page names, in its order: those with a / or a
 * single short word between them ("and") are one group */
#define WORD_MOST 9
static void groups(para *p, const char *s, int n)
{
	const char *const dpad = T(S_CONTROLS_KEY_DPAD);
	const int nd = (int)strlen(dpad);
	int since = -1;
	bool stops = false;

	p->g = L.ng;
	for (int i = 0; i < n;) {
		int k, mark;
		const char *key = button(s + i, &k, &mark);

		if (!key && i + nd <= n && !strncmp(s + i, dpad, (size_t)nd)) { key = "DPAD"; k = nd; mark = -1; stops = true; }
		if (!key || mark >= 0) {
			/* A word with the stop of a sentence or a comma ends a group */
			if ((unsigned char)s[i] < 128 ? strchr(".,:;()", s[i]) != NULL : !strncmp(s + i, "\xe3\x80\x81", 3) || !strncmp(s + i, "\xe3\x80\x82", 3) ||
			    !strncmp(s + i, "\xef\xbc\x8c", 3)) stops = true;
			i++;
			continue;
		}
		group *g = p->ng ? &L.group[p->g + p->ng - 1] : NULL;

		if (!g || stops || i - since > WORD_MOST || g->n == TOGETHER) {
			if (L.ng == GROUPS) return;
			g = &L.group[L.ng++];
			*g = (group){ .n = 0 };
			p->ng++;
		} else if (i - since == 1 && s[since] == '/') g->either = true;
		g->key[g->n++] = key;
		i += k;
		since = i;
		stops = false;
	}
}

static para *begin_para(int y, bool head, bool step)
{
	static para none;
	para *p = L.npara < PARAS ? &L.para[L.npara++] : &none;

	*p = (para){ .y = y, .first = L.n, .head = head, .step = step };
	return p;
}

static int end_para(para *p, int y)
{
	p->n = L.n - p->first;
	p->high = y - p->y;
	return y;
}

static void lay_out(help_section s, int at)
{
	const int wide = page_right() - SIDE - GAP - 18, n = parts_of(&PAGE[s][at]);
	const page *p = &PAGE[s][at];
	TTF_Font *const body = body_font(), *const head = head_font();
	int y = 0, col = KEYS_IN;

	if (L.made && L.s == s && L.page == at && L.lang == (int)i18n_lang() && L.w == wide) return;
	L.s = s, L.page = at, L.lang = (int)i18n_lang(), L.w = wide;
	L.made = true;
	L.npara = L.n = L.np = L.ng = L.used = 0;
	/* One column of buttons for the whole page */
	for (int k = 0; k < n; k++)
		for (const char *q = T(p->part[k].says); *q; q += line_end(q), q += *q == '\n') {
			const int e = keys_end(q, line_end(q));
			int w = 0;

			for (int i = 0, b = 1, mark; i < e; i += b) {
				const char *key = button(q + i, &b, &mark);

				w += key ? key_w(key, mark) : ui_text_width(body, "/");
				if (!key) b = 1;
			}
			if (w + 18 > col) col = w + 18;
		}
	for (int k = 0; k < n; k++) {
		if (n > 1) {
			para *t = begin_para(y, true, false);

			y = end_para(t, words(T(p->part[k].title), (int)strlen(T(p->part[k].title)), head, 0, wide, y + (k ? HEAD_OVER : HEAD_UNDER), HEAD_LINE, false) + HEAD_UNDER);
		}
		L.at[k] = L.npara;
		for (const char *q = T(p->part[k].says); *q;) {
			const int len = line_end(q), e = keys_end(q, len);
			para *t = begin_para(y, false, is_step(q));

			groups(t, q, len);
			y += PAD;
			if (t->step) {
				const char num[2] = { q[0], 0 };

				begin_row(y);
				if (L.np < PIECES) L.piece[L.np++] = (piece){ .s = keep(num, 1), .mark = -1, .w = ui_text_width(body, num) };
				y = words(q + 3, len - 3, body, STEP_IN, wide, y, BODY_LINE, true);
			} else if (e) {
				begin_row(y);
				for (int i = 0, x = 0, b = 1, mark = -1; i < e; i += b) {
					const char *key = button(q + i, &b, &mark);
					const int w = key ? key_w(key, mark) : ui_text_width(body, "/");

					if (!key) { b = 1; mark = -1; }
					if (L.np < PIECES) L.piece[L.np++] = (piece){ .key = key, .s = key ? NULL : "/", .mark = mark, .x = x, .w = w };
					x += w;
				}
				y = words(q + e + 1, len - e - 1, body, col, wide, y, BODY_LINE, true);
			} else y = words(q, len, body, 0, wide, y, BODY_LINE, false);
			y = end_para(t, y + PAD);
			q += len;
			q += *q == '\n';
		}
	}
	for (int i = 0; i < L.n; i++) L.row[i].n = (i + 1 < L.n ? L.row[i + 1].first : L.np) - L.row[i].first;
	L.high = y;
}

/* ---- the keys ----------------------------------------------------------------------------- */

#define TOP     100
#define FOOT    (ZYPEROS_SCREEN_H - (768 - DS_FOOT_Y))
#define IN_VIEW (FOOT - 44 - TOP)
#define BESIDE  70         /* of what comes next under the line in focus, at least */
#define FADE_OUT 90
#define FADE_IN  130

static float y_now(const help *h)
{
	const unsigned gone = anim_now() - h->y_at;

	if (!h->y_at || gone >= DS_MS_QUICK) return (float)h->to;
	return h->from + ((float)h->to - h->from) * ds_out((float)gone / DS_MS_QUICK);
}

/* The page as far up as its line in focus needs, a heading over it in sight too */
static void see(help *h)
{
	const para *p = &L.para[h->line];
	const int top = h->line && p[-1].head ? p[-1].y : p->y, foot = p->y + p->high + (h->line + 1 < L.npara ? BESIDE : 0);
	int to = h->to;

	h->most = L.high > IN_VIEW ? L.high - IN_VIEW : 0;
	if (foot > to + IN_VIEW) to = foot - IN_VIEW;
	if (top < to) to = top;
	if (to > h->most) to = h->most;
	if (to < 0) to = 0;
	if (to == h->to) return;
	h->from = y_now(h);
	h->to = to;
	h->y_at = anim_now() ? anim_now() : 1;
}

static void stand(help *h, int part)
{
	lay_out(h->s, h->page);
	h->to = 0;
	h->line = L.at[part];
	h->most = L.high > IN_VIEW ? L.high - IN_VIEW : 0;
	/* A part asked for stands at the top, where there is a page under it */
	if (part > 0) h->to = SDL_min(L.para[h->line - 1].y, h->most);
	h->y_at = 0;
	h->line_at = anim_now();
}

static void turn(help *h, int page, bool open)
{
	h->was.open = h->open;
	h->was.page = h->page;
	h->was.line = h->line;
	h->was.y = y_now(h);
	h->turn_at = anim_now() ? anim_now() : 1;
	h->page = page;
	h->open = open;
	if (open) stand(h, 0);
}

void help_open(help *h, help_section s, const char *word)
{
	int at = 0, in = 0;

	memset(h, 0, sizeof *h);
	h->s = s;
	h->open = find(s, word, &at, &in);
	h->listed = !h->open;
	h->page = at;
	if (h->open) stand(h, in);
	h->in_at = shot_path ? 0 : anim_now() ? anim_now() : 1;
}

bool help_keys(help *h, app *a)
{
	in_state *in = &a->in;
	const int n = pages_of(h->s);

	if (h->out_at) return false;
	if (in->pressed[IN_BACK] || in->pressed[IN_X] || in->pressed[IN_MENU]) {
		uisound_play(DS_SOUND_BACK);
		if (h->open && h->listed && in->pressed[IN_BACK]) { turn(h, h->page, false); return true; }
		h->out_at = anim_now() ? anim_now() : 1;
		return false;
	}
	if (!h->open) {
		if (in_repeat(in, IN_UP)) h->page = list_step_heard(a, IN_UP, n, h->page);
		if (in_repeat(in, IN_DOWN)) h->page = list_step_heard(a, IN_DOWN, n, h->page);
		if (in->pressed[IN_ACCEPT]) {
			uisound_play(DS_SOUND_ACCEPT);
			turn(h, h->page, true);
		}
		return true;
	}
	if (in->pressed[IN_L1] || in->pressed[IN_R1]) {
		uisound_play(DS_SOUND_MOVE);
		turn(h, (h->page + (in->pressed[IN_L1] ? n - 1 : 1)) % n, true);
		return true;
	}
	const int ud = (in_repeat(in, IN_DOWN) ? 1 : 0) - (in_repeat(in, IN_UP) ? 1 : 0);

	if (ud) {
		int to = h->line + ud;

		lay_out(h->s, h->page);
		while (to >= 0 && to < L.npara && L.para[to].head) to += ud;
		if (to < 0 || to >= L.npara) {
			if (in->pressed[IN_UP] || in->pressed[IN_DOWN]) uisound_play(DS_SOUND_EDGE);
		} else {
			uisound_play(DS_SOUND_MOVE);
			h->line = to;
			h->line_at = anim_now();
			see(h);
		}
	}
	return true;
}

bool help_gone(const help *h) { return h->out_at && anim_now() - h->out_at >= DS_MS_MOVE; }

/* ---- the handheld -------------------------------------------------------------------------- */

#define SHOWN_MS 1700      /* a group of a line's that has more than one */
#define PRESS_AT 500       /* a lit button goes down, once in each so long */

static struct {
	td_keep keep;
	td_view from, to;
	unsigned at;               /* when the turn from `from` began */
	float on[TD_KEYS], was[TD_KEYS];
	unsigned keys, keys_at;
	bool set;
} D;

void help_free(void)
{
	td_keep_free(&D.keep);
	memset(&D, 0, sizeof D);
}

/* The group of the line in focus that is lit now, and since when; NULL for none */
static const group *lit_now(const help *h, unsigned *since)
{
	const para *p;
	unsigned gone = anim_now() - h->line_at;

	if (!h->open || h->out_at) return NULL;
	lay_out(h->s, h->page);
	p = &L.para[h->line];
	if (!p->ng) return NULL;
	*since = gone % SHOWN_MS;
	return &L.group[p->g + (p->ng > 1 ? (int)(gone / SHOWN_MS) % p->ng : 0)];
}

static td_view view_now(unsigned now)
{
	const unsigned gone = now - D.at;

	return gone >= DS_MS_TURN ? D.to : td_view_mix(D.from, D.to, ds_turn((float)gone / DS_MS_TURN));
}

/* Its box holds what a lit button's glow reaches too, which may pass the
 * column; the handheld itself, a little turned, may not */
#define GLOW 1.2f
static float fit(const td_model *m)
{
	const float box = fminf((float)DS_HELP_DEV_W / (float)m->keep_tour.w, (float)DS_HELP_DEV_H / (float)m->keep_tour.h);

	return fminf(GLOW * box, (float)DS_HELP_DEV_W / (1.08f * m->body_w * m->front.s));
}

/* It stands in the middle of its column, whatever of it its views reach */
static bool handheld(const help *h, td_pose *p, int dy, float op)
{
	const td_model *const m = model();
	const unsigned now = anim_now();
	unsigned keys = 0, since = 0;
	const group *g;
	td_view v;
	float k;

	if (!m || op <= 0.004f) return false;
	g = lit_now(h, &since);
	for (int i = 0; g && i < g->n; i++) keys |= td_of(g->key[i]);
	keys = tourdev_menu_bits(keys);
	if (!D.set || keys != D.keys) {
		/* With nothing to light it stands as it was, but for its back */
		const td_view to = keys ? td_view_for(m, keys) : D.set && D.to.deg < 90 ? D.to : m->front;

		for (int i = 0; i < TD_KEYS; i++) D.was[i] = D.set ? D.on[i] : 0;
		D.from = D.set ? view_now(now) : to;
		if (!D.set || memcmp(&to, &D.to, sizeof to)) D.at = now;
		D.to = to;
		D.keys = keys;
		D.keys_at = now;
		D.set = true;
	}
	k = shot_path ? 1 : fminf(1, (float)(now - D.keys_at) / DS_MS_QUICK);
	for (int i = 0; i < TD_KEYS; i++) D.on[i] = D.was[i] + ((D.keys >> i & 1u ? 1.0f : 0.0f) - D.was[i]) * k;
	v = view_now(now);
	if (!shot_path && td_spins(m, D.keys)) v = td_view_mix(v, m->back, td_swing((int)(now - D.keys_at) - DS_MS_TURN));
	memset(p, 0, sizeof *p);
	p->model = m;
	p->scale = v.s * fit(m);
	p->deg = v.deg;
	p->pitch = v.pitch;
	p->op = op;
	p->cx = (float)(ZYPEROS_SCREEN_W - DEV_SIDE - DS_HELP_DEV_W / 2) + ((float)TOURDEV_X - ((float)m->keep_tour.l + (float)m->keep_tour.w / 2)) * fit(m);
	p->cy = (float)(dy + DS_HELP_DEV_TOP + DS_HELP_DEV_H / 2) + ((float)TOURDEV_Y - ((float)m->keep_tour.t + (float)m->keep_tour.h / 2)) * fit(m);
	for (int i = 0; i < TD_KEYS; i++) {
		const float d = (float)since - PRESS_AT;

		p->on[i] = D.on[i];
		if (!shot_path && D.keys >> i & 1u && d >= 0 && d < 2 * DS_MS_PRESS) p->press[i] = 1 - fabsf(d / DS_MS_PRESS - 1);
	}
	for (int i = 0; g && i < g->n; i++) {
		const int arm = !strcmp(g->key[i], "^") ? 0 : !strcmp(g->key[i], "v") ? 1 : !strcmp(g->key[i], "<") ? 2 : !strcmp(g->key[i], ">") ? 3 : -1;

		if (arm >= 0) p->arm[arm] = 1;
	}
	D.keep.box = (SDL_Rect){ (int)floorf(p->cx + ((float)m->keep_tour.l - TOURDEV_X) * fit(m)), (int)floorf(p->cy + ((float)m->keep_tour.t - TOURDEV_Y) * fit(m)),
	                         (int)ceilf((float)m->keep_tour.w * fit(m)) + 1, (int)ceilf((float)m->keep_tour.h * fit(m)) + 1 };
	return true;
}

bool help_moves(const help *h)
{
	const unsigned now = anim_now();
	unsigned since;

	return h->out_at || (h->in_at && now - h->in_at < DS_MS_MOVE) || (h->turn_at && now - h->turn_at < FADE_OUT + FADE_IN) ||
	       (h->y_at && now - h->y_at < DS_MS_QUICK) || (model() && (now - D.at < DS_MS_TURN || now - D.keys_at < DS_MS_QUICK || lit_now(h, &since)));
}

/* ---- drawn ------------------------------------------------------------------------------------ */

static SDL_Color dimmed(SDL_Color c, float k)
{
	c.a = (Uint8)((float)c.a * k);
	return c;
}

/* What is lit, under the handheld: its buttons, as the words have them */
static void draw_lit(help *h, SDL_Renderer *r, int dy, float k)
{
	TTF_Font *f = body_font();
	unsigned since;
	const group *g = model() ? lit_now(h, &since) : NULL;
	int w = 0, x;

	if (!g) return;
	for (int i = 0; i < g->n; i++) w += (i ? g->either ? 10 : 10 + ui_text_width(f, "+") + 10 : 0) + ui_button_width(g->key[i], 42);
	x = ZYPEROS_SCREEN_W - DEV_SIDE - DS_HELP_DEV_W / 2 - w / 2;
	for (int i = 0; i < g->n; i++) {
		const int kw = ui_button_width(g->key[i], 42);

		if (i && !g->either) {
			ui_text(r, f, "+", x + 10, ui_cap_y(f, dy + LIT_Y), -1, dimmed(UI_TEXT_DIM, k));
			x += 10 + ui_text_width(f, "+");
		}
		if (i) x += 10;
		ui_button_pressed(r, g->key[i], x + kw / 2, dy + LIT_Y, 42, UI_BUTTON_PLAIN, 0, 1, k);
		x += kw;
	}
}

static void draw_page(help *h, app *a, int page, int line, float y, int dy, float k)
{
	SDL_Renderer *r = a->r;
	TTF_Font *body = body_font(), *head = head_font(), *title = ui_face_at(DS_BOTTOM_TITLE_SIZE, true), *chrome = page_font(PAGE_CHROME);
	const int n = pages_of(h->s), right = ZYPEROS_SCREEN_W - 64, x0 = SIDE + GAP;
	char at[16], name[160];
	int x = right - ui_button_width("R1", KEY), most;

	lay_out(h->s, page);
	most = L.high - IN_VIEW;
	snprintf(at, sizeof at, "%d / %d", page + 1, n);
	ui_button_pressed(r, "R1", x + ui_button_width("R1", KEY) / 2, dy + 52, KEY, UI_BUTTON_PLAIN, 0, 1, k);
	x -= 12 + ui_text_width(chrome, at);
	ui_text(r, chrome, at, x, ui_cap_y(chrome, dy + 52), -1, dimmed(UI_TEXT_DIM, k));
	x -= 12 + ui_button_width("L1", KEY);
	ui_button_pressed(r, "L1", x + ui_button_width("L1", KEY) / 2, dy + 52, KEY, UI_BUTTON_PLAIN, 0, 1, k);
	ui_fit_text(title, T(PAGE[h->s][page].title), name, sizeof name, x - x0 - DS_HINTS_GAP);
	ui_text(r, title, name, x0, ui_cap_y(title, dy + 52), -1, dimmed(UI_TEXT, k));
	SDL_RenderSetClipRect(r, &(SDL_Rect){ 0, dy + TOP - 8, page_right() + 8, IN_VIEW + 8 });
	for (int i = 0; i < L.npara; i++) {
		const para *p = &L.para[i];
		const int top = dy + TOP + p->y - (int)lroundf(y);

		if (top + p->high < dy + TOP - 8 || top > dy + TOP + IN_VIEW) continue;
		if (i == line) {
			ui_round_rect(r, &(SDL_Rect){ SIDE, top, page_right() - SIDE, p->high }, 4, dimmed(ui_col(theme()->raised, 255), k));
			ui_round_rect(r, &(SDL_Rect){ SIDE, top, 5, p->high }, 2, dimmed(ui_col(theme()->accent, 255), k));
		}
		for (int j = 0; j < p->n; j++) {
			const row *q = &L.row[p->first + j];
			const int cy = dy + TOP + q->y - (int)lroundf(y) + (p->head ? HEAD_LINE : BODY_LINE) / 2;
			TTF_Font *f = p->head ? head : body;
			/* A line at the page's end is cut by it, and is not on the keys below (the host's fit check) */
			const bool ends = cy - KEY / 2 < dy + TOP - 8 || cy + KEY / 2 > dy + TOP + IN_VIEW;

			if (cy + KEY / 2 < dy + TOP - 8 || cy - KEY / 2 > dy + TOP + IN_VIEW) continue;
			if (ends) ui_fit_away(true);
			for (int z = 0; z < q->n; z++) {
				const piece *b = &L.piece[q->first + z];

				if (b->mark >= 0) ui_glyph_draw(r, album_mark((alb_mark)b->mark), x0 + b->x + b->w / 2, cy, KEY, dimmed(UI_TEXT, k));
				else if (b->key) ui_button_pressed(r, b->key, x0 + b->x + b->w / 2, cy, KEY, UI_BUTTON_PLAIN, 0, 1, k);
				else ui_text(r, f, b->s, x0 + b->x, ui_cap_y(f, cy), -1, dimmed(p->head || (p->step && !j && !z) ? ui_col(theme()->accent_ink, 255) : UI_TEXT, k));
			}
			if (ends) ui_fit_away(false);
		}
	}
	SDL_RenderSetClipRect(r, NULL);
	if (most > 0) {
		const int track = IN_VIEW, bar = track * IN_VIEW / L.high, down = (int)((float)(track - bar) * fminf(1, y / (float)most)), bx = page_right() + 10;

		ui_round_rect(r, &(SDL_Rect){ bx, dy + TOP, 6, track }, 3, dimmed(ui_col(theme()->raised, 255), k));
		ui_round_rect(r, &(SDL_Rect){ bx, dy + TOP + down, 6, bar }, 3, dimmed(UI_TEXT_DIM, k));
	}
	draw_lit(h, r, dy, k);
	footline_draw(r, (key_hint[]){ { "B", T(S_CONTROLS_BACK) }, { "^ v", T(S_HELP_NEXT_LINE) } }, 2, dy + FOOT, (Uint8)(255 * k));
}

static void draw_list(help *h, app *a, int page, int dy, float k)
{
	SDL_Renderer *r = a->r;
	TTF_Font *title = ui_face_at(DS_BOTTOM_TITLE_SIZE, true), *f = ui_face_at(30, false);
	const int n = pages_of(h->s), row = SDL_min(56, IN_VIEW / n), x0 = SIDE + GAP;

	ui_text(r, title, help_name(h->s), x0, ui_cap_y(title, dy + 52), -1, dimmed(UI_TEXT, k));
	for (int i = 0; i < n; i++) {
		const int y = dy + TOP - 8 + i * row;
		char s[160];

		if (i == page) ui_round_rect(r, &(SDL_Rect){ SIDE, y, page_right() - SIDE, row }, DS_RADIUS_KEY, dimmed(ui_col(theme()->accent, 255), k));
		ui_fit_text(f, T(PAGE[h->s][i].title), s, sizeof s, page_right() - x0 - 16);
		ui_text(r, f, s, x0, ui_cap_y(f, y + row / 2), -1, dimmed(i == page ? ui_col(theme()->on_accent, 255) : UI_TEXT, k));
	}
	footline_draw(r, (key_hint[]){ { "B", T(S_CONTROLS_BACK) }, { "A", T(S_KEYHINT_CHOOSE) } }, 2, dy + FOOT, (Uint8)(255 * k));
}

/* What a turn is at: the old page going, or the new one coming */
static bool turning(const help *h, float *k)
{
	const unsigned gone = anim_now() - h->turn_at;

	*k = 1;
	if (!h->turn_at || gone >= FADE_OUT + FADE_IN) return false;
	if (gone < FADE_OUT) { *k = 1 - (float)gone / FADE_OUT; return true; }
	*k = (float)(gone - FADE_OUT) / FADE_IN;
	return false;
}

void help_draw(help *h, app *a)
{
	const unsigned now = anim_now();
	float k, up = 1;
	td_pose p;
	int dy;
	bool old, hand;

#ifdef ZYPEROS_DESK
	{
		char at[200];

		lay_out(h->s, h->page);
		snprintf(at, sizeof at, "%s%s%s", help_name(h->s), h->open ? " / " : "", h->open ? T(PAGE[h->s][h->page].title) : "");
		desk_note_focus(at, h->open ? h->line : h->page, T(PAGE[h->s][h->page].title));
	}
#endif
	if (h->in_at && now - h->in_at < DS_MS_MOVE) up = ds_out((float)(now - h->in_at) / DS_MS_MOVE);
	if (h->out_at) up = now - h->out_at < DS_MS_MOVE ? 1 - ds_out((float)(now - h->out_at) / DS_MS_MOVE) : 0;
	dy = (int)lroundf((float)ZYPEROS_SCREEN_H * (1 - up));
	if (dy >= ZYPEROS_SCREEN_H) return;
	hand = handheld(h, &p, dy, 1);
	if (hand) td_make(a->r, &D.keep, &p);
	SDL_SetRenderDrawBlendMode(a->r, SDL_BLENDMODE_NONE);
	SDL_SetRenderDrawColor(a->r, UI_BG_R, UI_BG_G, UI_BG_B, 255);
	SDL_RenderFillRect(a->r, &(SDL_Rect){ 0, dy, ZYPEROS_SCREEN_W, ZYPEROS_SCREEN_H });
	SDL_SetRenderDrawBlendMode(a->r, SDL_BLENDMODE_BLEND);
	old = turning(h, &k);
	if (old ? h->was.open : h->open) draw_page(h, a, old ? h->was.page : h->page, old ? h->was.line : h->line, old ? h->was.y : y_now(h), dy, k);
	else draw_list(h, a, old ? h->was.page : h->page, dy, k);
	if (hand) td_draw(a->r, &D.keep, &p);
}

int help_run(app *a, help_section s, const char *word, void (*under)(app *a, void *ctx), void *ctx)
{
	const unsigned gen = g_mp4_gen;
	int out = BOTTOM_CLOSED;
	uint32_t due = 0;
	bool dirty = true;
	select_end end;
	help h;

	if (sheet_mp4_asks() != SHEET_ASKS_NOTHING) return BOTTOM_CLOSED;
	help_open(&h, s, word);
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	mp4_input_reset();
	while (!want_quit && a->running) {
		uint32_t now;

		mp4_screen_poll();
		mp4_input(a);
		if (!a->running || mp4_display_changed(a)) { out = BOTTOM_GONE; break; }
		if (a->in.quit_requested) { a->running = false; break; }
		if (usb_questions(a)) {
			plat_input_flush();
			memset(&a->in, 0, sizeof a->in);
			mp4_input_reset();
			dirty = true;
			continue;
		}
		if (g_mp4_gone) { out = BOTTOM_GONE; break; }
		if (a->in.pressed[IN_POWER] || idle_due(a)) { mp4_power(a); out = BOTTOM_GONE; break; }
		if ((end = page_select(a, NULL)) != SELECT_NOT) {
			mp4_input_reset();
			if (end == SELECT_GONE || g_mp4_gone || !a->running) { out = BOTTOM_GONE; break; }
			if (end == SELECT_RESUME || sheet_mp4_asks() != SHEET_ASKS_NOTHING || gen != g_mp4_gen) break;
			dirty = true;
			continue;
		}
		if (select_waits()) dirty = true;    /* the frame it keeps is drawn now */
		if (mp4_keys_chord(a)) {
			mp4_locked(a);
			if (!a->running || g_mp4_gone) { out = BOTTOM_GONE; break; }
			dirty = true;
			continue;
		}
		if (!h.out_at) help_keys(&h, a);
		if (help_gone(&h)) break;
		if (a->in.presses > 0 || help_moves(&h)) dirty = true;
		if (tick_theme(a)) dirty = true;
		now = plat_now_ms();
		if (dirty || (int32_t)(now - due) >= 0) {
			under(a, ctx);
			help_draw(&h, a);
			plat_draw_osd(a->r);
			plat_present();
			due = now + 1000;
			dirty = false;
		}
		ui_frame_rest(8);
	}
	help_free();
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	mp4_input_reset();
	return out;
}

void help_shot(app *a, help_section s, int page, int at)
{
	help h;

	ui_fit_frame();              /* it covers what is drawn */
	help_open(&h, s, NULL);
	if (page < 0 || page >= pages_of(s)) {
		/* The list's shot lays out every page of the section, for the host's
		 * check: each text said whole, as it is drawn in lines, and one that has
		 * a word or a button wider than the page, or is longer than there is
		 * room for, as cut */
		for (int i = 0; i < pages_of(s); i++) {
			bool full;

			lay_out(s, i);
			full = L.npara >= PARAS || L.n >= ROWS || L.np >= PIECES || L.ng >= GROUPS || L.used >= POOL - 1200;
			for (int k = 0; k < L.np; k++) full |= L.piece[k].x + L.piece[k].w > L.w;
			for (int k = 0; k < parts_of(&PAGE[s][i]); k++) {
				ui_fit_drawn(T(PAGE[s][i].part[k].title));
				ui_fit_drawn(T(PAGE[s][i].part[k].says));
			}
			if (full) fprintf(stderr, "i18n: cut: %s\n", T(PAGE[s][i].title));
		}
	} else {
		h.open = true;
		h.page = page;
		stand(&h, 0);
		for (int k = 0; k < at && h.line + 1 < L.npara; k++) {
			h.line++;
			while (h.line + 1 < L.npara && L.para[h.line].head) h.line++;
		}
		see(&h);
		h.y_at = 0;
	}
	help_draw(&h, a);
}

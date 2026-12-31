/* SPDX-License-Identifier: GPL-3.0-only */
/* See mp4help.h */
#include "mp4help.h"

#ifdef ZYPEROS_DESK
#include "device/desk.h"   /* desk_note_focus: tools/desk's `state` */
#endif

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
#include "ui.h"
#include "uisound.h"
#include "usbdrive_screen.h"
#include "vidtape.h"
#include "zyperdraw.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* ---- what it says ------------------------------------------------------------------ */

typedef struct { str_id title, says; } part;
#define PARTS 4
typedef struct { str_id title; part part[PARTS]; } page;
#define PAGES 11

#define ONE(title, says) { title, { { title, says } } }
#define BUTTONS_ALBUM { S_HELP_T_BUTTONS, { { S_HELP_T_BROWSING, S_HELP_ALBUM_BROWSE }, { S_HELP_T_PICTURE, S_HELP_PICTURE }, { S_HELP_T_SHOW_ON, S_HELP_SHOW_ON } } }
#define COPY ONE(S_HELP_T_COPY, S_HELP_COPY)
#define SORT ONE(S_HELP_T_SORT, S_HELP_SORT)
#define SEVERAL ONE(S_ALBUM_SEVERAL, S_HELP_SEVERAL)
#define SHOW ONE(S_HELP_T_SHOW, S_HELP_SHOW)
#define DELETE_IT ONE(S_HELP_T_DELETE, S_HELP_DELETE)
#define TO_PHONE ONE(S_HELP_T_TO_PHONE, S_HELP_TO_PHONE)
#define SLEEP_LOCK(says) { S_HELP_T_SLEEP_LOCK, { { S_MP4_SLEEP, says }, { S_HELP_T_LOCK, S_HELP_LOCK } } }

static const page PAGE[HELP_SECTIONS][PAGES] = {
	[HELP_HOME] = {
		{ S_HELP_T_BUTTONS, { { S_HELP_T_EVERYWHERE, S_HELP_EVERYWHERE }, { S_HELP_T_MENUS, S_HELP_MENUS } } },
		ONE(S_HELP_T_SECTIONS, S_HELP_SECTIONS), COPY,
	},
	[HELP_SEARCH] = { ONE(S_HELP_T_FIND, S_HELP_FIND) },
	[HELP_VIDEOS] = {
		{ S_HELP_T_BUTTONS, { { S_HELP_T_BROWSING, S_HELP_VIDEOS_BROWSE }, { S_HELP_T_WATCHING, S_HELP_WATCHING } } },
		COPY,
		{ S_HELP_T_ADD_VIDEOS, { { S_MP4_VID_FILMS, S_HELP_FILMS }, { S_MP4_VID_SHOWS, S_HELP_SHOWS }, { S_MP4_CLIPS, S_HELP_CLIPS }, { S_HELP_T_MOVE_VIDEO, S_HELP_MOVE_VIDEO } } },
		{ S_MP4_SUBS, { { S_HELP_T_SUBS_ON, S_HELP_SUBS_ON }, { S_HELP_T_SUBS_FILE, S_HELP_SUBS_FILE }, { S_HELP_T_SUBS_LATE, S_HELP_SUBS_LATE } } },
		{ S_HELP_T_SOUND_PICTURE, { { S_HELP_T_LANGUAGE, S_HELP_LANGUAGE }, { S_SPEED_VHS, S_HELP_VHS_VIDEO }, { S_SYSMENU_EQUALIZER, S_HELP_EQ } } },
		ONE(S_ALBUM_CLIP_LOOP, S_HELP_LOOP_VIDEO),
		{ S_HELP_T_CONTINUE_WATCHED, { { S_HELP_T_CONTINUE, S_HELP_CONTINUE_VIDEO }, { S_MP4_MORE_WATCHED, S_HELP_WATCHED } } },
		SLEEP_LOCK(S_HELP_SLEEP),
		ONE(S_HELP_T_TOO_BIG, S_HELP_TOO_BIG),
	},
	[HELP_MUSIC] = {
		{ S_HELP_T_BUTTONS, { { S_HELP_T_BROWSING, S_HELP_MUSIC_BROWSE }, { S_HELP_T_LISTENING, S_HELP_LISTENING } } },
		COPY,
		{ S_HELP_T_ADD_MUSIC_COVERS, { { S_HELP_T_ADD_MUSIC, S_HELP_ADD_MUSIC }, { S_HELP_T_COVERS, S_HELP_COVERS } } },
		ONE(S_MP4_LYRICS, S_HELP_LYRICS),
		{ S_HELP_T_PLAYLISTS_NEXT, { { S_HELP_T_PLAYLISTS, S_HELP_PLAYLISTS }, { S_MP4_UP_NEXT, S_HELP_UP_NEXT }, { S_HELP_T_SHUFFLE, S_HELP_SHUFFLE } } },
		{ S_HELP_T_LOOK_EQ, { { S_SYSMENU_MP4_LOOK, S_HELP_LOOK }, { S_SYSMENU_EQUALIZER, S_HELP_EQ } } },
		ONE(S_HELP_T_GAME_MUSIC, S_HELP_GAME_MUSIC),
		SLEEP_LOCK(S_HELP_SLEEP),
	},
	[HELP_BOOKS] = {
		{ S_HELP_T_BUTTONS, { { S_HELP_T_BROWSING, S_HELP_BOOKS_BROWSE }, { S_HELP_T_READING, S_HELP_READING } } },
		COPY,
		ONE(S_HELP_T_ADD_BOOK, S_HELP_ADD_BOOK),
		{ S_HELP_T_CONTINUE_BOOK, { { S_HELP_T_CONTINUE, S_HELP_CONTINUE_BOOK }, { S_MP4_BOOK_BACK, S_HELP_BOOK_BACK } } },
		ONE(S_SYSMENU_EQUALIZER, S_HELP_EQ),
		SLEEP_LOCK(S_HELP_SLEEP_BOOK),
	},
	[HELP_CAPTURES] = {
		BUTTONS_ALBUM,
		{ S_HELP_T_SAVE_CAPTURES, { { S_HELP_T_SCREENSHOT, S_HELP_SCREENSHOT }, { S_HELP_T_LAST30, S_HELP_LAST30 }, { S_HELP_T_RECORD, S_HELP_RECORD } } },
		SORT, SEVERAL, SHOW, ONE(S_HELP_T_AS_COVER, S_HELP_AS_COVER), DELETE_IT, TO_PHONE,
	},
	[HELP_PHOTOS] = {
		BUTTONS_ALBUM,
		{ S_HELP_T_ADD_PHOTOS, { { S_HELP_T_OWN_PHOTOS, S_HELP_OWN_PHOTOS }, { S_HELP_T_IMMICH, S_HELP_IMMICH } } },
		SORT, SEVERAL, SHOW, DELETE_IT, TO_PHONE,
	},
	[HELP_CLIPS] = {
		ONE(S_HELP_T_BUTTONS, S_HELP_CLIP_BUTTONS),
		{ S_HELP_T_SAVE_CLIP, { { S_HELP_T_LAST30, S_HELP_LAST30 }, { S_HELP_T_RECORD, S_HELP_RECORD } } },
		ONE(S_HELP_T_SORT_CLIPS, S_HELP_SORT_CLIPS),
		SEVERAL,
		{ S_HELP_T_SLOW_FRAMES, { { S_HELP_T_SLOW, S_HELP_SLOW }, { S_HELP_T_FRAMES, S_HELP_FRAMES } } },
		ONE(S_ALBUM_CLIP_HERE, S_HELP_HERE),
		{ S_HELP_T_LOOP_TRIM, { { S_ALBUM_CLIP_LOOP, S_HELP_LOOP }, { S_ALBUM_CLIP_TRIM, S_HELP_TRIM } } },
		ONE(S_SPEED_VHS, S_HELP_VHS_CLIP),
		{ S_HELP_T_SAVE_SHARE, { { S_ALBUM_CLIP_FRAME, S_HELP_FRAME }, { S_ALBUM_CLIP_NAME, S_HELP_NAME }, { S_ALBUM_CLIP_VIDEO, S_HELP_EXPORT } } },
		SLEEP_LOCK(S_HELP_SLEEP_CLIP),
		ONE(S_HELP_T_NOT_PLAY, S_HELP_NOT_PLAY),
	},
};

/* The row, and what is told of it, in whichever section says that */
static const struct { str_id row, says; } ROW[] = {
	{ S_MP4_SUBS, S_HELP_SUBS_ON }, { S_MP4_AUDIO, S_HELP_LANGUAGE }, { S_MP4_SPEED, S_HELP_LANGUAGE }, { S_MP4_SPEED, S_HELP_SLOW },
	{ S_MP4_PICTURE, S_HELP_LANGUAGE }, { S_SPEED_VHS, S_HELP_VHS_VIDEO }, { S_SPEED_VHS, S_HELP_VHS_CLIP },
	{ S_ALBUM_CLIP_LOOP, S_HELP_LOOP_VIDEO }, { S_ALBUM_CLIP_LOOP, S_HELP_LOOP },
	{ S_MP4_SLEEP, S_HELP_SLEEP }, { S_MP4_SLEEP, S_HELP_SLEEP_BOOK }, { S_MP4_SLEEP, S_HELP_SLEEP_CLIP }, { S_SYSMENU_MP4_LOCK, S_HELP_LOCK },
	{ S_GAMES_RESUME, S_HELP_CONTINUE_VIDEO }, { S_GAMES_RESUME, S_HELP_CONTINUE_BOOK },
	{ S_MP4_MORE_START, S_HELP_CONTINUE_VIDEO }, { S_MP4_BOOK_FILES, S_HELP_CONTINUE_BOOK },
	{ S_MP4_MORE_WATCHED, S_HELP_WATCHED }, { S_MP4_MORE_UNWATCHED, S_HELP_WATCHED }, { S_MP4_MORE_SEASON, S_HELP_WATCHED },
	{ S_MP4_BOOK_BACK, S_HELP_BOOK_BACK },
	{ S_MP4_MODE_SHUFFLE, S_HELP_SHUFFLE }, { S_MP4_HINT_MODE, S_HELP_SHUFFLE },
	{ S_MP4_UP_NEXT, S_HELP_UP_NEXT }, { S_MP4_MORE_NEXT, S_HELP_UP_NEXT }, { S_MP4_MORE_ADD, S_HELP_UP_NEXT }, { S_MP4_MORE_UNQUEUE, S_HELP_UP_NEXT },
	{ S_MP4_MORE_ADDTO, S_HELP_PLAYLISTS }, { S_MP4_MORE_FAV, S_HELP_PLAYLISTS }, { S_MP4_PL_RENAME, S_HELP_PLAYLISTS }, { S_MP4_PL_DELETE, S_HELP_PLAYLISTS },
	{ S_MEDIA_USE, S_HELP_AS_COVER }, { S_ALBUM_ONLY_GAME, S_HELP_SORT }, { S_ALBUM_ONLY_GAME, S_HELP_SORT_CLIPS },
	{ S_SYSMENU_SORT_BY, S_HELP_SORT }, { S_SYSMENU_SORT_BY, S_HELP_SORT_CLIPS }, { S_ALBUM_SEVERAL, S_HELP_SEVERAL },
	{ S_ALBUM_SELECT_ALL, S_HELP_SEVERAL }, { S_ALBUM_UNSELECT_ALL, S_HELP_SEVERAL },
	{ S_ALBUM_SHOW, S_HELP_SHOW }, { S_SYSMENU_MP4_MUSIC, S_HELP_SHOW }, { S_ALBUM_SHOW_EACH, S_HELP_SHOW }, { S_ALBUM_SHOW_ORDER, S_HELP_SHOW },
	{ S_GAMEMENU_DELETE_YES, S_HELP_DELETE }, { S_ALBUM_DELETED, S_HELP_DELETE }, { S_ALBUM_RESTORE, S_HELP_DELETE }, { S_ALBUM_FOREVER, S_HELP_DELETE },
	{ S_ALBUM_ZOOM, S_HELP_ALBUM_BROWSE }, { S_ALBUM_SHORTCUTS, S_HELP_PICTURE }, { S_IMMICH_SAVE, S_HELP_IMMICH },
	{ S_ALBUM_CLIP_HERE, S_HELP_HERE }, { S_ALBUM_CLIP_FRAME, S_HELP_FRAME }, { S_ALBUM_CLIP_TRIM, S_HELP_TRIM },
	{ S_ALBUM_CLIP_NAME, S_HELP_NAME }, { S_ALBUM_CLIP_VIDEO, S_HELP_EXPORT },
};

const char *help_name(help_section s)
{
	static const str_id NAME[HELP_SECTIONS] = {
		S_MP4_HINT_HELP, S_MP4_HINT_HELP, S_HELP_NAME_SEARCH, S_HELP_NAME_VIDEOS, S_HELP_NAME_MUSIC, S_HELP_NAME_BOOKS,
		S_HELP_NAME_CAPTURES, S_HELP_NAME_PHOTOS, S_HELP_NAME_CLIPS,
	};

	return T(NAME[s]);
}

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

static bool find(help_section s, const char *word, int *at, int *in)
{
	for (size_t r = 0; word && r < SDL_arraysize(ROW); r++) {
		if (strcmp(word, T(ROW[r].row))) continue;
		for (int i = 0; i < pages_of(s); i++)
			for (int k = 0; k < parts_of(&PAGE[s][i]); k++)
				if (PAGE[s][i].part[k].says == ROW[r].says) { *at = i; *in = k; return true; }
	}
	return false;
}

bool help_has(help_section s, const char *word)
{
	int i, k;

	return find(s, word, &i, &k);
}

/* ---- a page laid out ----------------------------------------------------------------- */

/* A line of a page: words and buttons one after another. On the screen in
 * units, on a tape in letters (across) and lines (down). */
typedef struct { const char *key, *s; int x, w; } piece;
typedef struct { int y, first, n; bool head, step; } line;
#define LINES  200
#define PIECES 700
#define POOL   (24 * 1024)

static struct {
	help_section s;
	int page, lang, w;
	bool tape, made;
	line line[LINES];
	piece piece[PIECES];
	char pool[POOL];
	int n, np, used;
	int high, at[PARTS];       /* all of it, and where each part starts */
} L;

#define BODY      30
#define BODY_LINE 42
#define HEAD      31
#define HEAD_LINE 40
#define KEY       34
#define PARA_GAP  (DS_GRID * 2)
#define ROW_GAP   (DS_GRID * 3 / 2)
#define HEAD_OVER 26
#define HEAD_GAP  DS_RELATED
#define STEP_IN   48
#define KEYS_IN   140
#define SIDE      64
#define TAPE_WIDE 50
#define TAPE_KEYS 8
#define TAPE_ROWS 16

static TTF_Font *body_font(void) { return ui_face_at(BODY, false); }
static TTF_Font *head_font(void) { return ui_face_at(HEAD, true); }

/* The button at `s`, "[L2]", its bytes in *n */
static const char *button(const char *s, int *n)
{
	static const struct { const char *in, *key, *tape; } B[] = {
		{ "[A]", "A", "A" }, { "[B]", "B", "B" }, { "[X]", "X", "X" }, { "[Y]", "Y", "Y" },
		{ "[L1]", "L1", "L1" }, { "[R1]", "R1", "R1" }, { "[L2]", "L2", "L2" }, { "[R2]", "R2", "R2" },
		{ "[START]", "START", "START" }, { "[SELECT]", "SELECT", "SELECT" }, { "[MENU]", "MENU", "MENU" },
		{ "[LEFT]", "<", "<" }, { "[RIGHT]", ">", ">" }, { "[UP]", "^", "^" }, { "[DOWN]", "v", "_" },
	};

	if (*s != '[') return NULL;
	for (size_t i = 0; i < SDL_arraysize(B); i++) {
		*n = (int)strlen(B[i].in);
		if (!strncmp(s, B[i].in, (size_t)*n)) return L.tape ? B[i].tape : B[i].key;
	}
	return NULL;
}

static int key_w(const char *key) { return L.tape ? (int)strlen(key) : ui_button_width(key, KEY); }
static int text_w(TTF_Font *f, const char *s) { return L.tape ? vidtape_width(s) : ui_text_width(f, s); }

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
typedef struct { char s[1200]; const char *key[1200]; int n; } text;

static int put(const text *t, int from, int to, TTF_Font *f, int x)
{
	int w = 0;

	while (to > from && t->s[to - 1] == ' ') to--;
	while (from < to) {
		piece p = { 0 };
		int end = from;

		if (t->key[from]) {
			p.key = t->key[from];
			p.w = key_w(p.key);
			end = from + 3;
		} else {
			char some[sizeof t->s];

			while (end < to && !t->key[end]) end++;
			memcpy(some, t->s + from, (size_t)(end - from));
			some[end - from] = 0;
			p.w = text_w(f, some);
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

static void begin_line(int y, bool head, bool step)
{
	if (L.n < LINES) L.line[L.n++] = (line){ .y = y, .first = L.np, .head = head, .step = step };
}

/* The bytes of `s` from `x`, on as many lines as they take from `y` down; the
 * first may have been begun. Where the next line would be. */
static int paragraph(const char *s, int n, TTF_Font *f, int x, int right, int y, bool head, bool begun)
{
	static text t;
	const int high = L.tape ? 1 : head ? HEAD_LINE : BODY_LINE;
	int start = 0, last = 0, i;

	t.n = 0;
	for (i = 0; i < n && t.n < (int)sizeof t.s - 4;) {
		int k;
		const char *key = button(s + i, &k);

		t.key[t.n] = t.key[t.n + 1] = t.key[t.n + 2] = NULL;
		if (key) {
			t.key[t.n] = t.key[t.n + 1] = t.key[t.n + 2] = key;
			memcpy(t.s + t.n, "\xe4\xb8\x80", 3);
			t.n += 3;
			i += k;
		} else t.s[t.n++] = s[i++];
	}
	t.s[t.n] = 0;
	for (i = 1; i <= t.n; i++) {
		if (i < t.n && !breaks(&t, i)) continue;
		if (put(&t, start, i, f, -1) > right - x && last > start) {
			if (!begun) begin_line(y, head, false);
			begun = false;
			put(&t, start, last, f, x);
			y += high;
			start = last;
		}
		last = i;
	}
	if (!begun) begin_line(y, head, false);
	put(&t, start, t.n, f, x);
	for (i = 0; i < L.n; i++) L.line[i].n = (i + 1 < L.n ? L.line[i + 1].first : L.np) - L.line[i].first;
	return y + high;
}

/* The buttons a line starts with, before its first space; 0 for none */
static int keys_end(const char *s, int n)
{
	int i = 0, k;

	while (i < n && button(s + i, &k)) {
		i += k;
		if (i < n && s[i] == '/') i++;
	}
	return i && i < n && s[i] == ' ' ? i : 0;
}

static bool is_step(const char *s) { return isdigit((unsigned char)s[0]) && s[1] == '.' && s[2] == ' '; }

static int line_end(const char *s) { return (int)strcspn(s, "\n"); }

static void lay_out(help_section s, int at, bool tape)
{
	const int wide = tape ? TAPE_WIDE : ZYPEROS_SCREEN_W - 2 * SIDE - 24, n = parts_of(&PAGE[s][at]);
	const page *p = &PAGE[s][at];
	TTF_Font *body, *head;
	int y = 0, col = tape ? TAPE_KEYS : KEYS_IN;

	if (L.made && L.s == s && L.page == at && L.tape == tape && L.lang == (int)i18n_lang() && L.w == wide) return;
	L.s = s, L.page = at, L.tape = tape, L.lang = (int)i18n_lang(), L.w = wide;
	L.made = true;
	L.n = L.np = L.used = 0;
	body = tape ? NULL : body_font();
	head = tape ? NULL : head_font();
	/* One column of buttons for the whole page */
	for (int k = 0; k < n; k++)
		for (const char *q = T(p->part[k].says); *q; q += line_end(q), q += *q == '\n') {
			const int e = keys_end(q, line_end(q));
			int w = 0, i = 0, b;

			while (i < e) {
				const char *key = button(q + i, &b);

				w += key ? key_w(key) : text_w(body, "/");
				i += key ? b : 1;
			}
			if (w + (tape ? 1 : 20) > col) col = w + (tape ? 1 : 20);
		}
	for (int k = 0; k < n; k++) {
		enum { NOTHING, HEADING, SAID, STEP, KEYS } was = NOTHING;

		if (n > 1) {
			if (k) y += tape ? 1 : HEAD_OVER - PARA_GAP;
			L.at[k] = y;
			y = paragraph(T(p->part[k].title), (int)strlen(T(p->part[k].title)), head, 0, wide, y, true, false);
			if (!tape) y += HEAD_GAP;
			was = HEADING;
		} else L.at[k] = 0;
		for (const char *q = T(p->part[k].says); *q;) {
			const int len = line_end(q), e = keys_end(q, len);

			if (is_step(q)) {
				const char num[2] = { q[0], 0 };

				if (tape && was != HEADING && was != NOTHING && was != STEP) y++;
				begin_line(y, false, true);
				if (L.np < PIECES) L.piece[L.np++] = (piece){ .s = keep(num, 1), .x = 0, .w = text_w(body, num) };
				y = paragraph(q + 3, len - 3, body, tape ? 3 : STEP_IN, wide, y, false, true);
				if (!tape) y += PARA_GAP;
				was = STEP;
			} else if (e) {
				if (tape && was == SAID) y++;
				begin_line(y, false, false);
				for (int i = 0, x = 0, b; i < e;) {
					const char *key = button(q + i, &b);
					const int w = key ? key_w(key) : text_w(body, "/");

					if (L.np < PIECES) L.piece[L.np++] = (piece){ .key = key, .s = key ? NULL : "/", .x = x, .w = w };
					x += w;
					i += key ? b : 1;
				}
				y = paragraph(q + e + 1, len - e - 1, body, col, wide, y, false, true);
				if (!tape) y += ROW_GAP;
				was = KEYS;
			} else {
				if (tape && was != HEADING && was != NOTHING) y++;
				y = paragraph(q, len, body, 0, wide, y, false, false);
				if (!tape) y += PARA_GAP;
				was = SAID;
			}
			q += len;
			q += *q == '\n';
		}
	}
	L.high = tape ? y : y - PARA_GAP;
}

/* ---- the keys ----------------------------------------------------------------------------- */

#define TOP     100
#define FOOT    (ZYPEROS_SCREEN_H - (768 - DS_FOOT_Y))
#define IN_VIEW (FOOT - 44 - TOP)
#define STEP_BY 126
#define FADE_OUT 90
#define FADE_IN  130

/* As far as a long page goes: its last part can stand at the top too */
static int most_of(help *h)
{
	const int view = h->tape ? TAPE_ROWS : IN_VIEW, n = parts_of(&PAGE[h->s][h->page]);
	int most;

	lay_out(h->s, h->page, h->tape);
	most = L.high - view;
	if (most <= 0) return 0;
	return L.at[n - 1] > most ? L.at[n - 1] : most;
}

static float y_now(const help *h)
{
	const unsigned gone = anim_now() - h->y_at;

	if (!h->y_at || gone >= DS_MS_QUICK || h->tape) return (float)h->to;
	return h->from + ((float)h->to - h->from) * ds_out((float)gone / DS_MS_QUICK);
}

static void stand(help *h, int part)
{
	h->most = most_of(h);
	h->to = h->most && part > 0 ? L.at[part] : 0;
	h->y_at = 0;
}

static void turn(help *h, int page, bool open, int part)
{
	h->was.open = h->open;
	h->was.page = h->page;
	h->was.y = y_now(h);
	h->turn_at = anim_now() ? anim_now() : 1;
	h->page = page;
	h->open = open;
	if (open) stand(h, part);
}

void help_open(help *h, help_section s, const char *word, bool tape)
{
	int at = 0, in = 0;

	memset(h, 0, sizeof *h);
	h->s = s;
	h->tape = tape;
	h->open = find(s, word, &at, &in);
	/* One page alone needs no list */
	if (!h->open && pages_of(s) == 1) h->open = true;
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
		if (h->open && h->listed && in->pressed[IN_BACK]) { turn(h, h->page, false, 0); return true; }
		h->out_at = anim_now() ? anim_now() : 1;
		return false;
	}
	if (!h->open) {
		if (in_repeat(in, IN_UP)) h->page = list_step_heard(a, IN_UP, n, h->page);
		if (in_repeat(in, IN_DOWN)) h->page = list_step_heard(a, IN_DOWN, n, h->page);
		if (in->pressed[IN_ACCEPT]) {
			uisound_play(DS_SOUND_ACCEPT);
			turn(h, h->page, true, 0);
		}
		return true;
	}
	if (n > 1 && (in->pressed[IN_L1] || in->pressed[IN_R1])) {
		uisound_play(DS_SOUND_MOVE);
		turn(h, (h->page + (in->pressed[IN_L1] ? n - 1 : 1)) % n, true, 0);
		return true;
	}
	const int ud = (in_repeat(in, IN_DOWN) ? 1 : 0) - (in_repeat(in, IN_UP) ? 1 : 0);

	if (ud) {
		int to = h->to + ud * (h->tape ? 3 : STEP_BY);

		if (to > h->most) to = h->most;
		if (to < 0) to = 0;
		if (to == h->to) {
			if (in->pressed[IN_UP] || in->pressed[IN_DOWN]) uisound_play(DS_SOUND_EDGE);
		} else {
			uisound_play(DS_SOUND_MOVE);
			h->from = y_now(h);
			h->to = to;
			h->y_at = anim_now() ? anim_now() : 1;
		}
	}
	return true;
}

bool help_gone(const help *h)
{
	return h->out_at && (h->tape || anim_now() - h->out_at >= DS_MS_MOVE);
}

bool help_moves(const help *h)
{
	const unsigned now = anim_now();

	return h->tape || h->out_at || (h->in_at && now - h->in_at < DS_MS_MOVE) || (h->turn_at && now - h->turn_at < FADE_OUT + FADE_IN) ||
	       (h->y_at && now - h->y_at < DS_MS_QUICK);
}

/* ---- drawn ------------------------------------------------------------------------------------ */

static SDL_Color dimmed(SDL_Color c, float k)
{
	c.a = (Uint8)((float)c.a * k);
	return c;
}

static void draw_page(help *h, app *a, int page, float y, int dy, float k)
{
	SDL_Renderer *r = a->r;
	TTF_Font *body = body_font(), *head = head_font(), *title = ui_face_at(DS_BOTTOM_TITLE_SIZE, true), *chrome = page_font(PAGE_CHROME);
	const int n = pages_of(h->s), right = ZYPEROS_SCREEN_W - SIDE;
	int most, room = right - SIDE;

	lay_out(h->s, page, false);
	most = L.high - IN_VIEW;
	if (n > 1) {
		char at[16];
		int x = right - ui_button_width("R1", KEY);

		snprintf(at, sizeof at, "%d / %d", page + 1, n);
		ui_button_pressed(r, "R1", x + ui_button_width("R1", KEY) / 2, dy + 52, KEY, UI_BUTTON_PLAIN, 0, 1, k);
		x -= 12 + ui_text_width(chrome, at);
		ui_text(r, chrome, at, x, ui_cap_y(chrome, dy + 52), -1, dimmed(UI_TEXT_DIM, k));
		x -= 12 + ui_button_width("L1", KEY);
		ui_button_pressed(r, "L1", x + ui_button_width("L1", KEY) / 2, dy + 52, KEY, UI_BUTTON_PLAIN, 0, 1, k);
		room = x - SIDE - DS_HINTS_GAP;
	}
	{
		char fit[160];

		ui_fit_text(title, T(PAGE[h->s][page].title), fit, sizeof fit, room);
		ui_text(r, title, fit, SIDE, ui_cap_y(title, dy + 52), -1, dimmed(UI_TEXT, k));
	}
	SDL_RenderSetClipRect(r, &(SDL_Rect){ 0, dy + TOP - 8, ZYPEROS_SCREEN_W, IN_VIEW + 8 });
	for (int i = 0; i < L.n; i++) {
		const line *q = &L.line[i];
		const int high = q->head ? HEAD_LINE : BODY_LINE, top = TOP + q->y - (int)lroundf(y);
		TTF_Font *f = q->head ? head : body;

		if (top + high < TOP - 8 || top > TOP + IN_VIEW) continue;
		for (int j = 0; j < q->n; j++) {
			const piece *p = &L.piece[q->first + j];
			const int cy = dy + top + high / 2;

			if (p->key) ui_button_pressed(r, p->key, SIDE + p->x + p->w / 2, cy, KEY, UI_BUTTON_PLAIN, 0, 1, k);
			else ui_text(r, f, p->s, SIDE + p->x, ui_cap_y(f, cy), -1, dimmed(q->head || (q->step && !j) ? ui_col(theme()->accent_ink, 255) : UI_TEXT, k));
		}
	}
	SDL_RenderSetClipRect(r, NULL);
	if (most > 0) {
		const int far = h->most > most && h->page == page ? h->most : most, track = IN_VIEW;
		const int bar = track * IN_VIEW / (IN_VIEW + far), at = (int)((float)(track - bar) * SDL_min(1, y / (float)far));

		ui_round_rect(r, &(SDL_Rect){ ZYPEROS_SCREEN_W - 40, dy + TOP, 6, track }, 3, dimmed(ui_col(theme()->raised, 255), k));
		ui_round_rect(r, &(SDL_Rect){ ZYPEROS_SCREEN_W - 40, dy + TOP + at, 6, bar }, 3, dimmed(UI_TEXT_DIM, k));
	}
	footline_draw(r, (key_hint[]){ { "B", T(S_CONTROLS_BACK) }, { "^ v", T(S_HELP_SCROLL) } }, most > 0 ? 2 : 1, dy + FOOT, (Uint8)(255 * k));
}

static void draw_list(help *h, app *a, int page, int dy, float k)
{
	SDL_Renderer *r = a->r;
	TTF_Font *title = ui_face_at(DS_BOTTOM_TITLE_SIZE, true), *f = ui_face_at(BODY, false);
	const int n = pages_of(h->s), row = SDL_min(56, IN_VIEW / n);

	ui_text(r, title, help_name(h->s), SIDE, ui_cap_y(title, dy + 52), -1, dimmed(UI_TEXT, k));
	for (int i = 0; i < n; i++) {
		const int y = dy + TOP - 8 + i * row;

		if (i == page) ui_round_rect(r, &(SDL_Rect){ SIDE - 20, y, ZYPEROS_SCREEN_W - 2 * SIDE + 40, row }, DS_RADIUS_KEY, dimmed(ui_col(theme()->accent, 255), k));
		ui_text(r, f, T(PAGE[h->s][i].title), SIDE, ui_cap_y(f, y + row / 2), -1, dimmed(i == page ? ui_col(theme()->on_accent, 255) : UI_TEXT, k));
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

static void on_tape(help *h)
{
	static vt_help t;
	float k;
	const bool old = turning(h, &k), open = old ? h->was.open : h->open;
	const int page = old ? h->was.page : h->page, n = pages_of(h->s), y = old ? (int)h->was.y : h->to;

	memset(&t, 0, sizeof t);
	t.k = k;
	t.sel = -1;
	t.key[0][0] = "B";
	t.key[0][1] = T(S_CONTROLS_BACK);
	if (!open) {
		t.title = help_name(h->s);
		t.key[1][0] = "A";
		t.key[1][1] = T(S_KEYHINT_CHOOSE);
		t.sel = page;
		for (; t.n < n; t.n++) t.line[t.n] = (vt_line){ .run = { { .s = T(PAGE[h->s][t.n].title), .x = 2 } }, .n = 1 };
		vidtape_help(&t);
		return;
	}
	lay_out(h->s, page, true);
	t.title = T(PAGE[h->s][page].title);
	if (n > 1) {
		snprintf(t.place, sizeof t.place, "%d/%d", page + 1, n);
		t.key[1][0] = "L1/R1";
		t.key[1][1] = T(S_HELP_PAGE);
	}
	if (L.high > TAPE_ROWS) {
		t.key[2][0] = "^/_";
		t.key[2][1] = T(S_HELP_SCROLL);
	}
	for (int i = 0; i < L.n; i++) {
		const line *q = &L.line[i];
		vt_line *to;

		if (q->y < y || q->y >= y + TAPE_ROWS) continue;
		to = &t.line[q->y - y];
		to->head = q->head;
		for (int j = 0; j < q->n && to->n < VT_RUNS; j++) {
			const piece *p = &L.piece[q->first + j];

			/* A step's number and the / between two buttons are the
			 * recorder's too, one letter each: what follows stands in line */
			const bool one = !p->key && p->s && (unsigned char)p->s[0] < 128 && p->s[0] && !p->s[1];

			to->run[to->n++] = (vt_run){ .s = p->key ? p->key : p->s, .key = p->key || one, .x = p->x };
		}
	}
	t.n = TAPE_ROWS;
	vidtape_help(&t);
}

void help_draw(help *h, app *a)
{
	const unsigned now = anim_now();
	float k, up = 1;
	int dy;
	bool old;

#ifdef ZYPEROS_DESK
	{
		char at[200];
		int in = 0;

		lay_out(h->s, h->page, h->tape);
		if (h->open) while (in + 1 < parts_of(&PAGE[h->s][h->page]) && h->to >= L.at[in + 1]) in++;
		snprintf(at, sizeof at, "%s%s%s", help_name(h->s), h->open ? " / " : "", h->open ? T(PAGE[h->s][h->page].title) : "");
		desk_note_focus(at, h->open ? h->to : h->page, T(h->open ? PAGE[h->s][h->page].part[in].title : PAGE[h->s][h->page].title));
	}
#endif
	if (h->tape) { on_tape(h); return; }
	if (h->in_at && now - h->in_at < DS_MS_MOVE) up = ds_out((float)(now - h->in_at) / DS_MS_MOVE);
	if (h->out_at) up = now - h->out_at < DS_MS_MOVE ? 1 - ds_out((float)(now - h->out_at) / DS_MS_MOVE) : 0;
	dy = (int)lroundf((float)ZYPEROS_SCREEN_H * (1 - up));
	if (dy >= ZYPEROS_SCREEN_H) return;
	SDL_SetRenderDrawBlendMode(a->r, SDL_BLENDMODE_NONE);
	SDL_SetRenderDrawColor(a->r, UI_BG_R, UI_BG_G, UI_BG_B, 255);
	SDL_RenderFillRect(a->r, &(SDL_Rect){ 0, dy, ZYPEROS_SCREEN_W, ZYPEROS_SCREEN_H });
	SDL_SetRenderDrawBlendMode(a->r, SDL_BLENDMODE_BLEND);
	old = turning(h, &k);
	if (old ? h->was.open : h->open) draw_page(h, a, old ? h->was.page : h->page, old ? h->was.y : y_now(h), dy, k);
	else draw_list(h, a, old ? h->was.page : h->page, dy, k);
}

int help_run(app *a, help_section s, const char *word, void (*under)(app *a, void *ctx), void *ctx, bool tape)
{
	const unsigned gen = g_mp4_gen;
	int out = BOTTOM_CLOSED;
	uint32_t due = 0;
	bool dirty = true;
	select_end end;
	help h;

	if (sheet_mp4_asks() != SHEET_ASKS_NOTHING) return BOTTOM_CLOSED;
	help_open(&h, s, word, tape);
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
			/* On a tape it is drawn with the picture */
			if (h.tape) help_draw(&h, a);
			under(a, ctx);
			if (!h.tape) help_draw(&h, a);
			plat_draw_osd(a->r);
			plat_present();
			due = now + 1000;
			dirty = false;
		}
		ui_frame_rest(8);
	}
	if (tape) vidtape_help(NULL);
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	mp4_input_reset();
	return out;
}

static void shot(app *a, help_section s, int page, int part, bool tape)
{
	help h;

	help_open(&h, s, NULL, tape);
	if (page < 0 || page >= pages_of(s)) {
		/* The list's shot lays out every page of the section, for the host's
		 * check: each text said whole, as it is drawn in lines, and one that has
		 * a word or a button wider than the page, or is longer than there is
		 * room for, as cut */
		for (int i = 0; i < pages_of(s); i++) {
			bool full;

			lay_out(s, i, tape);
			full = L.n >= LINES || L.np >= PIECES || L.used >= POOL - 1200;
			for (int k = 0; k < L.np; k++) full |= L.piece[k].x + L.piece[k].w > L.w;
			for (int k = 0; k < parts_of(&PAGE[s][i]); k++) {
				ui_fit_drawn(T(PAGE[s][i].part[k].title));
				ui_fit_drawn(T(PAGE[s][i].part[k].says));
			}
			if (full) fprintf(stderr, "i18n: cut: %s\n", T(PAGE[s][i].title));
		}
	}
	if (page >= 0 && page < pages_of(s)) {
		h.open = true;
		h.page = page;
		stand(&h, part);
	}
	help_draw(&h, a);
}

void help_shot(app *a, help_section s, int page, int part)
{
	ui_fit_frame();              /* it covers what is drawn */
	shot(a, s, page, part, false);
}

void help_shot_tape(app *a, help_section s, int page) { shot(a, s, page, 0, true); }

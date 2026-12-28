/* SPDX-License-Identifier: MIT */
/* The keyboard, as the system types (its design's section on the keyboard).
 *
 * Every choice in it saves presses on a d-pad. Four rows of ten keys in
 * three layers, the letters, the capitals and the symbols, with the digits
 * the first row of each, so a number never costs a change of layer; the
 * letters are QWERTY, and the last keys of their rows are the four signs
 * names and addresses use most. The buttons are verbs: A types the key
 * under the cursor, B deletes, X goes to the capitals and back, Y to the
 * symbols and back, L1 and R1 move the place in the text, START is done.
 * The cursor goes round at every edge.
 *
 * Under the keys, the action row: shift, symbols, space, delete and OK as
 * keys too, each two letters wide with its button's glyph beside what it
 * does, for a player who has not learned the buttons: shift a hollow arrow
 * up, filled while the capitals are on, symbols the layer a press goes to,
 * delete a tag pointing left with a cross in it, START the word OK. A mark
 * is the same in every language and never crowds its key. One
 * quiet line under it names the two with no key: L1 and R1, and the button
 * that leaves without the text. On the system's own keyboard that is MENU;
 * MENU never reaches an app, so here it is SELECT, and B pressed on an
 * empty field leaves too.
 *
 * It is made for the system's canvas, which is never under 1024 units
 * wide: a screen narrower than that (a square one) has the whole keyboard
 * in that canvas's smaller unit, every key, glyph and word with it, as the
 * system's own keyboard is on that screen, and in the screen's middle.
 *
 * The panel is a menu's around the keys: a menu's padding at each side, the
 * heading in its band over a rule, its top where a tall menu's is, and the
 * field as wide as the keys. A key is raised, with the key's radius; the one
 * under the cursor is the accent's fill with the text that goes on it; the
 * field is the ground inside a line of edge, with a caret 3 units wide in
 * the accent's ink. A key pressed pops: 92% of its size, and back in
 * ZY_MS_PRESS. The text is never hidden: a field longer than its room moves
 * so that the caret is in it. A suffix (a file's ".txt") stands after the
 * text in the dim text's color, and the caret never goes into it.
 *
 * A text the app does not take (a name that is taken) is refused with a
 * line, and the keyboard stays: zy_typing's `check` is asked at Done, and
 * the words it gives stand where the quiet line is, in the warning's color,
 * cut with the sign where they are wider than the keys. The line comes in
 * ZY_MS_QUICK, with the deny sound and no pop of the Done key, as the
 * system's number pad refuses a code that is not whole; the text, the
 * caret, the layer and the cursor are as they were, and the next press of
 * any button takes the line away and gives the quiet line back. The
 * system's own keyboard has no such line yet: this one is made of the
 * design's values for a line that says what went wrong.
 *
 * Its sounds are the system's keyboard's: accept for a letter typed, a
 * layer changed and Done, back for a delete, move for a step, edge where a
 * text is full or there is nothing to delete, deny for a key that types
 * nothing here.
 *
 * It types ASCII, as the system's keyboard does in every language. A
 * starting text may hold the letters of any writing: they stay, and L1, R1
 * and B take each whole.
 *
 * A line of a text file (ZY_TYPE_LINE) is put back as it was but for the
 * change. So nothing of it is left out, a tab and a control character
 * neither: each is a character as any other for the place and for delete,
 * and the field shows it as a mark that has room, the double angle quote
 * U+00BB for a tab and the sign U+00A4 for another. A letter that no face
 * of the system draws (an emoji) has that second mark too: a place that is
 * taken never looks empty. And nothing of it is cut: a line that has no room opens no
 * keyboard at all. Such a line may be 512 characters of four bytes, far
 * wider than a texture: the field draws only the part of it the place is
 * in, from the first character that keeps the caret inside, and measures
 * no more than that part. A place 500 characters from where it is wanted
 * is no place to walk to a step at a time: on such a line, and on no other
 * text, L2 and R2 take it to the line's start and its end, and the quiet
 * line names them beside L1 and R1. Every other keyboard is the system's
 * own in its buttons, where L2 and R2 do nothing.
 *
 * Where the text is one of a list (a line of a file), the lines around it
 * stay in sight: one dim line over the field and one under it, each cut at
 * its end, and the text's number dim before it, with theirs before them.
 * The panel is taller by the two rows, and where a screen has no room for
 * that under a tall menu's top it is in the screen's middle.
 *
 * Done is the player's from the press: what the system says while the
 * keyboard leaves (a pause, a quit, the second card gone out) ends the
 * leaving at once and is the app's next event, and the text is taken.
 *
 * A script types too (keys.c's `type TEXT`): the field emptied by the
 * delete key's own rule, however long it was, and the text put by the
 * keys' own, in one frame. */
#include "internal.h"
#include "words.h"

#include <zyper/tokens.h>

#include <SDL.h>

#include <stdio.h>
#include <string.h>

#define TOP        96
#define OPEN_FROM  0.96f
#define COLS       10
#define ROWS       4
#define ACTIONS    ROWS     /* the action row, under the grid */
/* The system's keyboard's own measures: every place on the grid of 8, and a
 * section between the parts of the panel */
#define KEY_W      72
#define KEY_H      56
#define KEY_GAP    8
#define ACT_COLS   2        /* the letters an action key is as wide as */
#define ACT_DROP   16       /* the last letters to the action row */
#define KEYS_H     (ROWS * KEY_H + (ROWS - 1) * KEY_GAP + ACT_DROP + KEY_H)
/* The heading's band, from the panel's top to its rule: on the grid of 8 */
#define HEAD       ((ZY_TYPE_LABEL + ZY_MENU_PAD + 7) / 8 * 8)
#define FIELD_H    64
#define FIELD_PAD  ZY_HINTS_GAP_SPREAD
#define CARET_W    3
#define CARET_H    44
#define ACT_MARK   ZY_LINE_META     /* shift's and delete's mark */
#define ACT_GAP    8                /* a glyph to its word or mark */
#define MARK_HALF  0.055f           /* half a stroke of a mark, of its size */
#define POP_FROM   0.92f
#define TEXT_MOST  512
#define LINE_MOST  ZY_TYPE_LINE_ROOM
/* A line of context: its row, the gap to the field, and the number's column
 * with the gap to the text */
#define CTX_H      ZY_LINE_META
#define CTX_GAP    ZY_SPACE_1
#define NUM_W      60
#define NUM_GAP    20
/* What a field shows of a long line at the most, in bytes as it is drawn:
 * more than its room holds of the narrowest letters, and less than one
 * drawn line may be */
#define SHOWN_MOST 400
/* The marks for what no key types: a tab, and any other control character */
#define MARK_TAB   "\xC2\xBB"
#define MARK_OTHER "\xC2\xA4"
/* A held button repeats after this long, and then this often */
#define HOLD_MS    300
#define REPEAT_MS  90
/* What no card's file system takes in a name */
#define NAME_REFUSED "\\/:*?\"<>|"

enum { ACT_SHIFT, ACT_SYMBOLS, ACT_SPACE, ACT_DELETE, ACT_DONE, ACTS };
enum { LETTERS, CAPITALS, SYMBOLS };

/* The keys, a row a string */
static const char *const KEYS[3][ROWS] = {
	{ "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_.@" },
	{ "1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM_.@" },
	{ "1234567890", "!@#$%^&*()", "=+[]{}\\|/~", ";:'\",.<>?`" },
};

static const int ACT_BUTTON[ACTS] = { ZY_X, ZY_Y, -1, ZY_B, ZY_START };

/* The buttons that repeat while held */
static const zy_button_id HELD[] = { ZY_UP, ZY_DOWN, ZY_LEFT, ZY_RIGHT, ZY_B, ZY_L1, ZY_R1, ZY_A };
#define N_HELD ((int)(sizeof HELD / sizeof HELD[0]))

struct lay {
	int x, y, w, h;            /* the panel */
	int key_w, grid_x, grid_y, grid_w;
	int field_y;
	int act_x[ACTS], act_w[ACTS], act_y;
	int quiet_y;
	bool around;               /* the lines of context are there */
	int above_y, below_y;
};

struct state {
	char   text[LINE_MOST];
	int    len, at;            /* the place in the text is before text[at] */
	int    chars;              /* its characters */
	int    room;               /* the bytes the text may be, its end among them */
	int    most;               /* the characters it may be; 0 for as many as fit */
	bool   name;
	bool   line;               /* a line of a file: nothing of it left out or cut */
	bool   over;               /* the start had more than the room */
	unsigned edits;            /* how often the text changed */
	int    from, to;           /* a line's part in the field: its first character, and past its last... */
	int    from_at;            /* ...for the place here... */
	unsigned from_edits;       /* ...in the text as it was then */
	bool   from_set;
	const char *refuse;        /* the app's own characters that are not typed, or "" */
	bool   first;              /* a name's first letter: the capitals, once */
	int    layer, row, col;
	int    pop_row, pop_col;   /* the key that pops, -1 for none */
	Uint32 pop_ms;
	Uint32 since[N_HELD], last[N_HELD];
	bool   down[N_HELD];
	bool   a_on_delete;        /* A went down on delete and is still held there */
	const char *(*check)(const char *text, void *with);   /* the app's word on a text at Done, or NULL */
	void  *with;
	char   refused[200];       /* why the text was not taken, "" for none */
	Uint32 refused_ms;         /* and since when */
};

const char *zy__word(zy_app *app, int word)
{
	const char *lang = app->look.lang;
	const size_t part = strcspn(lang, "-");
	size_t i;

	for (i = 0; i < sizeof ZY_WORD_LANG / sizeof ZY_WORD_LANG[0]; i++)
		if (strcmp(ZY_WORD_LANG[i], lang) == 0) return ZY_WORD[i][word];
	/* A language the table has under another country's name */
	for (i = 0; i < sizeof ZY_WORD_LANG / sizeof ZY_WORD_LANG[0]; i++)
		if (strncmp(ZY_WORD_LANG[i], lang, part) == 0 && strcspn(ZY_WORD_LANG[i], "-") == part) return ZY_WORD[i][word];
	return ZY_WORD[0][word];
}

/* The word on an action key on a layer: what a press of it does next.
 * Shift, space and delete have none: each is drawn as a mark */
static const char *act_label(zy_app *app, int act, int layer)
{
	switch (act) {
	case ACT_SYMBOLS: return layer == SYMBOLS ? "abc" : "#+=";
	case ACT_DONE: return zy__word(app, ZY_WORD_DONE);
	default: return "";
	}
}

static void layout(zy_app *app, const zy_typing *typing, struct lay *l)
{
	const zy_screen *s = &app->screen;
	const int pad = ZY_MENU_PAD, head = HEAD + ZY_SECTION;
	int around, i;

	memset(l, 0, sizeof *l);
	/* A row over the field and a row under it, where the text has lines
	 * around it or a number */
	l->around = typing->above || typing->below || typing->number > 0;
	around = l->around ? CTX_H + CTX_GAP : 0;
	/* The keys as the system's are: its canvas has room for ten of them on
	 * every screen (zy_type lays this out in that canvas) */
	l->key_w = KEY_W;
	l->grid_w = COLS * l->key_w + (COLS - 1) * KEY_GAP;
	l->w = l->grid_w + 2 * pad;
	l->x = (s->units_w - l->w) / 2;
	l->y = TOP;
	l->grid_x = l->x + pad;
	l->h = head + around + FIELD_H + around + ZY_SECTION + KEYS_H + ZY_SECTION + ZY_LINE_META + ZY_SECTION;
	/* In the screen's middle where the canvas is taller than the keyboard
	 * and its header's room, and never higher than a tall menu's top */
	if ((s->units_h - l->h) / 2 > l->y) l->y = (s->units_h - l->h) / 2;
	/* The taller panel of a text with lines around it has no room under
	 * that top on a screen 768 units high: there it is in the middle */
	if (l->y + l->h > s->units_h) l->y = (s->units_h - l->h) / 2 > 0 ? (s->units_h - l->h) / 2 : 0;
	l->above_y = l->y + head;
	l->field_y = l->above_y + around;
	l->below_y = l->field_y + FIELD_H + CTX_GAP;
	l->grid_y = l->field_y + FIELD_H + around + ZY_SECTION;
	l->act_y = l->grid_y + KEYS_H - KEY_H;
	l->quiet_y = l->grid_y + KEYS_H + ZY_SECTION;
	/* Each action key stands under its own letters, edge under edge */
	for (i = 0; i < ACTS; i++) {
		l->act_x[i] = l->grid_x + i * ACT_COLS * (l->key_w + KEY_GAP);
		l->act_w[i] = ACT_COLS * (l->key_w + KEY_GAP) - KEY_GAP;
	}
}

/* ---- The text ---- */

static bool starts_char(char c)
{
	return ((unsigned char)c & 0xC0) != 0x80;
}

/* A character that is not typed here: a control character anywhere, a
 * name's signs in a name, and what the app said */
static bool refused(const struct state *st, char c)
{
	if ((unsigned char)c < ' ' || c == 0x7F) return true;
	return (st->name && strchr(NAME_REFUSED, c)) || strchr(st->refuse, c);
}

static bool full(const struct state *st, int bytes)
{
	return st->len + bytes >= st->room || (st->most > 0 && st->chars >= st->most);
}

/* `c` typed where the place is; false where there is no room for it */
static bool put(struct state *st, char c)
{
	if (full(st, 1)) return false;
	memmove(st->text + st->at + 1, st->text + st->at, (size_t)(st->len - st->at) + 1);
	st->text[st->at++] = c;
	st->len++;
	st->chars++;
	st->edits++;
	return true;
}

/* The character before the place, whole, taken out */
static bool delete_one(struct state *st)
{
	int from = st->at;

	if (!from) return false;
	do from--;
	while (from > 0 && !starts_char(st->text[from]));
	memmove(st->text + from, st->text + st->at, (size_t)(st->len - st->at) + 1);
	st->len -= st->at - from;
	st->at = from;
	st->chars--;
	st->edits++;
	return true;
}

static bool walk(struct state *st, int by)
{
	const int was = st->at;

	if (by < 0 && st->at > 0) {
		do st->at--;
		while (st->at > 0 && !starts_char(st->text[st->at]));
	} else if (by > 0 && st->at < st->len) {
		do st->at++;
		while (st->at < st->len && !starts_char(st->text[st->at]));
	}
	return st->at != was;
}

/* The text the field opens on: `start` as far as it fits, whole characters
 * of it, without the ones that are not typed here. A line of a file has
 * every one of its characters, and where it does not fit that is said
 * (st->over): it is the caller's to open nothing. */
static void seed(struct state *st, const char *start)
{
	const char *s = start ? start : "";

	while (*s) {
		const char *from = s++;

		while (*s && !starts_char(*s)) s++;
		if (!st->line && refused(st, *from)) continue;
		if (full(st, (int)(s - from))) {
			st->over = true;
			break;
		}
		memcpy(st->text + st->len, from, (size_t)(s - from));
		st->len += (int)(s - from);
		st->chars++;
	}
	st->text[st->len] = '\0';
	st->at = st->len;
}

/* A script's text in the field's place: every character deleted as the
 * delete key deletes one, then each of the text's typed as its key types
 * it, one the keyboard refuses or has no room for left out */
static void typed(zy_app *app, struct state *st, const char *text, int n)
{
	bool denied = false, over = false;
	int i;

	st->refused[0] = '\0';
	st->at = st->len;
	while (delete_one(st)) {}
	for (i = 0; i < n; i++) {
		if (refused(st, text[i])) denied = true;
		else if (!put(st, text[i])) over = true;
	}
	/* What a name's first letter does to the layer is done */
	st->first = false;
	st->layer = LETTERS;
	zy_sound(app, denied ? ZY_SOUND_DENY : over ? ZY_SOUND_EDGE : ZY_SOUND_ACCEPT);
}

/* ---- The moves ---- */

static int key_mid(const struct lay *l, int col)
{
	return l->grid_x + col * (l->key_w + KEY_GAP) + l->key_w / 2;
}

/* The grid's column, or the action key, whose middle is nearest to `x`. An
 * action key's own middle is between its two letters: the right one, as on
 * the system's keyboard */
static int nearest(const struct lay *l, bool action, int x)
{
	int best = 0, far = 1 << 30, i;

	for (i = 0; i < (action ? ACTS : COLS); i++) {
		const int mid = action ? l->act_x[i] + l->act_w[i] / 2 : key_mid(l, i);
		const int d = mid > x ? mid - x : x - mid;

		if (d < far || (!action && d == far)) {
			far = d;
			best = i;
		}
	}
	return best;
}

static void step(struct state *st, const struct lay *l, zy_button_id b)
{
	const int cols = st->row == ACTIONS ? ACTS : COLS;
	const int x = st->row == ACTIONS ? l->act_x[st->col] + l->act_w[st->col] / 2 : key_mid(l, st->col);
	int row = st->row;

	if (b == ZY_LEFT) st->col = (st->col + cols - 1) % cols;
	if (b == ZY_RIGHT) st->col = (st->col + 1) % cols;
	if (b != ZY_UP && b != ZY_DOWN) return;
	row = (row + (b == ZY_UP ? ROWS : 1)) % (ROWS + 1);
	/* Into the action row or out of it: the key under where the cursor was */
	if ((row == ACTIONS) != (st->row == ACTIONS)) st->col = nearest(l, row == ACTIONS, x);
	st->row = row;
}

static void pop(struct state *st, int row, int col, Uint32 now)
{
	st->pop_row = row;
	st->pop_col = col;
	st->pop_ms = now;
}

/* An action, from its key or from its button; true when it is Done */
static bool act(zy_app *app, struct state *st, int action, Uint32 now)
{
	pop(st, ACTIONS, action, now);
	switch (action) {
	case ACT_SHIFT:
		st->layer = st->layer == CAPITALS ? LETTERS : CAPITALS;
		/* A shift made by hand stays */
		st->first = false;
		zy_sound(app, ZY_SOUND_ACCEPT);
		break;
	case ACT_SYMBOLS:
		st->layer = st->layer == SYMBOLS ? LETTERS : SYMBOLS;
		st->first = false;
		zy_sound(app, ZY_SOUND_ACCEPT);
		break;
	case ACT_SPACE:
		zy_sound(app, refused(st, ' ') ? ZY_SOUND_DENY : put(st, ' ') ? ZY_SOUND_ACCEPT : ZY_SOUND_EDGE);
		break;
	case ACT_DELETE:
		zy_sound(app, delete_one(st) ? ZY_SOUND_BACK : ZY_SOUND_EDGE);
		break;
	default:
		if (st->check) {
			/* The app's word first: a text it refuses is not done */
			const char *why = st->check(st->text, st->with);

			if (why && *why) {
				snprintf(st->refused, sizeof st->refused, "%s", why);
				st->refused_ms = now;
				st->pop_row = st->pop_col = -1;
				zy_sound(app, ZY_SOUND_DENY);
				return false;
			}
		}
		zy_sound(app, ZY_SOUND_ACCEPT);
		return true;
	}
	return false;
}

/* A on the key under the cursor; true when it is Done */
static bool accept(zy_app *app, struct state *st, Uint32 now)
{
	char c;

	if (st->row == ACTIONS) return act(app, st, st->col, now);
	c = KEYS[st->layer][st->row][st->col];
	if (refused(st, c)) {
		zy_sound(app, ZY_SOUND_DENY);
		return false;
	}
	if (!put(st, c)) {
		zy_sound(app, ZY_SOUND_EDGE);
		return false;
	}
	zy_sound(app, ZY_SOUND_ACCEPT);
	pop(st, st->row, st->col, now);
	if (st->first && st->layer == CAPITALS && c >= 'A' && c <= 'Z') {
		/* The name's first letter is typed: the small ones from here */
		st->layer = LETTERS;
		st->first = false;
	}
	return false;
}

/* ---- Drawing ---- */

static void box(zy_app *app, int x, int y, int w, int h, int radius, zy_color c)
{
	const float x0 = (float)zy_px(app, x), y0 = (float)zy_px(app, y);

	zy__round(app, x0, y0, (float)zy_px(app, x + w) - x0, (float)zy_px(app, y + h) - y0, zy__pxf(app, (float)radius), 0, c);
}

/* One line with its middle at `cx` units and its capitals' middle at `mid`
 * pixels */
static void centered(zy_app *app, zy_text_role role, bool marks, const char *s, int cx, float mid, zy_color c)
{
	const struct zy_line *line;
	bool semibold;
	const int px = zy__role_px(app, role, &semibold);

	if ((line = zy__line(app, px, semibold, marks, s)))
		zy__line_put_mid(app, line, (float)(zy_px(app, cx) - line->w / 2), mid, c);
}

static float mid_of(zy_app *app, int y, int h)
{
	return (float)(zy_px(app, y) + zy_px(app, y + h)) / 2;
}

/* The pose of a key that pops, where (row, col) is the one */
static struct zy_pose popped(zy_app *app, const struct state *st, int row, int col, int x, int y, int w, int h, Uint32 now)
{
	const Uint32 since = now - st->pop_ms;

	if (st->pop_row != row || st->pop_col != col || since >= ZY_MS_PRESS) return app->pose;
	return zy__pose_push(app, (float)zy_px(app, x + w / 2), mid_of(app, y, h),
	                     POP_FROM + (1 - POP_FROM) * zy_ease(ZY_MS_PRESS_CURVE, (float)since / ZY_MS_PRESS), 1);
}

/* ---- A line of a file in the field, and the lines around it ---- */

/* The bytes of the text from `from` to `to` as the field shows them: each
 * character as it is, a tab and a control character as their marks, and a
 * character no face here draws (an emoji) as the mark of the second, so
 * that the place it has is never an empty one: whole characters and
 * SHOWN_MOST bytes of them at the most. Where `at` is not NULL, how many
 * of those bytes are before the place. Returns its bytes. */
static int shown(zy_app *app, int px, bool semibold, const struct state *st, int from, int to, char *out, int *at)
{
	static bool lacks[SHOWN_MOST];
	char raw[SHOWN_MOST + 8];
	int n = 0, i = from, k = 0, known;

	/* What the line's own face lacks, by the characters as they are: no
	 * more of them than the field could show */
	if (to - from > SHOWN_MOST) to = from + SHOWN_MOST;
	while (to < st->len && to > from && !starts_char(st->text[to])) to--;
	memcpy(raw, st->text + from, (size_t)(to - from));
	raw[to - from] = '\0';
	known = zy__line_lacks(app, px, semibold, raw, lacks, SHOWN_MOST);
	if (at) *at = 0;
	while (i < to) {
		const unsigned char c = (unsigned char)st->text[i];
		const char *put = st->text + i;
		int len = 1;

		if (c < ' ' || c == 0x7F) {
			put = c == '\t' ? MARK_TAB : MARK_OTHER;
			len = 2;
			i++;
		} else {
			while (i + len < to && !starts_char(st->text[i + len])) len++;
			i += len;
			if (k < known && lacks[k]) {
				put = MARK_OTHER;
				len = 2;
			}
		}
		k++;
		if (n + len > SHOWN_MOST) break;
		memcpy(out + n, put, (size_t)len);
		n += len;
		if (at && i <= st->at) *at = n;
	}
	out[n] = '\0';
	return n;
}

/* A string as a line of context shows it: the marks for what no key types,
 * and no more of it than a row could show */
static void marked(const char *s, char *out, size_t room)
{
	size_t n = 0;

	while (s && *s) {
		const unsigned char c = (unsigned char)*s;
		const char *put = s;
		size_t len = 1;

		if (c < ' ' || c == 0x7F) {
			put = c == '\t' ? MARK_TAB : MARK_OTHER;
			len = 2;
			s++;
		} else {
			while (s[len] && !starts_char(s[len])) len++;
			s += len;
		}
		if (n + len >= room) break;
		memcpy(out + n, put, len);
		n += len;
	}
	out[n] = '\0';
}

/* The part of a line the field draws: from the first character that keeps
 * the caret in the field's room, to the first one past that room. A line
 * may be far wider than a texture, so no more of it is drawn or measured
 * than this, and it is found again only when the place or the text
 * changed. */
static void window(zy_app *app, struct state *st, int px, bool semibold, float room, float caret_w)
{
	char part[SHOWN_MOST + 8];
	int from = st->at, to;

	if (st->from_set && st->from_at == st->at && st->from_edits == st->edits) return;
	while (from > 0) {
		int prev = from;

		do prev--;
		while (prev > 0 && !starts_char(st->text[prev]));
		/* Never further back than the field's own line can hold */
		if (st->at - prev > SHOWN_MOST / 2) break;
		shown(app, px, semibold, st, prev, st->at, part, NULL);
		if ((float)zy__line_width(app, px, semibold, false, part, NULL) + caret_w > room) break;
		from = prev;
	}
	for (to = st->at; to < st->len;) {
		do to++;
		while (to < st->len && !starts_char(st->text[to]));
		if (shown(app, px, semibold, st, from, to, part, NULL) >= SHOWN_MOST - 8) break;
		if ((float)zy__line_width(app, px, semibold, false, part, NULL) > room + caret_w) break;
	}
	st->from = from;
	st->to = to;
	st->from_at = st->at;
	st->from_edits = st->edits;
	st->from_set = true;
}

/* How much of the field's left is the text's number's: its column and the
 * gap to the text, 0 with no number. The column is as wide as the number
 * after this one needs, and never narrower than three digits' room. */
static int lead_of(zy_app *app, const zy_typing *typing)
{
	char text[16];
	int w = 0;

	if (typing->number < 1) return 0;
	snprintf(text, sizeof text, "%d", typing->number + 1);
	zy_text_size(app, ZY_TEXT_SUPPORT, text, &w, NULL);
	return (w > NUM_W ? w : NUM_W) + NUM_GAP;
}

/* A number, dim, at the right of its column in a row `h` high */
static void number(zy_app *app, const zy_typing *typing, const struct lay *l, int y, int h, int n)
{
	const int lead = lead_of(app, typing);
	char text[16];
	int w = 0;

	if (!lead || n < 1) return;
	snprintf(text, sizeof text, "%d", n);
	zy_text_size(app, ZY_TEXT_SUPPORT, text, &w, NULL);
	zy_text(app, ZY_TEXT_SUPPORT, l->grid_x + FIELD_PAD + lead - NUM_GAP - w, y + h / 2 - ZY_TYPE_SUPPORT * 2 / 5,
	        app->look.theme.text_dim, text);
}

/* The line over the field and the line under it, dim, each with its number
 * and cut at its end */
static void around(zy_app *app, const zy_typing *typing, const struct lay *l)
{
	const int lead = lead_of(app, typing), x = l->grid_x + FIELD_PAD + lead, w = l->grid_w - 2 * FIELD_PAD - lead;
	char text[200];

	if (typing->above) {
		marked(typing->above, text, sizeof text);
		number(app, typing, l, l->above_y, CTX_H, typing->number - 1);
		if (*text) zy_text_fit(app, ZY_TEXT_META, x, l->above_y + CTX_H / 2 - ZY_TYPE_META * 2 / 5, w, app->look.theme.text_dim, text, ZY_FIT_ELLIPSIS);
	}
	if (typing->below) {
		marked(typing->below, text, sizeof text);
		number(app, typing, l, l->below_y, CTX_H, typing->number + 1);
		if (*text) zy_text_fit(app, ZY_TEXT_META, x, l->below_y + CTX_H / 2 - ZY_TYPE_META * 2 / 5, w, app->look.theme.text_dim, text, ZY_FIT_ELLIPSIS);
	}
}

static void field(zy_app *app, const zy_typing *typing, const struct lay *l, struct state *st)
{
	const zy_theme *t = &app->look.theme;
	const struct zy_pose *p = &app->pose;
	const int lead = lead_of(app, typing);
	const float mid = mid_of(app, l->field_y, FIELD_H), left = (float)zy_px(app, l->grid_x + FIELD_PAD + lead);
	const float room = (float)zy_px(app, l->grid_x + l->grid_w - FIELD_PAD) - left;
	const float caret_w = (float)(zy_px(app, CARET_W) < 1 ? 1 : zy_px(app, CARET_W)), caret_h = (float)zy_px(app, CARET_H);
	const bool clipped = SDL_RenderIsClipEnabled(app->renderer) == SDL_TRUE;
	const struct zy_line *line;
	char before[TEXT_MOST];
	SDL_Rect clip, inside;
	bool semibold;
	float caret = 0, whole = 0, off = 0;
	int px, w;

	box(app, l->grid_x, l->field_y, l->grid_w, FIELD_H, ZY_RADIUS_KEY, t->edge);
	box(app, l->grid_x + ZY_RULE, l->field_y + ZY_RULE, l->grid_w - 2 * ZY_RULE, FIELD_H - 2 * ZY_RULE,
	    ZY_RADIUS_KEY - ZY_RULE, t->ground);
	number(app, typing, l, l->field_y, FIELD_H, typing->number);
	px = zy__role_px(app, ZY_TEXT_MENU, &semibold);
	if (st->line) {
		/* A line of a file: its part around the place, with the marks for
		 * what no key types, and the caret where that part has the place */
		char part[SHOWN_MOST + 8];
		int at = 0, tries;

		window(app, st, px, semibold, room, caret_w);
		for (tries = 0; tries < 8; tries++) {
			shown(app, px, semibold, st, st->from, st->to, part, &at);
			if ((w = zy__prefix_width(app, px, semibold, part, (size_t)at)) < 0) w = 0;
			/* The part's own face may be wider than the one it was
			 * measured in a letter at a time: a character less of it */
			if ((float)w + caret_w <= room || st->from >= st->at) break;
			do st->from++;
			while (st->from < st->at && !starts_char(st->text[st->from]));
		}
		caret = (float)w;
		SDL_RenderGetClipRect(app->renderer, &clip);
		inside.x = (int)(left * p->k + p->ox);
		inside.y = (int)((float)zy_px(app, l->field_y) * p->k + p->oy);
		inside.w = (int)((room + caret_w) * p->k) + 1;
		inside.h = (int)((float)zy_px(app, FIELD_H) * p->k);
		SDL_RenderSetClipRect(app->renderer, &inside);
		if ((line = zy__line(app, px, semibold, false, part))) zy__line_put_mid(app, line, left, mid, t->text);
		SDL_RenderSetClipRect(app->renderer, clipped ? &clip : NULL);
		zy__round(app, (float)(int)(left + caret), mid - caret_h / 2, caret_w, caret_h, 0, 0, t->accent_ink);
		return;
	}
	memcpy(before, st->text, (size_t)st->at);
	before[st->at] = '\0';
	if ((w = zy__line_width(app, px, semibold, false, before, NULL)) > 0) caret = (float)w;
	if ((w = zy__line_width(app, px, semibold, false, st->text, NULL)) > 0) whole = (float)w;
	/* A text longer than its room moves left, as far as keeps the caret in */
	if (caret + caret_w > room) off = caret + caret_w - room;
	SDL_RenderGetClipRect(app->renderer, &clip);
	inside.x = (int)(left * p->k + p->ox);
	inside.y = (int)((float)zy_px(app, l->field_y) * p->k + p->oy);
	inside.w = (int)((room + caret_w) * p->k) + 1;
	inside.h = (int)((float)zy_px(app, FIELD_H) * p->k);
	SDL_RenderSetClipRect(app->renderer, &inside);
	if ((line = zy__line(app, px, semibold, false, st->text))) zy__line_put_mid(app, line, left - off, mid, t->text);
	/* What stands after it and is not the player's to type */
	if (typing->suffix && *typing->suffix && (line = zy__line(app, px, semibold, false, typing->suffix)))
		zy__line_put_mid(app, line, left - off + whole + caret_w, mid, t->text_dim);
	SDL_RenderSetClipRect(app->renderer, clipped ? &clip : NULL);
	zy__round(app, (float)(int)(left + caret - off), mid - caret_h / 2, caret_w, caret_h, 0, 0, t->accent_ink);
}

/* The space key's mark: a tray, open at its top */
static void space_mark(zy_app *app, float cx, float mid, zy_color c)
{
	const float w = (float)zy_px(app, 56), h = (float)zy_px(app, 16);
	const float line = (float)(zy_px(app, 4) < 1 ? 1 : zy_px(app, 4));
	const float x = (float)(int)(cx - w / 2), y = (float)(int)(mid - h / 2);

	zy__round(app, x, y, line, h, 0, 0, c);
	zy__round(app, x + w - line, y, line, h, 0, 0, c);
	zy__round(app, x, y + h - line, w, line, 0, 0, c);
}

/* The lines round `n` points of a mark `size` pixels across whose middle is
 * (cx, cy), each a stroke with round ends; `closed`: the last to the first
 * too. The points are parts of the mark's box, from its top left. */
static void strokes(zy_app *app, const float (*at)[2], int n, bool closed, float cx, float cy, float size, zy_color c)
{
	const float half = size * MARK_HALF, x0 = cx - size / 2, y0 = cy - size / 2;
	int i;

	for (i = 0; i < n; i++) zy__round(app, x0 + at[i][0] * size - half, y0 + at[i][1] * size - half, 2 * half, 2 * half, half, 0, c);
	for (i = 0; i < (closed ? n : n - 1); i++) {
		const float *a = at[i], *b = at[(i + 1) % n];
		const float ax = x0 + a[0] * size, ay = y0 + a[1] * size, bx = x0 + b[0] * size, by = y0 + b[1] * size;
		const float len = SDL_sqrtf((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
		const float nx = -(by - ay) / len * half, ny = (bx - ax) / len * half;
		const float bar[8] = { ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny, ax - nx, ay - ny };

		zy__poly(app, bar, 4, c);
	}
}

/* Shift's mark: an arrow up, its head as wide as the mark, hollow, or
 * filled while the capitals are on */
static void shift_mark(zy_app *app, float cx, float cy, float size, bool filled, zy_color c)
{
	static const float AT[7][2] = {
		{ 0.50f, 0.12f }, { 0.90f, 0.52f }, { 0.68f, 0.52f }, { 0.68f, 0.86f },
		{ 0.32f, 0.86f }, { 0.32f, 0.52f }, { 0.10f, 0.52f },
	};
	const float x0 = cx - size / 2, y0 = cy - size / 2;

	strokes(app, AT, 7, true, cx, cy, size, c);
	if (filled) {
		const float head[6] = { x0 + 0.50f * size, y0 + 0.12f * size, x0 + 0.90f * size, y0 + 0.52f * size, x0 + 0.10f * size, y0 + 0.52f * size };

		zy__poly(app, head, 3, c);
		zy__round(app, x0 + 0.32f * size, y0 + 0.50f * size, 0.36f * size, 0.36f * size, 0, 0, c);
	}
}

/* Delete's mark: a tag pointing left, where the letter goes, and a cross in
 * it */
static void delete_mark(zy_app *app, float cx, float cy, float size, zy_color c)
{
	static const float TAG[5][2] = { { 0.06f, 0.50f }, { 0.34f, 0.20f }, { 0.94f, 0.20f }, { 0.94f, 0.80f }, { 0.34f, 0.80f } };
	static const float DOWN[2][2] = { { 0.50f, 0.38f }, { 0.74f, 0.62f } }, UP[2][2] = { { 0.74f, 0.38f }, { 0.50f, 0.62f } };

	strokes(app, TAG, 5, true, cx, cy, size, c);
	strokes(app, DOWN, 2, false, cx, cy, size, c);
	strokes(app, UP, 2, false, cx, cy, size, c);
}

static void action_key(zy_app *app, const struct lay *l, const struct state *st, int a, Uint32 now)
{
	const zy_theme *t = &app->look.theme;
	const bool on = st->row == ACTIONS && st->col == a;
	const int x = l->act_x[a], w = l->act_w[a];
	const float mid = mid_of(app, l->act_y, KEY_H), size = (float)zy_px(app, ZY_HINT_GLYPH);
	const zy_color ink = on ? t->on_accent : a == ACT_SPACE && refused(st, ' ') ? t->text_dim : t->text;
	const char *label = act_label(app, a, st->layer);
	const struct zy_pose was = popped(app, st, ACTIONS, a, x, l->act_y, w, KEY_H, now);
	const bool marked = a == ACT_SHIFT || a == ACT_DELETE;
	float gw = 0, gh = 0, gap = (float)zy_px(app, ACT_GAP), lw, left;
	bool semibold;
	const int px = zy__role_px(app, ZY_TEXT_META, &semibold);

	box(app, x, l->act_y, w, KEY_H, ZY_RADIUS_KEY, on ? t->accent : t->raised);
	if (a == ACT_SPACE) {
		space_mark(app, (float)zy_px(app, x + w / 2), mid, ink);
		zy__pose_pop(app, was);
		return;
	}
	if (!zy__glyph_box(app, ACT_BUTTON[a], size, &gw, &gh)) gw = gap = 0;
	lw = marked ? (float)zy_px(app, ACT_MARK) : (float)zy__line_width(app, px, semibold, false, label, NULL);
	left = (float)(int)((float)zy_px(app, x + w / 2) - (gw + gap + lw) / 2 + 0.5f);
	if (gw > 0) zy__glyph_put(app, ACT_BUTTON[a], left, mid, size, false, on);
	if (a == ACT_SHIFT) {
		shift_mark(app, left + gw + gap + lw / 2, mid, lw, st->layer == CAPITALS, ink);
	} else if (a == ACT_DELETE) {
		delete_mark(app, left + gw + gap + lw / 2, mid, lw, ink);
	} else if (lw > 0) {
		const struct zy_line *line = zy__line(app, px, semibold, false, label);

		if (line) zy__line_put_mid(app, line, left + gw + gap, mid, ink);
	}
	zy__pose_pop(app, was);
}

/* The line under the keys: L1 and R1, and the button that leaves. For a
 * line of a file, which may be long, L2 and R2 are named with them: all
 * four move the place. */
static void quiet(zy_app *app, const struct lay *l, bool ends)
{
	const zy_color ink = app->look.theme.text_dim;
	const float size = (float)zy_px(app, ZY_HINT_GLYPH), gap = (float)zy_px(app, ZY_HINT_GAP);
	const float apart = (float)zy_px(app, ZY_HINTS_GAP), mid = mid_of(app, l->quiet_y, ZY_LINE_META);
	const char *cursor = zy__word(app, ZY_WORD_CURSOR), *cancel = zy__word(app, ZY_WORD_CANCEL);
	const struct zy_line *line;
	float l1 = 0, r1 = 0, l2 = 0, r2 = 0, se = 0, h, cw, xw, total, x;
	bool semibold;
	const int px = zy__role_px(app, ZY_TEXT_META, &semibold);

	zy__glyph_box(app, ZY_L1, size, &l1, &h);
	zy__glyph_box(app, ZY_R1, size, &r1, &h);
	zy__glyph_box(app, ZY_SELECT, size, &se, &h);
	if (ends) {
		zy__glyph_box(app, ZY_L2, size, &l2, &h);
		zy__glyph_box(app, ZY_R2, size, &r2, &h);
	}
	cw = (float)zy__line_width(app, px, semibold, false, cursor, NULL);
	xw = (float)zy__line_width(app, px, semibold, false, cancel, NULL);
	total = (l1 > 0 || r1 > 0 ? l1 + (l1 > 0 && r1 > 0 ? gap / 2 : 0) + r1 + (l2 > 0 ? gap / 2 + l2 : 0) +
	                              (r2 > 0 ? gap / 2 + r2 : 0) + gap + cw : 0) +
	        (se > 0 ? (l1 > 0 || r1 > 0 ? apart : 0) + se + gap + xw : 0);
	x = (float)(int)((float)zy_px(app, l->x + l->w / 2) - total / 2);
	if (l1 > 0 || r1 > 0) {
		if (l1 > 0) {
			zy__glyph_put(app, ZY_L1, x, mid, size, false, false);
			x += l1 + (r1 > 0 ? gap / 2 : 0);
		}
		if (r1 > 0) {
			zy__glyph_put(app, ZY_R1, x, mid, size, false, false);
			x += r1;
		}
		if (l2 > 0) {
			zy__glyph_put(app, ZY_L2, x + gap / 2, mid, size, false, false);
			x += gap / 2 + l2;
		}
		if (r2 > 0) {
			zy__glyph_put(app, ZY_R2, x + gap / 2, mid, size, false, false);
			x += gap / 2 + r2;
		}
		x += gap;
		if ((line = zy__line(app, px, semibold, false, cursor))) zy__line_put_mid(app, line, (float)(int)x, mid, ink);
		x += cw + apart;
	}
	if (se > 0) {
		zy__glyph_put(app, ZY_SELECT, x, mid, size, false, false);
		x += se + gap;
		if ((line = zy__line(app, px, semibold, false, cancel))) zy__line_put_mid(app, line, (float)(int)x, mid, ink);
	}
}

/* Why the text was not taken, in the quiet line's place: one line in the
 * warning's color, in the middle of the keys' width, cut where it is wider */
static void refusal(zy_app *app, const struct lay *l, const struct state *st, Uint32 now)
{
	const Uint32 since = now - st->refused_ms;
	const struct zy_pose was = zy__pose_push(app, 0, 0, 1, zy_ease(ZY_MS_QUICK_CURVE, (float)since / ZY_MS_QUICK));
	int w = 0;

	zy_text_size(app, ZY_TEXT_META, st->refused, &w, NULL);
	if (w > l->grid_w) w = l->grid_w;
	/* The quiet line's row: its capitals' middle is the row's */
	zy_text_fit(app, ZY_TEXT_META, l->grid_x + (l->grid_w - w) / 2, l->quiet_y + ZY_LINE_META / 2 - ZY_TYPE_META * 2 / 5, w,
	            app->look.theme.warning, st->refused, ZY_FIT_ELLIPSIS);
	zy__pose_pop(app, was);
}

static void panel(zy_app *app, const zy_typing *typing, const struct lay *l, struct state *st, Uint32 now)
{
	const zy_theme *t = &app->look.theme;
	const int pad = ZY_MENU_PAD;
	int row, col, a;

	box(app, l->x, l->y, l->w, l->h, ZY_RADIUS_PANEL, t->edge);
	box(app, l->x + ZY_FRAME, l->y + ZY_FRAME, l->w - 2 * ZY_FRAME, l->h - 2 * ZY_FRAME, ZY_RADIUS_PANEL - ZY_FRAME, t->surface);
	centered(app, ZY_TEXT_LABEL, false, typing->heading ? typing->heading : "", l->x + l->w / 2,
	         (float)zy_px(app, l->y + pad / 2) + (float)(zy__role_px(app, ZY_TEXT_LABEL, NULL) * 2 / 5), t->text_soft);
	box(app, l->x + pad, l->y + HEAD, l->w - 2 * pad, ZY_RULE, 0, t->edge);
	if (l->around) around(app, typing, l);
	field(app, typing, l, st);
	for (row = 0; row < ROWS; row++) {
		for (col = 0; col < COLS; col++) {
			const int x = l->grid_x + col * (l->key_w + KEY_GAP), y = l->grid_y + row * (KEY_H + KEY_GAP);
			const bool on = st->row == row && st->col == col;
			const char key[2] = { KEYS[st->layer][row][col], '\0' };
			const struct zy_pose was = popped(app, st, row, col, x, y, l->key_w, KEY_H, now);

			box(app, x, y, l->key_w, KEY_H, ZY_RADIUS_KEY, on ? t->accent : t->raised);
			/* In meta, which leaves a tail (g, y, q) room in its key */
			centered(app, ZY_TEXT_META, true, key, x + l->key_w / 2, mid_of(app, y, KEY_H),
			         on ? t->on_accent : refused(st, key[0]) ? t->text_dim : t->text_soft);
			zy__pose_pop(app, was);
		}
	}
	for (a = 0; a < ACTS; a++) action_key(app, l, st, a, now);
	if (st->refused[0]) refusal(app, l, st, now);
	else quiet(app, l, st->line);
}

/* The picture the renderer holds, as a texture; NULL where it cannot be read */
static SDL_Texture *picture(zy_app *app)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, app->screen.w, app->screen.h, 32, SDL_PIXELFORMAT_ARGB8888);
	SDL_Texture *t = NULL;

	if (s && SDL_RenderReadPixels(app->renderer, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0)
		t = SDL_CreateTextureFromSurface(app->renderer, s);
	if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
	if (s) SDL_FreeSurface(s);
	return t;
}

static void under(zy_app *app, SDL_Texture *frame)
{
	const zy_color g = app->look.theme.ground;

	if (frame) {
		SDL_RenderCopy(app->renderer, frame, NULL, NULL);
	} else {
		SDL_SetRenderDrawColor(app->renderer, g.r, g.g, g.b, 255);
		SDL_RenderClear(app->renderer);
	}
}

/* ---- The loop ---- */

/* What a button does, pressed or repeating; true when the text is done.
 * *left is set where the player leaves without it. */
static bool press(zy_app *app, struct state *st, const struct lay *l, zy_button_id b, bool repeat, Uint32 now, bool *left)
{
	/* Any press takes the refusal's line away: the player has read it */
	st->refused[0] = '\0';
	switch (b) {
	case ZY_UP:
	case ZY_DOWN:
	case ZY_LEFT:
	case ZY_RIGHT:
		step(st, l, b);
		st->a_on_delete = false;
		zy_sound(app, ZY_SOUND_MOVE);
		return false;
	case ZY_A:
		if (repeat) {
			/* Held, A repeats only delete, and only where it went down on it */
			if (st->a_on_delete && st->row == ACTIONS && st->col == ACT_DELETE) act(app, st, ACT_DELETE, now);
			return false;
		}
		st->a_on_delete = st->row == ACTIONS && st->col == ACT_DELETE;
		return accept(app, st, now);
	case ZY_B:
		/* On an empty field a press of B leaves; held from a text it
		 * only empties it */
		if (!st->len && !repeat) {
			*left = true;
			zy_sound(app, ZY_SOUND_BACK);
		} else if (st->len) {
			act(app, st, ACT_DELETE, now);
		}
		return false;
	case ZY_X: return repeat ? false : act(app, st, ACT_SHIFT, now);
	case ZY_Y: return repeat ? false : act(app, st, ACT_SYMBOLS, now);
	case ZY_L1:
	case ZY_R1:
		if (walk(st, b == ZY_L1 ? -1 : 1)) zy_sound(app, ZY_SOUND_MOVE);
		else if (!repeat) zy_sound(app, ZY_SOUND_EDGE);
		return false;
	case ZY_L2:
	case ZY_R2: {
		/* A line of a file: to its start, and to its end. Any other
		 * text has the system's keyboard's buttons, and these are none
		 * of them. */
		const int to = b == ZY_L2 ? 0 : st->len;

		if (repeat || !st->line) return false;
		zy_sound(app, to == st->at ? ZY_SOUND_EDGE : ZY_SOUND_MOVE);
		st->at = to;
		return false;
	}
	case ZY_START: return !repeat && act(app, st, ACT_DONE, now);
	case ZY_SELECT:
		if (!repeat) {
			*left = true;
			zy_sound(app, ZY_SOUND_BACK);
		}
		return false;
	default:
		return false;
	}
}

bool zy_type(zy_app *app, const zy_typing *typing)
{
	static struct state st;
	zy_event_type kept[ZY_LIFE];
	const bool clipped = app && app->renderer && SDL_RenderIsClipEnabled(app->renderer);
	bool done = false, left = false, cut = false;
	struct zy_modal modal;
	zy_screen screen;
	Uint32 t0, end_ms = 0;
	int nkept = 0, i;
	SDL_Texture *frame;
	SDL_Rect clip;
	Uint8 r, g, b, a;
	struct lay l;

	if (!zy__can_draw(app, "zy_type")) return false;
	if (!typing || !typing->text || typing->room < 2) {
		zy__fail("zy_type: no room for a text: zy_typing's text and its room, 2 bytes at the least");
		return false;
	}
	if ((typing->flags & ZY_TYPE_LINE) && ((typing->flags & ZY_TYPE_NAME) || (typing->suffix && *typing->suffix))) {
		zy__fail("zy_type: ZY_TYPE_LINE is a line of a text file: it is no name (ZY_TYPE_NAME) and has no suffix");
		return false;
	}
	memset(&st, 0, sizeof st);
	st.line = (typing->flags & ZY_TYPE_LINE) != 0;
	st.room = typing->room < (size_t)(st.line ? LINE_MOST : TEXT_MOST) ? (int)typing->room : st.line ? LINE_MOST : TEXT_MOST;
	st.most = typing->most > 0 ? typing->most : 0;
	st.name = (typing->flags & ZY_TYPE_NAME) != 0;
	st.refuse = typing->refuse ? typing->refuse : "";
	st.check = typing->check;
	st.with = typing->with;
	seed(&st, typing->start);
	if (st.line && st.over) {
		/* A line put back without its end is a line lost: no keyboard */
		zy__fail("zy_type: the line has %d bytes and the text has room for %d (ZY_TYPE_LINE_ROOM is %d at the most): "
		         "a line is never cut, so nothing was opened", (int)strlen(typing->start), st.room - 1, LINE_MOST - 1);
		memset(&st, 0, sizeof st);
		return false;
	}
	st.first = st.name && !st.len;
	st.layer = st.first ? CAPITALS : LETTERS;
	/* On q: the letters are what is typed first */
	st.row = 1;
	st.pop_row = st.pop_col = -1;
	/* The keyboard is made for the system's canvas, 1024 units wide at the
	 * least: on a narrower screen it is laid out and drawn in that canvas's
	 * smaller unit, whole, as the system's own is there */
	screen = zy__canvas_system(app);
	layout(app, typing, &l);
	app->screen = screen;
	zy__modal_open(app, &modal);
	app->keyboards++;
	SDL_GetRenderDrawColor(app->renderer, &r, &g, &b, &a);
	SDL_RenderGetClipRect(app->renderer, &clip);
	SDL_RenderSetClipRect(app->renderer, NULL);
	frame = picture(app);
	t0 = zy__ms(app);

	while (!cut) {
		const Uint32 now = zy__ms(app);
		float open, close = 0, k;
		struct zy_pose was;
		const char *script;
		zy_event ev;
		int script_n = 0;

		while (!cut && zy_poll(app, &ev)) {
			if (zy__modal_cut(app, ev.type)) {
				/* The app's to answer, and at once: the keyboard is over.
				 * A text the player said Done to is taken all the same:
				 * only its leaving is cut. */
				if (nkept < ZY_LIFE) kept[nkept++] = ev.type;
				cut = true;
			} else if (ev.type == ZY_EV_RESUME || ev.type == ZY_EV_CARD) {
				/* Not the keyboard's: the app's, after it */
				if (nkept < ZY_LIFE) kept[nkept++] = ev.type;
				if (ev.type == ZY_EV_RESUME) memset(st.down, 0, sizeof st.down);
			} else if (ev.type == ZY_EV_UP || ev.type == ZY_EV_DOWN) {
				for (i = 0; i < N_HELD; i++) {
					if (HELD[i] != ev.button) continue;
					st.down[i] = ev.type == ZY_EV_DOWN;
					st.since[i] = st.last[i] = now;
				}
				if (ev.type == ZY_EV_UP && ev.button == ZY_A) st.a_on_delete = false;
				if (ev.type != ZY_EV_DOWN) continue;
				/* A press while it leaves ends it at once */
				if (done || left) cut = true;
				else if (press(app, &st, &l, ev.button, false, now, &left)) done = true;
				if ((done || left) && !end_ms) end_ms = now ? now : 1;
			}
		}
		if (cut) break;
		/* A script's text for this keyboard, typed in this frame */
		if ((script = zy__keys_typed(app, &script_n)) && !done && !left) typed(app, &st, script, script_n);
		for (i = 0; i < N_HELD && !done && !left; i++) {
			if (!st.down[i] || now - st.since[i] < HOLD_MS || now - st.last[i] < REPEAT_MS) continue;
			st.last[i] = now;
			press(app, &st, &l, HELD[i], true, now, &left);
		}
		if (end_ms) {
			if (now - end_ms >= ZY_MS_EXIT) break;
			close = zy_ease(ZY_MS_EXIT_CURVE, (float)(now - end_ms) / ZY_MS_EXIT);
		}
		open = zy_ease(ZY_MS_MOVE_CURVE, (float)(now - t0) / ZY_MS_MOVE);
		k = open * (1 - close);

		under(app, frame);
		was = zy__pose_push(app, 0, 0, 1, k);
		zy__round(app, 0, 0, (float)app->screen.w, (float)app->screen.h, 0, 0, app->look.theme.scrim);
		zy__pose_pop(app, was);
		screen = zy__canvas_system(app);
		was = zy__pose_push(app, (float)zy_px(app, l.x + l.w / 2), (float)zy_px(app, l.y + l.h / 2),
		                    OPEN_FROM + (1 - OPEN_FROM) * k, k);
		panel(app, typing, &l, &st, now);
		zy__pose_pop(app, was);
		/* The pop-up line and the frame are the app's own canvas's */
		app->screen = screen;
		zy_present(app);
	}

	/* The renderer holds the app's frame again, and what it had set */
	under(app, frame);
	if (frame) SDL_DestroyTexture(frame);
	SDL_SetRenderDrawColor(app->renderer, r, g, b, a);
	if (clipped) SDL_RenderSetClipRect(app->renderer, &clip);
	/* The presses made in it go with it, and what the system said
	 * meanwhile is the app's next events, in the order it said them */
	zy__modal_close(app, &modal);
	app->keyboards--;
	for (i = nkept - 1; i >= 0; i--) zy__life_unpoll(app, kept[i]);
	if (done) memcpy(typing->text, st.text, (size_t)st.len + 1);
	/* What was typed is the app's now, or nobody's */
	memset(&st, 0, sizeof st);
	return done;
}

/* SPDX-License-Identifier: MIT */
/* Saves: settings and progress that are still there after a quit, a pause
 * and a start.
 *
 * A count, which is the progress, and two settings for how A counts. All
 * of it is one small file in the app's own folder (zy_save, zy_load), and
 * this is the whole of what an app has to get right about it:
 *
 *   - Load once, at the start. No frame waits for a file.
 *   - Save when the system says the app stops: at ZY_EV_PAUSE (MENU's menu
 *     over it, the lock; 100 ms later at the most it does not run) and at
 *     ZY_EV_QUIT (2 s to leave). And only when something changed since the
 *     last save: a write is whole or not at all, and it wears the card.
 *     The file counts its own writes, and the screen shows the number.
 *   - Say the format's version in the file. A save of an older version is
 *     read and brought up to this one. A save this version cannot read (a
 *     damaged one, or one a newer version of the app wrote) is never
 *     guessed at: the app starts clean, keeps that file's bytes beside the
 *     new save (save.unread), and says so once, in a notice.
 *
 * X is Details, with Reset Progress in it, which asks first. */
#include <SDL.h>
#include <zyper/zyper.h>
#include <zyper/tokens.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAVE_NAME    "save"
#define UNREAD_NAME  "save.unread"
/* The format this version writes. 1 had the count alone. */
#define SAVE_VERSION 2
#define COUNT_MOST   999999L

enum { ROW_COUNT, ROW_BY_TEN, ROW_DOWN, ROWS };
/* How the start found the save: read, read from an older version's
 * format, not there, not readable, written by a newer version, or there
 * with no copy of it made: then this run writes nothing over it */
enum { READ, OLDER, NONE, DAMAGED, NEWER, LEFT };

struct save {
	long count;           /* the progress */
	bool by_ten, down;    /* the settings */
	long writes;          /* how often this file was written */
};

/* A save too large for load's buffer, copied under the other name whole */
static bool keep_large(zy_app *app, size_t n)
{
	char *all = malloc(n);
	size_t got = 0;
	const bool kept = all && zy_load(app, SAVE_NAME, all, n, &got) && got == n && zy_save(app, UNREAD_NAME, all, n);

	free(all);
	return kept;
}

/* The save into *s, or a clean one, and which of the six it was. Every
 * line must be there and inside its rule, with nothing after the last. */
static int load(zy_app *app, struct save *s)
{
	char text[160];
	int version = 0, by_ten = 0, down = 0, end = 0, found = DAMAGED;
	long count = 0, writes = 0;
	size_t n;

	memset(s, 0, sizeof *s);
	if (!zy_load(app, SAVE_NAME, text, sizeof text - 1, &n)) {
		/* False with 0 bytes and nothing from zy_error: no file, a first
		 * start. With a sentence there: the file is on the card and did not
		 * read this time. It may read at the next start, so it is left. */
		if (!n) return zy_error()[0] ? LEFT : NONE;
		/* False with more: a file larger than any save of this app, which
		 * is damage. Kept like any other save that was not read. */
		return keep_large(app, n) ? DAMAGED : LEFT;
	}
	text[n] = '\0';
	if (sscanf(text, "saves %d\n", &version) == 1 && version > SAVE_VERSION) {
		found = NEWER;
	} else if (version == 1) {
		if (sscanf(text, "saves 1\ncount %ld\n%n", &count, &end) == 1 && (size_t)end == n) found = OLDER;
	} else if (version == SAVE_VERSION) {
		if (sscanf(text, "saves 2\ncount %ld\nby-ten %d\ndown %d\nwrites %ld\n%n", &count, &by_ten, &down, &writes, &end) == 4 &&
		    (size_t)end == n && (by_ten == 0 || by_ten == 1) && (down == 0 || down == 1) && writes >= 0)
			found = READ;
	}
	if (count < 0 || count > COUNT_MOST) found = DAMAGED;
	if (found != READ && found != OLDER) {
		/* Not read is not thrown away: its bytes are kept under another
		 * name, for the newer version that wrote it or for a look. Where
		 * that copy fails, the file itself stays the only one. */
		return zy_save(app, UNREAD_NAME, text, n) ? found : LEFT;
	}
	s->count = count;
	s->by_ten = by_ten;
	s->down = down;
	s->writes = writes;
	return found;
}

/* Written whole or not at all: a save cut short by the power leaves the
 * one that was there. False where it could not be written (zy_save has
 * said why on stderr): what changed still waits, for the next try. */
static bool save(zy_app *app, struct save *s)
{
	char text[160];
	const int n = snprintf(text, sizeof text, "saves %d\ncount %ld\nby-ten %d\ndown %d\nwrites %ld\n", SAVE_VERSION, s->count,
	                       s->by_ten, s->down, s->writes + 1);

	if (!zy_save(app, SAVE_NAME, text, (size_t)n)) return false;
	s->writes++;
	return true;
}

/* `pattern` with its "%s" replaced by `word`: a sentence from the words'
 * file is never handed to printf as its format */
static void filled(char *out, size_t n, const char *pattern, const char *word)
{
	const char *hole = strstr(pattern, "%s");

	if (!hole) snprintf(out, n, "%s", pattern);
	else snprintf(out, n, "%.*s%s%s", (int)(hole - pattern), pattern, word, hole + 2);
}

/* A row as a menu's: its name, and its value at the row's end */
static void row(zy_app *app, int i, int cursor, const char *name, const char *value)
{
	const zy_theme *t = zy_theme_of(app);
	const int w = zy_screen_of(app)->units_w, y = ZY_SPACE_5 + ZY_LINE_TITLE + ZY_SECTION + i * ZY_MENU_ROW;
	const int text_y = y + ZY_MENU_ROW / 2 - ZY_TYPE_MENU * 2 / 5;
	const bool on = i == cursor;
	int vw;

	if (on) zy_fill_round(app, ZY_MARGIN - ZY_SPACE_3, y, w - 2 * (ZY_MARGIN - ZY_SPACE_3), ZY_MENU_ROW, ZY_RADIUS_ROW, t->accent);
	zy_text(app, ZY_TEXT_MENU, ZY_MARGIN, text_y, on ? t->on_accent : t->text_soft, name);
	zy_text_size(app, ZY_TEXT_MENU, value, &vw, NULL);
	zy_text(app, ZY_TEXT_MENU, w - ZY_MARGIN - vw, text_y, on ? t->on_accent : t->text_dim, value);
}

static void draw(zy_app *app, const struct save *s, int cursor, bool changed)
{
	const zy_theme *t = zy_theme_of(app);
	const int w = zy_screen_of(app)->units_w, under = ZY_SPACE_5 + ZY_LINE_TITLE + ZY_SECTION + ROWS * ZY_MENU_ROW + ZY_SECTION;
	const zy_hint hint[] = {
		{ ZY_A, cursor == ROW_COUNT ? zy_tr(app, "count") : zy_tr(app, "change") },
		{ ZY_X, zy_details_word(app) },
	};
	const char *on = zy_tr(app, "on"), *off = zy_tr(app, "off");
	char number[32], line[160];
	int tw, h;

	SDL_SetRenderDrawColor(zy_renderer(app), t->ground.r, t->ground.g, t->ground.b, 255);
	SDL_RenderClear(zy_renderer(app));
	zy_statusbar(app);
	zy_text_size(app, ZY_TEXT_TITLE, zy_tr(app, "title"), &tw, NULL);
	zy_text(app, ZY_TEXT_TITLE, (w - tw) / 2, ZY_SPACE_5, t->text, zy_tr(app, "title"));

	snprintf(number, sizeof number, "%ld", s->count);
	row(app, ROW_COUNT, cursor, zy_tr(app, "row.count"), number);
	row(app, ROW_BY_TEN, cursor, zy_tr(app, "row.ten"), s->by_ten ? on : off);
	row(app, ROW_DOWN, cursor, zy_tr(app, "row.down"), s->down ? on : off);

	/* What a maker wants to see: whether a change waits, and how often
	 * the file was written */
	h = zy_text_box(app, ZY_TEXT_META, ZY_MARGIN, under, w - 2 * ZY_MARGIN, ZY_TEXT_LEFT, changed ? t->text : t->text_dim,
	                changed ? zy_tr(app, "waits") : zy_tr(app, "saved"));
	snprintf(number, sizeof number, "%ld", s->writes);
	filled(line, sizeof line, zy_tr(app, "writes"), number);
	zy_text_box(app, ZY_TEXT_META, ZY_MARGIN, under + h + ZY_RELATED, w - 2 * ZY_MARGIN, ZY_TEXT_LEFT, t->text_dim, line);
	zy_legend(app, hint, 2);
}

/* A on the row under the cursor: true when it changed anything */
static bool act(zy_app *app, struct save *s, int cursor)
{
	const long step = (s->by_ten ? 10 : 1) * (s->down ? -1 : 1);

	if (cursor == ROW_BY_TEN) s->by_ten = !s->by_ten;
	else if (cursor == ROW_DOWN) s->down = !s->down;
	else if (s->count + step < 0 || s->count + step > COUNT_MOST) {
		/* A step that cannot: nothing changed, and nothing is to save */
		zy_sound(app, ZY_SOUND_EDGE);
		return false;
	} else s->count += step;
	zy_sound(app, ZY_SOUND_ACCEPT);
	return true;
}

int main(int argc, char **argv)
{
	const zy_config config = { .api = 1, .title = "Saves" };
	zy_app *app = zy_open(&config);
	zy_scroll list = { .count = ROWS, .rows = ROWS };
	bool running = true, changed = false, details = false;
	struct save s;
	zy_event ev;
	int found;

	(void)argc;
	(void)argv;
	if (!app) return 1;
	found = load(app, &s);
	/* An older version's save is this version's from the next write on */
	if (found == OLDER) changed = true;
	/* A save that is on the card with no copy of it: nothing is written
	 * in this run, so it is there for the next start */
	const bool left = found == LEFT;

	while (running) {
		while (zy_poll(app, &ev)) {
			switch (ev.type) {
			case ZY_EV_PAUSE:
			case ZY_EV_QUIT:
				/* The two moments to save, and nothing to write where
				 * nothing changed. A save that failed keeps `changed`. */
				if (changed && !left && save(app, &s)) changed = false;
				if (ev.type == ZY_EV_QUIT) running = false;
				break;
			case ZY_EV_DOWN:
				if (ev.button == ZY_A && act(app, &s, list.cursor)) changed = true;
				if (ev.button == ZY_X) details = true;
				break;
			default:
				break;
			}
			if (zy_scroll_press(app, &list, &ev)) zy_sound(app, ZY_SOUND_MOVE);
		}
		if (zy_scroll_hold(app, &list)) zy_sound(app, ZY_SOUND_MOVE);
		draw(app, &s, list.cursor, changed);
		if (running && (found == DAMAGED || found == NEWER || found == LEFT)) {
			/* Said once, over the first frame: a notice, the question's
			 * panel with one answer. Once the player has read it the
			 * clean save is written, so the next start reads that and is
			 * quiet. Cut short by a pause or a quit it was not read:
			 * nothing is written, and it is said again, after the pause
			 * or at the next start. */
			const zy_question notice = {
				.heading = zy_tr(app, "unread.heading"),
				.words = found == NEWER ? zy_tr(app, "unread.newer") : found == LEFT ? zy_tr(app, "unread.left") : zy_tr(app, "unread.damaged"),
				.safe = zy_tr(app, "ok"),
			};

			if (zy_ask(app, &notice) != ZY_ANSWER_CUT) {
				if (!left) save(app, &s);
				found = READ;
			}
			draw(app, &s, list.cursor, changed);
		}
		if (details) {
			/* Over the frame just drawn. What cannot be undone is a row
			 * of Details, and asks before it does it. */
			const char *const rows[] = { zy_tr(app, "reset.heading") };
			const zy_details_menu menu = { .heading = zy_tr(app, "title"), .rows = rows, .n = 1 };
			const zy_question reset = {
				.heading = zy_tr(app, "reset.heading"),
				.words = zy_tr(app, "reset.words"),
				.safe = zy_tr(app, "cancel"),
				.other = zy_tr(app, "reset"),
				.loses = true,
			};

			details = false;
			if (zy_details(app, &menu) == 0 && zy_ask(app, &reset) == ZY_ANSWER_OTHER && s.count) {
				s.count = 0;
				changed = true;
			}
			draw(app, &s, list.cursor, changed);
		}
		zy_present(app);
	}
	zy_close(app);
	return 0;
}

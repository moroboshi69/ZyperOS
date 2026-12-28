/* SPDX-License-Identifier: MIT */
/* List and Details: a list, a page for each of its items, and Details.
 *
 * The shape most apps have. A list of items, here ten teas kept as plain
 * data in the program: Up and Down move the cursor as the system's lists
 * move (round on a press, to the end when held: zy_scroll), and the name
 * under the cursor slides where it is longer than its row. A opens the
 * item's page, B goes back, and X is Details, on the list and on the page:
 * the system's menu for the item. It has a row of the app's own with what
 * it is set to at its end (Tried, On or Off), and the system's Favorite
 * and Delete. A favorite wears a heart in the list, and is not deleted:
 * its Details has no Delete row, and a note under the rows says why. Delete
 * asks first, as the system asks, with the cursor on the answer that
 * changes nothing. A list with nothing left says so in whole sentences,
 * and its Details puts everything back.
 *
 * What the player did is kept in the app's own folder, one small file
 * written whole each time something changes: which items are favorites,
 * which were tried, which are gone, and where the cursor was. */
#include <SDL.h>
#include <zyper/zyper.h>
#include <zyper/tokens.h>

#include <stdio.h>
#include <string.h>

#define SAVE_NAME "list"
#define ITEMS     10
/* The heart's width, in units, and the room a row keeps for it */
#define HEART     32
#define HEART_ROOM (HEART + ZY_SPACE_3)

static const struct item {
	const char *name, *kind, *water, *time, *about;
} ITEM[ITEMS] = {
	{ "Sencha", "Green", "70 C", "1 min", "Steamed leaves, bright and grassy. The everyday green tea of Japan." },
	{ "Genmaicha with Roasted Rice and a Little Matcha", "Green", "80 C", "1 min",
	  "Green tea with roasted rice, some of it popped. Warm, like toast." },
	{ "Assam", "Black", "95 C", "4 min", "Strong and malty, from the plains of the Brahmaputra. It takes milk well." },
	{ "Darjeeling First Flush", "Black", "90 C", "3 min", "The first leaves of spring from the hills. Light, with a note of flowers." },
	{ "Lapsang Souchong, Smoked over Pine in the Wuyi Mountains", "Black", "95 C", "4 min",
	  "Dried over pine fires, and it tastes of them." },
	{ "Tieguanyin", "Oolong", "90 C", "2 min", "Rolled leaves that open in the pot. Sweet, between green and black." },
	{ "Silver Needle", "White", "80 C", "4 min", "Only the buds, picked for a few days each spring. Very soft." },
	{ "Shou Pu'er", "Dark", "100 C", "2 min", "Aged in pressed cakes. Dark and earthy, and good for many pots." },
	{ "Rooibos", "Herbal", "100 C", "6 min", "Not tea at all: a red bush from the Cederberg. No caffeine." },
	{ "Mint", "Herbal", "100 C", "5 min", "Fresh leaves or dried. Cooling, and good after a meal." },
};

struct state {
	bool favorite[ITEMS], tried[ITEMS], gone[ITEMS];
	int  shown[ITEMS], n;   /* the items still there, in the list's order */
	zy_scroll list;         /* the cursor and the window: rows of `shown` */
	int  open;              /* the item whose page is open; -1 on the list */
	int  top, plate_x;      /* the list's first row and its plate, in units */
};

/* The items that are still there, into the list */
static void list_fill(struct state *st)
{
	int i;

	st->n = 0;
	for (i = 0; i < ITEMS; i++)
		if (!st->gone[i]) st->shown[st->n++] = i;
	st->list.count = st->n;
}

/* The save is five lines of text. One that is not exactly that is not
 * read, and the list starts as new (examples/saves does this with care) */
static void load(zy_app *app, struct state *st)
{
	char text[128], fav[ITEMS + 2], tried[ITEMS + 2], gone[ITEMS + 2];
	int version, at, i;
	size_t n;

	if (!zy_load(app, SAVE_NAME, text, sizeof text - 1, &n)) return;
	text[n] = '\0';
	if (sscanf(text, "list %d\nat %d\nfavorite %11[01]\ntried %11[01]\ngone %11[01]\n", &version, &at, fav, tried, gone) != 5 ||
	    version != 2 || strlen(fav) != ITEMS || strlen(tried) != ITEMS || strlen(gone) != ITEMS)
		return;
	for (i = 0; i < ITEMS; i++) {
		st->favorite[i] = fav[i] == '1';
		st->tried[i] = tried[i] == '1';
		st->gone[i] = gone[i] == '1';
	}
	list_fill(st);
	for (i = 0; i < st->n; i++)
		if (st->shown[i] == at) st->list.cursor = i;
}

/* Whole or not at all (zy_save): a save cut short by the power leaves the
 * one that was there */
static void save(zy_app *app, const struct state *st)
{
	char text[128], fav[ITEMS + 1], tried[ITEMS + 1], gone[ITEMS + 1];
	int i, n;

	for (i = 0; i < ITEMS; i++) {
		fav[i] = st->favorite[i] ? '1' : '0';
		tried[i] = st->tried[i] ? '1' : '0';
		gone[i] = st->gone[i] ? '1' : '0';
	}
	fav[ITEMS] = tried[ITEMS] = gone[ITEMS] = '\0';
	n = snprintf(text, sizeof text, "list 2\nat %d\nfavorite %s\ntried %s\ngone %s\n", st->n ? st->shown[st->list.cursor] : 0, fav,
	             tried, gone);
	zy_save(app, SAVE_NAME, text, (size_t)n);
}

/* `pattern` with its "%s" replaced by `name`: a sentence from the words'
 * file is never handed to printf as its format */
static void named(char *out, size_t n, const char *pattern, const char *name)
{
	const char *hole = strstr(pattern, "%s");

	if (!hole) snprintf(out, n, "%s", pattern);
	else snprintf(out, n, "%.*s%s%s", (int)(hole - pattern), pattern, name, hole + 2);
}

/* A heart `HEART` units wide, its middle at (cx, cy): two discs and the
 * point under them */
static void heart(zy_app *app, int cx, int cy, zy_color color)
{
	const int r = HEART / 4;
	const float x = (float)cx, y = (float)cy - 0.125f * (float)r, k = (float)r;
	const float point[] = { x - 1.67f * k, y + 0.242f * k, x, y - 0.5f * k, x + 1.67f * k, y + 0.242f * k, x, y + 1.75f * k };

	zy_fill_round(app, cx - 2 * r, cy - r - r / 2 - r / 8, 2 * r, 2 * r, r, color);
	zy_fill_round(app, cx, cy - r - r / 2 - r / 8, 2 * r, 2 * r, r, color);
	zy_fill_poly(app, point, 4, color);
}

static void clear(zy_app *app)
{
	const zy_color g = zy_theme_of(app)->ground;

	SDL_SetRenderDrawColor(zy_renderer(app), g.r, g.g, g.b, 255);
	SDL_RenderClear(zy_renderer(app));
	/* The clock and the battery, where the system has them */
	zy_statusbar(app);
}

/* The list's keys, as the legend names them. X is named only where Details
 * has a row, which here is always: an item's, or the empty list's own. */
static int hints_of(zy_app *app, const struct state *st, zy_hint *hint)
{
	int n = 0;

	if (st->n) hint[n++] = (zy_hint){ ZY_A, zy_tr(app, "open") };
	hint[n++] = (zy_hint){ ZY_X, zy_details_word(app) };
	return n;
}

static void draw_list(zy_app *app, struct state *st)
{
	const zy_screen *scr = zy_screen_of(app);
	const zy_theme *t = zy_theme_of(app);
	const int w = scr->units_w, room = w - 2 * ZY_MARGIN;
	zy_hint hint[2];
	int tw, i, foot;

	clear(app);
	zy_text_size(app, ZY_TEXT_TITLE, zy_tr(app, "title"), &tw, NULL);
	zy_text(app, ZY_TEXT_TITLE, (w - tw) / 2, ZY_SPACE_5, t->text, zy_tr(app, "title"));
	foot = zy_legend(app, hint, hints_of(app, st, hint));
	if (!st->n) {
		/* Nothing to list is said in full, in the middle of the list's
		 * room, with what to do about it */
		char words[200];
		int h;

		named(words, sizeof words, zy_tr(app, "empty"), zy_button_label(app, ZY_X));
		h = zy_text_box(app, ZY_TEXT_MENU, ZY_MARGIN, 0, room, ZY_TEXT_CENTER | ZY_TEXT_MEASURE, t->text_soft, words);
		zy_text_box(app, ZY_TEXT_MENU, ZY_MARGIN, st->top + (foot - ZY_FOOT_GAP - st->top - h) / 2, room, ZY_TEXT_CENTER,
		            t->text_soft, words);
		return;
	}
	for (i = st->list.top; i < st->n && i < st->list.top + st->list.rows; i++) {
		const struct item *it = &ITEM[st->shown[i]];
		const bool on = i == st->list.cursor, fav = st->favorite[st->shown[i]];
		const int y = st->top + (i - st->list.top) * ZY_LIST_ROW, mid = y + ZY_LIST_ROW / 2;

		/* The row under the cursor is the accent's fill, its words the
		 * color that is read on it; a name too long for the row slides
		 * there and is cut on every other row */
		if (on) zy_fill_round(app, st->plate_x, y, w - 2 * st->plate_x, ZY_LIST_ROW, ZY_RADIUS_ROW, t->accent);
		zy_text_fit(app, ZY_TEXT_MENU, ZY_MARGIN, mid - ZY_TYPE_MENU * 2 / 5, room - (fav ? HEART_ROOM : 0),
		            on ? t->on_accent : t->text_soft, it->name, on ? ZY_FIT_SLIDE : ZY_FIT_ELLIPSIS);
		if (fav) heart(app, w - ZY_MARGIN - HEART / 2, mid, on ? t->on_accent : t->favorite);
	}
}

/* One fact of a page: its name, dim, and what it is beside it */
static int fact(zy_app *app, int y, const char *name, const char *value)
{
	const zy_theme *t = zy_theme_of(app);

	zy_text(app, ZY_TEXT_META, ZY_MARGIN, y, t->text_dim, name);
	zy_text(app, ZY_TEXT_META, ZY_MARGIN + 240, y, t->text, value);
	return y + ZY_LINE_META + ZY_RELATED;
}

static void draw_page(zy_app *app, const struct state *st)
{
	const zy_screen *scr = zy_screen_of(app);
	const zy_theme *t = zy_theme_of(app);
	const zy_hint hint[] = { { ZY_B, zy_tr(app, "back") }, { ZY_X, zy_details_word(app) } };
	const struct item *it = &ITEM[st->open];
	const bool fav = st->favorite[st->open];
	const int room = scr->units_w - 2 * ZY_MARGIN;
	int y = ZY_HEADER + ZY_SPACE_6;

	clear(app);
	/* The name is data: it slides where it is longer than the page */
	zy_text_fit(app, ZY_TEXT_TITLE, ZY_MARGIN, y, room - (fav ? HEART_ROOM : 0), t->text, it->name, ZY_FIT_SLIDE);
	if (fav) heart(app, scr->units_w - ZY_MARGIN - HEART / 2, y + ZY_TYPE_TITLE * 2 / 5, t->favorite);
	y += ZY_LINE_TITLE + ZY_SECTION;
	y = fact(app, y, zy_tr(app, "kind"), it->kind);
	y = fact(app, y, zy_tr(app, "water"), it->water);
	y = fact(app, y, zy_tr(app, "time"), it->time);
	y = fact(app, y, zy_tr(app, "tried"), st->tried[st->open] ? zy_tr(app, "on") : zy_tr(app, "off"));
	zy_text_box(app, ZY_TEXT_META, ZY_MARGIN, y + ZY_SECTION, room, ZY_TEXT_LEFT, t->text_soft, it->about);
	zy_legend(app, hint, 2);
}

static void draw(zy_app *app, struct state *st)
{
	if (st->open < 0) draw_list(app, st);
	else draw_page(app, st);
}

/* Details, for the item under the cursor or the one whose page is open; for
 * the list itself where nothing is left. Taking a row closes the menu and
 * does nothing else: what the row does is here. */
static void details(zy_app *app, struct state *st)
{
	const int it = st->open >= 0 ? st->open : st->n ? st->shown[st->list.cursor] : -1;
	/* The app's own row. An item's says what it is set to at its end, as
	 * Favorite says On or Off; the empty list's row has no value. */
	const char *const rows[] = { it >= 0 ? zy_tr(app, "tried") : zy_tr(app, "restore") };
	const char *const values[] = { it < 0 ? NULL : st->tried[it] ? zy_tr(app, "on") : zy_tr(app, "off") };
	zy_details_menu menu = { .heading = it >= 0 ? ITEM[it].name : zy_tr(app, "title"), .rows = rows, .n = 1, .values = values };
	char words[200];

	if (it >= 0 && st->favorite[it]) {
		/* A favorite is not deleted. Its menu has no Delete row, and the
		 * note under the rows says why a row the player may look for is
		 * not there, and what to do. */
		menu.flags = ZY_DETAILS_IS_FAVORITE;
		menu.note = zy_tr(app, "kept");
	} else if (it >= 0) {
		menu.flags = ZY_DETAILS_WITH_FAVORITE | ZY_DETAILS_WITH_DELETE;
	}
	switch (zy_details(app, &menu)) {
	case 0:
		if (it >= 0) {
			st->tried[it] = !st->tried[it];
			break;
		}
		memset(st->gone, 0, sizeof st->gone);
		zy_popup(app, zy_tr(app, "restored"));
		break;
	case ZY_DETAILS_FAVORITE:
		st->favorite[it] = !st->favorite[it];
		if (st->favorite[it]) zy_sound(app, ZY_SOUND_REWARD);
		break;
	case ZY_DETAILS_DELETE: {
		/* What takes something away is asked first. The cursor starts
		 * on the safe answer, which B gives too; cut short by a pause
		 * or a quit is no answer (ZY_ANSWER_CUT), and deletes nothing. */
		zy_question ask = { .heading = zy_tr(app, "delete.heading"), .words = words, .safe = zy_tr(app, "cancel"),
			            .other = zy_tr(app, "delete"), .loses = true };

		named(words, sizeof words, zy_tr(app, "delete.words"), ITEM[it].name);
		if (zy_ask(app, &ask) != ZY_ANSWER_OTHER) return;
		st->gone[it] = true;
		st->open = -1;
		zy_popup(app, zy_tr(app, "deleted"));
		break;
	}
	default:
		/* Closed, or cut short: nothing was chosen */
		return;
	}
	list_fill(st);
	zy_scroll_hold(app, &st->list);   /* the cursor back inside a shorter list */
	save(app, st);
}

int main(int argc, char **argv)
{
	const zy_config config = { .api = 1, .title = "List and Details" };
	zy_app *app = zy_open(&config);
	struct state st = { .open = -1 };
	bool running = true, asked_details = false;
	zy_hint hint[2];
	zy_event ev;

	(void)argc;
	(void)argv;
	if (!app) return 1;
	list_fill(&st);
	/* The list's room, asked of the parts around it: under the title, and
	 * over the legend, which is two rows high on a square screen */
	st.top = ZY_SPACE_5 + ZY_LINE_TITLE + ZY_SECTION;
	st.plate_x = ZY_MARGIN - ZY_SPACE_3;
	hint[0] = (zy_hint){ ZY_A, zy_tr(app, "open") };
	hint[1] = (zy_hint){ ZY_X, zy_details_word(app) };
	st.list.rows = (zy_legend_measure(app, hint, 2) - ZY_FOOT_GAP - st.top) / ZY_LIST_ROW;
	load(app, &st);

	while (running) {
		while (zy_poll(app, &ev)) {
			if (ev.type == ZY_EV_QUIT) running = false;
			/* The system stops the app in a moment: where the cursor is
			 * now is where the next start finds it */
			if (ev.type == ZY_EV_PAUSE) save(app, &st);
			/* The list's own moves: give it every event */
			if (st.open < 0 && zy_scroll_press(app, &st.list, &ev)) {
				zy_sound(app, ZY_SOUND_MOVE);
				continue;
			}
			if (ev.type != ZY_EV_DOWN) continue;
			if (ev.button == ZY_X) {
				asked_details = true;
			} else if (st.open < 0 && ev.button == ZY_A && st.n) {
				st.open = st.shown[st.list.cursor];
				zy_sound(app, ZY_SOUND_ACCEPT);
			} else if (st.open >= 0 && ev.button == ZY_B) {
				st.open = -1;
				zy_sound(app, ZY_SOUND_BACK);
			}
		}
		/* A direction held goes on, and stops at the list's end */
		if (st.open < 0 && zy_scroll_hold(app, &st.list)) zy_sound(app, ZY_SOUND_MOVE);
		draw(app, &st);
		if (asked_details) {
			/* Over the frame just drawn, in the place of its zy_present;
			 * then the frame again, with what the row did in it */
			asked_details = false;
			details(app, &st);
			draw(app, &st);
		}
		zy_present(app);
	}
	/* Where the cursor was, for the next start. Favorites and what is gone
	 * were saved as they changed. */
	save(app, &st);
	zy_close(app);
	return 0;
}

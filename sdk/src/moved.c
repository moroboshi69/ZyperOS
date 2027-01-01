/* SPDX-License-Identifier: MIT */
/* "This is there now": an app tells the system of a file or a folder it
 * moved or renamed on a card.
 *
 * The system knows a thing on a card by its path: a song's line in a
 * playlist or in the favorites, its plays, an album's picture, how far a
 * book or a video was played. An app that moves one says so here, right
 * after the move, and those follow it. No page and no question, and no
 * event: the app does not wait.
 *
 * What the call answers is "taken", never "true". The system takes each
 * pair by its form, keeps the list on the card, and proves the whole of it
 * once, after the app has ended: a pair whose new place is not there then,
 * or whose old place still is with nothing the list itself put there, is
 * left out, and the rest follows. So an app that says what it did loses
 * nothing, and one that says what it did not do changes nothing.
 *
 * Here: what the library judges at once, so the one who writes the app
 * hears of a wrong call where it is made. On a computer there is no
 * system to tell, and the call says only whether it would be taken. */
#include "internal.h"

#include <errno.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

/* What a path is for a move, as the system's own rule answers it
 * (src/movedlist.h): a place of a card that the app writes; one where no
 * app can have moved a thing from or to (under no card, a folder the
 * system keeps from an app's writes), so the move never was and the
 * system's list lacks nothing by it; or a place an app CAN write that the
 * system cannot follow (a hidden name on the way, a name or a length it
 * does not take), so a move there is a hole in the list. */
enum place { PLACE_OK, PLACE_CANNOT, PLACE_UNHEARD };

/* `path` under the card at `top`: which of the three, by its form alone
 * (zy_card_top_kind, zy_card_in_kind) */
static enum place place(zy_app *app, const char *path, const char *top)
{
	const size_t n = top ? strlen(top) : 0;
	char first[256] = "", second[256] = "";
	bool unheard = false;
	zy_card_top whose;
	const char *p;
	int step;

	if (!n || strncmp(path, top, n) != 0) return PLACE_CANNOT;
	p = path + n;
	if (top[n - 1] != '/') {
		if (*p != '/') return PLACE_CANNOT;
		p++;
	}
	/* The card's own top is no file and no folder of it */
	if (!*p) return PLACE_CANNOT;
	if (strlen(p) > 511) unheard = true;
	for (step = 0; *p; step++) {
		const size_t len = strcspn(p, "/");

		/* A name the system does not take, or does not show: an app can
		 * make such a move all the same */
		if (!len || len > 255 || p[0] == '.' || p[len - 1] == ' ' || p[len - 1] == '.' || memchr(p, '\\', len)) unheard = true;
		if (step < 2 && len < sizeof first) {
			char *name = step ? second : first;

			memcpy(name, p, len);
			name[len] = '\0';
		}
		p += len;
		if (*p == '/' && !p[1]) unheard = true;
		if (*p == '/') p++;
	}
	/* Whose the place is decides first: a place an app does not write is
	 * no move's, whatever its name is like */
	whose = zy_card_top_kind(app, first);
	if (whose != ZY_TOP_OPEN && whose != ZY_TOP_GAMES) return PLACE_CANNOT;
	/* What the system writes at a card's top under its own name, and the
	 * launcher's own save states: no app's to name, as for a send */
	if (strncasecmp(first, "zyperos-", 8) == 0 || strcasecmp(first, "Save States") == 0) return PLACE_CANNOT;
	/* A name at the card's top itself: only one that is nobody's, which is
	 * what the system renames for an app. Never a games root, a folder the
	 * system makes for the player's files, a computer's own (zy_card_own). */
	if (step < 2) return zy_card_own(app, first) ? PLACE_CANNOT : unheard ? PLACE_UNHEARD : PLACE_OK;
	/* A games root is read only at its own top: only what is in a folder
	 * of it is an app's to move */
	if (whose == ZY_TOP_GAMES && step < 3) return PLACE_CANNOT;
	if (zy_card_in_kind(app, first, second) != ZY_IN_PLAIN) return PLACE_CANNOT;
	return unheard ? PLACE_UNHEARD : PLACE_OK;
}

static enum place on_a_card(zy_app *app, const char *path)
{
	const enum place one = place(app, path, zy_dir(app, ZY_DIR_CARD));

	return one != PLACE_CANNOT ? one : place(app, path, zy_dir(app, ZY_DIR_CARD2));
}

bool zy_moved(zy_app *app, const char *from, const char *to)
{
	enum place was, is;
	struct stat st;
	bool there;

	if (!app) return false;
	if (!zy_allowed(app, "card")) {
		zy__refuse("zy_moved: the app is not allowed the card (asks card in its manifest, and the player's yes)");
		return false;
	}
	if (!from || !to) {
		zy__refuse("zy_moved: a move names two places");
		return false;
	}
	if (strcmp(from, to) == 0) {
		zy__refuse("zy_moved: the old place and the new one are the same");
		return false;
	}
	there = lstat(to, &st) == 0 && (S_ISREG(st.st_mode) || S_ISDIR(st.st_mode));
	was = on_a_card(app, from);
	is = on_a_card(app, to);
	if (was != PLACE_OK || is != PLACE_OK) {
		/* A place where no app moves a thing from or to: the move never
		 * was (a file brought to the card from the app's own folder is a
		 * new thing there, not a moved one), and nothing is told. Two
		 * places an app writes, and one of them the system cannot follow
		 * (a hidden folder): with something at the new place that is a
		 * move that was made, a hole in the system's list of this run's
		 * moves, and it must know. */
		if (there && was != PLACE_CANNOT && is != PLACE_CANNOT) zy__card_move_missing(app);
		zy__refuse("zy_moved: a move names two places of a card that an app writes, each under zy_dir(app, ZY_DIR_CARD) or "
		           "ZY_DIR_CARD2: none of the system's folders, no hidden name, no step back");
		return false;
	}
	if (!there) {
		zy__refuse("zy_moved: no file and no folder is at the new place: say a move right after it is made");
		return false;
	}
	/* From here the move is one that was made: where it cannot be said,
	 * the system is told that one is missing (zy__card_moved) */
	return zy__card_moved(app, from, to, S_ISDIR(st.st_mode));
}

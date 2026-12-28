/* SPDX-License-Identifier: MIT */
/* cards.c: where the cards are, how much room each has, which folders are
 * ZyperOS's own, and what the system changes on a card for the app.
 *
 * Everything Files knows about the cards is in this file, and all of it is
 * the SDK's to say. An app that is allowed the card (`asks card` in its
 * manifest) has:
 *
 *   cards_path     zy_dir: the system card's top (ZY_DIR_CARD), and the
 *                  second card's (ZY_DIR_CARD2) while it is in
 *   cards_room     zy_card_room: a card's whole size and its free room
 *   cards_changed  what the event ZY_EV_CARD means: the second card went
 *                  in or came out
 *   cards_own      zy_card_own: a name at a card's top that is ZyperOS's
 *   cards_never    zy_card_top_kind: a name there that is the system's own,
 *                  with nothing of the player's to show
 *   cards_hidden   zy_card_litter: a name there that a computer left
 *   cards_bios_at  zy_card_bios_dir: which folder is the system's Bios
 *
 * Not all of a card is an app's to write. The system decides which folder
 * is kept, and Files asks it each time (cards_locked): a write there fails
 * with the error of a read-only place. No list of those folders is here.
 *
 * A card's top and the Bios folder are kept too, and what is done there is
 * asked of the system (zy_card_top_make, _rename, _remove; zy_card_bios_put,
 * _remove). None of those calls waits for the card: each returns a number,
 * and what became of it comes later as an event. The five calls here ask,
 * and then let the app's frames go on until the answer is there
 * (files_card_wait), so what calls them reads as one step after another.
 *
 * On a computer the SDK has a stand-in for the cards beside the program
 * (under `zyper run`, in the app's build folder), and does the same work
 * there by the same rules: nothing here knows which of the two it is. */
#include "files.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

/* Whether the second card was in when this was last asked */
static bool second_in;

static zy_dir_id dir_of(int which)
{
	return which == CARD_SECOND ? ZY_DIR_CARD2 : ZY_DIR_CARD;
}

const char *cards_path(zy_app *app, int which)
{
	if (which < 0 || which >= CARDS) return NULL;
	/* Each card's place is the SDK's to say, each time: the second one is
	 * there only while it is in */
	return zy_dir(app, dir_of(which));
}

const char *cards_name(int which)
{
	return which == CARD_SECOND ? "card.second" : "card.system";
}

bool cards_room(zy_app *app, int which, long long *total, long long *room)
{
	unsigned long long all = 0, left = 0;

	if (total) *total = 0;
	if (room) *room = 0;
	if (!cards_path(app, which) || !zy_card_room(app, dir_of(which), &all, &left)) return false;
	if (total) *total = (long long)all;
	if (room) *room = (long long)left;
	return true;
}

void cards_open(zy_app *app)
{
	second_in = zy_dir(app, ZY_DIR_CARD2) != NULL;
}

bool cards_changed(zy_app *app)
{
	/* Asked when the system says the second card went in or came out
	 * (ZY_EV_CARD), and at no other time */
	const bool in = zy_dir(app, ZY_DIR_CARD2) != NULL;

	if (in == second_in) return false;
	second_in = in;
	return true;
}

/* A card takes "Roms" and "roms" as one name */
static bool is_name(const char *name, const char *one)
{
	return !strcasecmp(name, one);
}

bool cards_never(zy_app *app, bool top, const char *name, bool folder)
{
	/* What a job writes under before a file has its name (fops.h) */
	if (!strncmp(name, FOP_PART_PREFIX, strlen(FOP_PART_PREFIX))) return true;
	/* ...and a file's second name, put aside so that nothing touches it */
	if (fop_kept(name)) return true;
	/* The system's own folders at a card's top, which an app is given
	 * empty: there is nothing of the player's in them to show. The system
	 * says which they are. */
	return top && folder && zy_card_top_kind(app, name) == ZY_TOP_HIDDEN;
}

bool cards_hidden(zy_app *app, bool top, const char *name)
{
	/* Dot files, and what a computer leaves at a card's top, which the
	 * system names (Windows's System Volume Information) */
	return name[0] == '.' || (top && zy_card_litter(app, name));
}

bool cards_bios_at(zy_app *app, int which, const char *top_name)
{
	/* The system says where its folder of BIOS files is, as the card
	 * spells it: no name of it is written here */
	const char *bios = which == CARD_SYSTEM ? zy_card_bios_dir(app) : NULL, *top = cards_path(app, CARD_SYSTEM);
	size_t n;

	if (!bios || !top) return false;
	n = strlen(top);
	return !strncmp(bios, top, n) && bios[n] == '/' && !strcmp(bios + n + 1, top_name);
}

bool cards_locked(const char *dir)
{
	return access(dir, W_OK) && (errno == EROFS || errno == EACCES);
}

bool cards_own(zy_app *app, const char *name)
{
	return zy_card_own(app, name);
}

/* ---- What the system changes ---- */

/* The system's answer, as the app tells its player of it (card_words) */
static card_err of_result(zy_card_result result)
{
	switch (result) {
	case ZY_CARD_DONE: return CARD_OK;
	case ZY_CARD_OWN: return CARD_KEPT;
	case ZY_CARD_BAD_NAME: return CARD_NAME;
	case ZY_CARD_EXISTS: return CARD_EXISTS;
	case ZY_CARD_NOT_EMPTY: return CARD_NOT_EMPTY;
	case ZY_CARD_NOT_BIOS: return CARD_UNKNOWN;
	case ZY_CARD_TOO_LARGE: return CARD_LARGE;
	case ZY_CARD_NO_ROOM: return CARD_FULL;
	case ZY_CARD_NO_SOURCE: return CARD_SOURCE;
	case ZY_CARD_NOT_THERE:
	case ZY_CARD_GONE: return CARD_GONE;
	/* A link at the top or in Bios, a change the card refused, an app
	 * with no card, and a second change asked while one is at work, which
	 * is never asked here */
	case ZY_CARD_NOT_PLAIN:
	case ZY_CARD_BUSY:
	case ZY_CARD_FAILED:
	case ZY_CARD_NOT_ALLOWED: break;
	}
	return CARD_FAILED;
}

card_err cards_top_check(zy_app *app, int which, const char *name, const char *from)
{
	/* The system's own rule and its own look at the card, with nothing
	 * asked and nothing changed: what a new folder of this name would be
	 * told, or a rename of `from` to it */
	return of_result(from ? zy_card_top_check_rename(app, dir_of(which), from, name) : zy_card_top_check(app, dir_of(which), name));
}

/* What became of the change asked as `id`: 0 is one the library refused at
 * once, with nothing asked */
static card_err asked(files *f, unsigned id)
{
	bool cut = false;
	zy_card_result result;

	if (!id) return of_result(zy_card_refused(f->app));
	result = files_card_wait(f, id, &cut);
	return cut ? CARD_CUT : of_result(result);
}

card_err cards_top_make(files *f, int which, const char *name)
{
	if (f->leave) return CARD_CUT;
	return asked(f, zy_card_top_make(f->app, dir_of(which), name));
}

card_err cards_top_rename(files *f, int which, const char *from, const char *to)
{
	if (f->leave) return CARD_CUT;
	return asked(f, zy_card_top_rename(f->app, dir_of(which), from, to));
}

card_err cards_top_remove(files *f, int which, const char *name)
{
	if (f->leave) return CARD_CUT;
	return asked(f, zy_card_top_remove(f->app, dir_of(which), name));
}

/* ---- Bios ----
 *
 * The system card's Bios folder stays a read-only place to an app: some
 * files in it are programs the system runs. An app adds and removes one
 * thing there, through the system: a BIOS file a system lists, by its name
 * in any capitals, never a program, never a link. `name` is the file's
 * path under Bios: a file name, or one folder and a file name. */

bool cards_bios_known(zy_app *app, const char *name, char *system, size_t room)
{
	const char *is = NULL;
	const bool known = zy_card_bios_known(app, name, &is);

	if (room) snprintf(system, room, "%s", known && is ? is : "");
	return known;
}

bool cards_bios_has(zy_app *app, const char *name)
{
	const char *listed;
	bool on_card;

	for (int i = 0; zy_card_bios_list(app, i, &listed, NULL, &on_card); i++)
		if (is_name(listed, name)) return on_card;
	return false;
}

card_err cards_bios_put(files *f, const char *from, const char *name, bool replace)
{
	if (f->leave) return CARD_CUT;
	return asked(f, zy_card_bios_put(f->app, from, name, replace));
}

card_err cards_bios_remove(files *f, const char *name)
{
	if (f->leave) return CARD_CUT;
	return asked(f, zy_card_bios_remove(f->app, name));
}

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MOVEDKEEP_H
#define ZYPEROS_MOVEDKEEP_H

/* "These files moved" at an app's keeper (tools/zyapp.c): from the app's
 * two records for a pair to a line of the list on the system card
 * (src/movedlist.h, which says the whole way, why the keeper looks at no
 * file, and what makes a list whole).
 *
 * The app writes where a thing was (CARDASK_MOVED_FROM) and then where it
 * is and what it is (CARDASK_MOVED), with one number. Neither is answered:
 * the app does not wait, and what it hears from its own call is "taken",
 * never "true". A pair with a place of no card, or one an app's box does
 * not let it write, is not written, and counted (`refused`): an app cannot
 * have made that move, and the list lacks nothing by it.
 *
 * The list is opened at the first pair, each folder on the way from the
 * card's top and the file itself never through a link, and written at its
 * end, behind the runs the launcher did not read yet. This run's HEAD goes
 * first, with a new id; where a cut left half a line before it, a line
 * break goes before the head. Its END, with the count of its lines, is
 * written by movedkeep_end, which the caller calls when the app has ended
 * AND ITS PIPE IS READ EMPTY: a run with its end says "every move this
 * app said is here".
 *
 * Where the keeper knows that a move was said and is not kept, it writes
 * NOT WHOLE, once a run, and the launcher says nothing of that list: past
 * MOVEDLIST_MOST lines of a run, or on a list that is long already (the
 * rest is dropped, and the app runs on); a record lost on the way (a second
 * with no first, a first with no second, also at the run's end); a move
 * that an app can have made and no line can hold (through a hidden folder,
 * to a second card that has just left); a move that the app's library
 * could not say (it says so with a first record whose first text is "!").
 * A write the card refused ends the run's writing, with no end.
 *
 * The list is put on the card ONCE, at the run's end, and never between
 * two reads of the app's pipe: a busy card takes its time over that, and
 * an app that says many moves in a row must not find its pipe full
 * meanwhile, which would cost it all of them. Nothing is lost by it: a run
 * that a power cut ends has no end, and says nothing either way. */

#include "cardask.h"
#include "movedlist.h"

#include <stdbool.h>
#include <stdint.h>

struct movedkeep {
	const char *root[2];  /* the two cards' tops as the system has them; [1] NULL with no second card in */
	int fd;               /* the list; -1 while not open, and after a write the card refused */
	bool tried;           /* its opening was tried */
	int dir_fd;           /* the list's folder, open where the list was made here: put on the card at the end */
	bool full;            /* the list was long already: this run writes no pair */
	bool marked;          /* this run's "not whole" is written */
	bool no_end;          /* the keeper ends before the app: no end is written */
	char id[MOVEDLIST_ID];  /* this run's id */
	bool has_from;
	uint32_t from_id;
	char from[CARDASK_B_ROOM];
	int syncs;            /* how often the list was put on the card: once, at the run's end */
	int lines;            /* pairs written */
	int refused;          /* pairs that are no move an app can have made, and the same place twice */
	int dropped;          /* pairs past the most, and pairs with no list to write to */
	int lost;             /* moves that were made and are not in the list: a record lost, a move no line can hold, one the library could not say */
};

void movedkeep_init(struct movedkeep *k);
/* The app has ended and its pipe is read empty: the run's end is written,
 * the list put on the card and closed. False where the card would not
 * take it: the list may not be whole there, which its reader finds by the
 * run's end and count. */
bool movedkeep_end(struct movedkeep *k);
/* The keeper ends while the app may still run: this run gets no end */
void movedkeep_no_end(struct movedkeep *k);

/* A record of the app's. False: not a move's, the caller's own to deal
 * with. True: dealt with here; there is nothing to answer. */
bool movedkeep_asked(struct movedkeep *k, const struct cardask *ask);

#endif

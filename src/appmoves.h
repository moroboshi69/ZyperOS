/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_APPMOVES_H
#define ZYPEROS_APPMOVES_H

#include "movedlist.h"

#include <stdbool.h>

/* An app's moves, said to the system: the launcher's work with the list
 * that the app's keeper wrote (src/movedlist.h), by the order that header
 * gives, through "this path is now that path" (src/pathmove.h).
 *
 * WHO CALLS IT, AND WHEN. Only the launcher itself, once at its start,
 * after the system's call is ready (its note's place, its cards, its
 * listeners, pm_recover): an app's end is a start of the launcher, which
 * was not running while the app was. The launcher that is started over a
 * running app, for its menu or for the folder picker, never calls it: the
 * app's keeper has the list open.
 *
 * IN THREE STEPS, so that the caller can draw between them:
 *
 *   appmoves_begin   reads the list and folds it. Nothing of the card is
 *                    changed by it but the count of the starts.
 *   appmoves_prove   proves the go against the card, has the system's
 *                    call write its note with the whole go in its parts
 *                    and the runs' ids, and takes the list away. No
 *                    listener has heard anything yet. Its time grows with
 *                    the go (the proof reads folders), so a caller shows
 *                    its wait first for a go above APPMOVES_WAIT_ABOVE
 *                    moves (appmoves_count).
 *   appmoves_say     says one part to the listeners, a part a call: the
 *                    caller calls it once a frame for as long as it
 *                    answers APPMOVES_SAY.
 *
 * Each answers what is next. A caller that does not draw runs them in a
 * row (appmoves_all).
 *
 * WHAT IS NEVER SAID. A list that is not whole (a run with no end, a
 * broken line, "not whole" from the keeper) is taken away with no go; so
 * is one that the launcher began APPMOVES_TRIES times and never finished,
 * since a list that breaks its reading must not do so at every start. A
 * run whose id the system's note has was said, and is not read again. Each
 * of these writes a line to the log.
 *
 * AN ID IN THE NOTE is this caller's alone, and is of a list: with the
 * list gone, every id is taken out of the note.
 *
 * Pure: files, the fold, the proof and the system's call. No SDL, no
 * database. tools/appmoves-check.c holds it, with the real call under it. */

#define APPMOVES_TRIES       3
#define APPMOVES_TRIES_FILE  MOVEDLIST_FILE ".tries"
#define APPMOVES_WAIT_ABOVE  MOVEDFOLD_PART

enum appmoves_next {
	APPMOVES_NOTHING,   /* done: nothing more to call */
	APPMOVES_PROVE,     /* a go is folded: appmoves_prove */
	APPMOVES_SAY,       /* goes are written down: appmoves_say, once a frame */
};

struct appmoves {
	char card[MOVEDLIST_PATH], card2[MOVEDLIST_PATH];
	bool has2;
	struct movedfold fold;
	struct movedlist_read said;
};

/* `card` is the system card's top; `card2` the second card's, NULL or ""
 * with none in. Both as the system's call has them (pm_root). */
enum appmoves_next appmoves_begin(struct appmoves *m, const char *card, const char *card2);
/* The moves of the folded go, between appmoves_begin and appmoves_prove */
int appmoves_count(const struct appmoves *m);
enum appmoves_next appmoves_prove(struct appmoves *m);
enum appmoves_next appmoves_say(void);
/* All of it at once, for a caller that draws nothing meanwhile */
void appmoves_all(const char *card, const char *card2);

#endif

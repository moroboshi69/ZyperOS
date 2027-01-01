/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_CORESAVE_H
#define ZYPEROS_CORESAVE_H

/* The files a game's core keeps itself, on Two Saves (DESIGN.md 11.83).
 *
 * An arcade game's settings memory and high scores are not in <game>.srm: its
 * core writes them in a folder of its own in Saves/ (src/saveone.h has which).
 * Two handhelds that played the game apart have two versions of them as of its
 * save, and the version picked is one version in all of them: this says what
 * the two are for the question, and takes the one picked.
 *
 * Asked about by their own only where a settings memory or a score differs:
 * buttons and options alone go along with a pick, and are no question. What
 * can't be told apart (a third handheld, two copies of one file) stays as it
 * is, with a line in the log. A memory card that every game of a core shares
 * is no game's, and is in none of this.
 *
 * `saves` is the card's Saves/. POSIX only, no SDL: tools/syncpick-check.c
 * holds it through src/syncd.h. */

#include <stdbool.h>
#include <time.h>

#include "saveone.h"
#include "syncconfl.h"

#define CORESAVE_FILES 6

/* One version of a game's core files, as the question showed it. Zeroed: the
 * game has none that differ */
typedef struct {
	int n;
	saveone save;
	struct {
		char rel[SAVEONE_REL];    /* the file under its own name, in the core's folder */
		char keep[SAVEONE_REL];   /* the name it has now: that, or a conflict copy's */
		syncconfl_mark is;
	} f[CORESAVE_FILES];
	long long bytes;              /* both versions together: about what a pick writes */
} coresave;

typedef struct {
	coresave files;
	char by[8];                   /* its handheld ("" not known) */
	time_t when;                  /* its newest file that differs */
	bool asks;                    /* more than buttons and options differ */
} coresave_version;

/* The two versions of the core files of a game: `tag` its system's, `file` as
 * the shelf has it, `stem` its save's name, `s` who played it. 2: both in
 * `out`. 1: there are conflict copies, and what they are is not known. 0: none.
 * -1: an earlier pick of this game's can't be ended. While another game's
 * can't, none is taken in that folder, and this is 1. */
int coresave_find(const char *saves, const char *tag, const char *file, const char *stem,
                  const syncconfl_session *s, int ns, coresave_version out[2]);

/* Each file is the one the question showed still, by length and time */
bool coresave_there(const char *saves, const coresave *c);
/* That version is the game's now, the other one's files in the core folder's
 * older copies. False when a file changed since the question (nothing moved),
 * or the card refused: coresave_end tries the rest again */
bool coresave_take(const char *saves, const coresave *c);
/* That version is the game's at this moment; true with none that differ */
bool coresave_is(const char *saves, const coresave *c);

/* Every pick the power cut off, ended: before Syncthing looks at the folders */
void coresave_end(const char *saves);

#endif

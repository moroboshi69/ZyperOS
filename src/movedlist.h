/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MOVEDLIST_H
#define ZYPEROS_MOVEDLIST_H

/* "These files moved", from an app's word to the system's one go: the list
 * between the two.
 *
 * An app says each move as it makes it (zy_moved). Its keeper, outside the
 * box, takes each pair BY ITS FORM ALONE: both paths are places of a card
 * as the app has them, by the rules of a path an app may name at all
 * (src/sendask.h's sendask_map: under a card's top, never a folder of the
 * system's, never a dot name, no step back) and, more than that, places
 * the app's box lets it WRITE (src/cardown.h): never a folder the system
 * runs programs from, which an app reads and cannot have moved a thing out
 * of or into. It looks at no file: the app has moved on by the time its
 * word is read, so a look then says nothing true of a swap or a chain. It
 * turns the pair into real paths and writes it to the list, a line a pair,
 * ON THE SYSTEM CARD.
 *
 * The launcher reads the list when the app has ended, and at any start
 * that finds one: it folds it (src/movedfold.h) and PROVES THE GO, once:
 *
 *   - Each folded pair is judged by its form again: a fold makes paths no
 *     line had, and the list is a file of a card, which other hands write.
 *   - A pair's last place is there, walked with no link gone through, and
 *     is what the move said: a file for a file, a folder for a folder.
 *   - Its first place is gone, or a true file or folder that the go itself
 *     filled again (movedfold_filled). A first place that its folder lists
 *     in other capitals is the thing under that spelling, and the question
 *     is what filled that: a change of capitals alone is a move.
 *
 * A pair that fails is left out, and the others are said. One that fails
 * while a folder's pair that stays would carry its first place becomes a
 * shield there (its two places the same), so the folder does not take
 * what is kept for that place to a place the thing never had. The proof
 * reads each folder once and walks to each pair's two places once, and
 * the fold and the proof are bounded by the list's most, so a list that
 * other hands wrote costs a known time.
 *
 * A PAIR WHOSE TWO PLACES ARE THE SAME is in a go only as a shield, before
 * the pair of a folder that holds it. A thing that only went there and
 * back has no pair. The system's call takes a shield as "this path stays":
 * the first pair that holds a path decides, and it changes nothing.
 *
 * A LIST THAT IS NOT WHOLE SAYS NOTHING. A list is a history, and a go
 * folded from a history that lacks a move can be false in a way the proof
 * passes: "a to b" with a lost "c to b" behind it gives a's marks to c. So
 * the launcher must know that a list is whole, and one that is not is
 * removed with no go: the marks stay where they were, which is what
 * happens with no list. The list is RUNS, one for each run of an app that
 * said a move. A run is whole where it has:
 *
 *   its HEAD first, with an id of its own (when it began, and a random
 *     number);
 *   then its pairs, each line with a true sum;
 *   then its END, with the same id and the count of its lines, which the
 *     keeper writes when the app has ended and its pipe is read empty.
 *
 * And a list is whole where each of its runs is, no line is broken or has
 * a path of no form, there is no NOT WHOLE line (the keeper writes one
 * where it knows that a move was said and not kept: past the most of a
 * run, a record lost on the way, a move the app's library could not say),
 * and it is within its bounds. So a run that a power cut or a crash ended
 * has no end, and nothing of its list is said.
 *
 * A GO IS NEVER SAID TWICE (said again, a swap would be swapped back), AND
 * NO CUT LOSES IT. The launcher's order:
 *
 *   1. The list is read, folded and proved while it is still on the card.
 *      Nothing is changed by that, so a cut here costs nothing.
 *   2. The system's call (src/pathmove.h) writes its own note first of all:
 *      the whole proven go, in its parts, and the ids of the runs it is
 *      folded from. Then the list is removed and its folder put on the
 *      card. Only then does the first listener hear of the go. Where the
 *      note cannot be written, the list is removed before the go is said
 *      without one.
 *   3. At a start: a run whose id is in the note was said, and is not read
 *      again (`done`); a list of such runs alone is removed with no go,
 *      and the note finishes its work as it does for any go. Runs with no
 *      note are begun again at 1.
 *
 * The launcher counts its starts on one list and gives it up after a few,
 * with a line in the log: a list that breaks the reading must not do so at
 * every start. Only the launcher itself reads the list, at its start and
 * after an app's end; the launcher started over a running app for its
 * menu or for the folder picker leaves it alone, as the app's keeper has
 * it open.
 *
 * A LINE is "SSSSSSSS k<tab>text" and a line break: eight hex digits that
 * sum the rest, and a kind: i a run's head (its id), f and d a pair (the
 * two real paths, a tab between), e a run's end (its id, a tab, its count
 * of pairs), n not whole (the run's id). A line cut short, or one that a
 * card gave back changed, has no true sum. A path with a byte under a
 * space has no line.
 *
 * KNOWN, AND SO BY THE FORM OF IT:
 *   - A new file put at a moved thing's old place and not said: the first
 *     place is there, the go did not fill it, and nothing follows.
 *   - A list with a pair on a second card that is not in when the list is
 *     read says nothing, and is removed: a pair that cannot be judged is
 *     a hole as a lost line is.
 *   - A file written over inside a folder that then moves: the file that
 *     took its place has its path, and what was kept for the path goes
 *     with it.
 *   - A power cut while an app runs loses that run's moves for the marks:
 *     its run has no end. An app that crashes does get its end, since
 *     its keeper lives on and reads what the app said: a list with every
 *     move the app said, which lacks at most the one move it made and
 *     did not say before it fell.
 *   - A move through a hidden folder, or one that names a thing the
 *     system does not take, is a move the list cannot hold: the run is
 *     not whole. */

#include "movedfold.h"

#include <stdbool.h>
#include <stddef.h>

/* The list, under the system card's top */
#define MOVEDLIST_DIRS  ".userdata", "shared", ".zyperos"
#define MOVEDLIST_NAME  "moved-by-apps"
#define MOVEDLIST_FILE  ".userdata/shared/.zyperos/" MOVEDLIST_NAME
#define MOVEDLIST_MOST  MOVEDFOLD_MAX
/* The room for a run's id, with its end; for a head, an end or a "not
 * whole" line; and the runs one reading takes */
#define MOVEDLIST_ID    40
#define MOVEDLIST_MARK  96
#define MOVEDLIST_RUNS  32
/* A real path's most bytes: a card's top and a path under it */
#define MOVEDLIST_PATH  1024
#define MOVEDLIST_LINE  (16 + 2 * MOVEDLIST_PATH)
/* The list's most bytes: as many lines as a list may have, each as long as
 * a line may be. A longer one is not read on and not written on. */
#define MOVEDLIST_BYTES ((unsigned long)MOVEDLIST_MOST * MOVEDLIST_LINE)

/* What a pair is, as the app names it */
enum movedlist_pair {
	/* A place of no card, or one that an app's box does not let it write:
	 * the move never was, and the list lacks nothing by it */
	MOVEDLIST_CANNOT,
	/* Both paths have the form: a pair, with its two real paths */
	MOVEDLIST_PAIR,
	/* A move an app CAN have made and that the list cannot hold: a hidden
	 * name on the way (Music/.trash), a step back, a name or a length the
	 * system does not take, a place on a second card that has just left.
	 * The list has a hole then, and is not whole. */
	MOVEDLIST_UNHEARD,
};

/* A pair as the app names it, to its two real paths. `root2` is NULL with
 * no second card in. */
enum movedlist_pair movedlist_real(const char *seen_from, const char *seen_to, const char *root1, const char *root2,
                                   char from[MOVEDLIST_PATH], char to[MOVEDLIST_PATH]);

/* A real path's form, as the proof asks it again: under one of the tops,
 * and by the same rules below it. Its card (1 or 2) and its path under
 * the top. */
bool movedlist_form(const char *real, const char *root1, const char *root2, int *card, const char **rel);

/* The line for a pair, with its line break: its length, 0 where a path
 * cannot be written (a byte under a space, a path too long) */
size_t movedlist_line(char *out, size_t cap, bool dir, const char *from, const char *to);
/* A pair's line read back, without its line break; it is cut into its
 * parts where it stands. False where it is not whole, or no pair's. */
bool movedlist_line_read(char *line, bool *dir, const char **from, const char **to);

/* A new run's id: the time and a random number, in digits, small letters
 * and a dash */
void movedlist_id_new(char id[MOVEDLIST_ID]);
/* A run's head, its end after `lines` pairs, and "not whole", each with
 * its line break (`cap` MOVEDLIST_MARK at least): its length, 0 for what
 * is no id */
size_t movedlist_head(char *out, size_t cap, const char *id);
size_t movedlist_end(char *out, size_t cap, const char *id, int lines);
size_t movedlist_not_whole(char *out, size_t cap, const char *id);

struct movedlist_read {
	bool whole;  /* every run has its head and its end, and nothing says or shows that a move is missing */
	int runs;    /* runs read into the fold, and their ids */
	char id[MOVEDLIST_RUNS][MOVEDLIST_ID];
	int done;    /* runs left out as said already (`done`) */
	int lines;   /* pairs taken into the fold */
	int broken;  /* lines with no true sum, of no kind, and what a cut left of one */
	int form;    /* pairs whose paths have no form */
	int over;    /* pairs past the most */
};

/* The list at `file` into the fold, but for the runs whose ids `done`
 * names: true where there was a list, a plain file. Where it is not whole
 * (said->whole), nothing of it is to be said. */
bool movedlist_load(const char *file, const char *root1, const char *root2, const char *const *done, int ndone,
                    struct movedfold *f, struct movedlist_read *said);

/* The proof of the go (after movedfold_end): the pairs that fail are
 * dropped. How many are left. A last place is written as its folders list
 * it, since that spelling is the one the system's stores have. */
int movedlist_prove(struct movedfold *f, const char *root1, const char *root2);

#endif

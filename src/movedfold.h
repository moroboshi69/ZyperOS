/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MOVEDFOLD_H
#define ZYPEROS_MOVEDFOLD_H

/* "These files moved", as an app says it, made into the form the system
 * says it in (src/pathmove.h).
 *
 * An app with the card moves and renames files, and says each move as it
 * makes it: this was there, it is here now. Its keeper proves each one
 * and keeps the list. When the app ends, the launcher reads the list once
 * and says it to everything that keeps a path: a playlist's line, a
 * favorite, a kept place.
 *
 * The app's list is a history: moves one after the other, where a later
 * one starts from what an earlier one left. The system's call takes ONE GO,
 * whose pairs are all at once: one first place and one last place for each
 * thing, a path with its own pair before the folder that held it. This is
 * the fold from the one to the other:
 *
 *   A to B, then B to C                 A to C
 *   A to B, then B to A                 nothing
 *   A to T, B to A, T to B              A to B and B to A, a swap
 *   folder A to B, then B/x to C/x      A/x to C/x, then A to B
 *   A/x to Q, then folder A to B        A/x to Q, then A to B
 *   folder A to B, then B/x to A/x      A/x to A/x, then A to B
 *
 * The last one is a SHIELD: a thing that is where it was at the start,
 * while a folder that held it has a pair. Its two places are the same. It
 * stands before the folder's pair, so the folder's pair does not carry to
 * the folder's new place what came home. A thing that is where it was and
 * that no pair would carry has no pair.
 *
 * A thing that came to a path during the run, after what was there at the
 * start had moved away, is not the thing the system knew by that path: it
 * is followed through its moves and has no pair, so nothing that was kept
 * for the first one goes to it. A thing that another one was moved onto
 * (a file written over, an empty folder taken by a rename) is gone, and
 * has no pair either; what is IN a folder that another was said moved onto
 * keeps its pair.
 *
 * And the go in parts, for a list too long to say in one frame's time: a
 * part is only cut where no later pair names a path of it (the same path,
 * or one in the other), so a swap, a chain and a folder with the files
 * moved out of it are each said whole.
 *
 * Pure: strings, no file is looked at. The proof is the caller's, once,
 * on the go and before it says it: a pair is true where its last place is
 * there, and its first place is gone or is a place the go itself filled
 * again (movedfold_filled: in a swap each first place has the other
 * thing). A pair that is not true is left out (movedfold_drop).
 * tools/movedfold-check.c holds it. */

#include <stdbool.h>

/* The most moves of one run, and the most pairs of one go: src/pathmove.h's
 * PM_MAX */
#define MOVEDFOLD_MAX  4096
/* A part: the pairs said in one call where the list is longer */
#define MOVEDFOLD_PART 64

struct movedfold_pair {
	char *from;  /* where it was at the start; NULL inside a fold for a thing that came during the run */
	char *to;    /* where it is */
	bool dir;    /* a folder, as its first move said */
	int said;    /* its place in the order the moves were said */
	int group;   /* pairs that name a path of each other have one number */
};

struct movedfold {
	struct movedfold_pair *p;
	int n, cap;
	int said;    /* moves taken */
	int skipped; /* moves that were none: left out */
};

void movedfold_init(struct movedfold *f);
void movedfold_free(struct movedfold *f);

/* One move, in the order the app said them: whole paths from /, with no
 * slash at the end, and whether it is a folder (kept for the proof, which
 * asks that a last place is of that kind; the fold itself does not go by
 * it). A move that is none (a path that is not whole, the
 * same place, a place inside itself) is left out and counted. False where
 * the list is no use any more, and nothing of it is to be said: no memory,
 * or more than MOVEDFOLD_MAX moves. */
bool movedfold_add(struct movedfold *f, const char *from, const char *to, bool dir);

/* After the last move: the go, in f->p[0..n-1]. How many pairs. */
int movedfold_end(struct movedfold *f);

/* Whether the go itself put something at pair `i`'s first place again, or
 * in it, or made it a folder for something: the last place of a pair is
 * that path, is in it, or holds it. The pair's own counts: a folder moved
 * into a new folder of its old name. Something at a first place is no lie
 * then. */
bool movedfold_filled(const struct movedfold *f, int i);

/* The same of one pair: whether pair `j`'s last place fills pair `i`'s
 * first place; and whether it fills `path`, for a first place that its
 * folder lists in another spelling */
bool movedfold_fills(const struct movedfold *f, int j, int i);
bool movedfold_fills_path(const struct movedfold *f, int j, const char *path);

/* Whether pair `k` would carry pair `i`'s first place with its folder, were
 * pair `i` not there: `i`'s first place is in `k`'s */
bool movedfold_carries(const struct movedfold *f, int k, int i);
/* Pair `i` made a shield: its last place is its first. For a pair that is
 * not true while a folder's pair that stays would carry its first place
 * to a place the thing never had. False with no memory. */
bool movedfold_shield(struct movedfold *f, int i);

/* Pair `i` of the go is not said (it is not true): the others keep their
 * order */
void movedfold_drop(struct movedfold *f, int i);

/* How many pairs the part that starts at `at` has: whole groups up to
 * MOVEDFOLD_PART, and a group larger than that by itself. 0 at the end. */
int movedfold_part(const struct movedfold *f, int at);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
/* What an app asked the system to change on a card, done (src/cardask.h
 * says what is asked and why): the file work of zyapp's keeper of the
 * cards (tools/zyapp.c), which is outside the app's box. No mount and no
 * right is needed for any of it, so a computer checks every refusal on
 * folders of its own (tools/zyapp-check.c).
 *
 * How a path is reached. A request names things on a card an app writes
 * most of, so nothing here goes by a path that is looked at and then used:
 *
 *   - a card's top is opened once, and every name at it is one name given
 *     to an *at() call on that open folder, never a path;
 *   - a name that is already there is taken from the folder's own list
 *     (the entry that is the name in any case of its letters), so a FAT
 *     short name of a long one names nothing;
 *   - a folder under the top (Bios, a BIOS file's own folder) and the file
 *     to copy are opened beneath the folder they start from with no link
 *     followed anywhere on the way: openat2 with RESOLVE_BENEATH,
 *     RESOLVE_NO_SYMLINKS and RESOLVE_NO_MAGICLINKS where the kernel has
 *     it (Linux 5.6: every handheld that starts apps, whose kernels are
 *     5.15 and 7), and on a kernel without it one open for each part of
 *     the way, each with O_NOFOLLOW from the folder before it and none of
 *     them "..". Either way what is opened is the thing itself, and what
 *     it is is asked of the open file (fstat), not of its name again;
 *   - nothing is ever replaced by a rename but a BIOS file whose request
 *     says so: renameat2 with RENAME_NOREPLACE, and where a card's
 *     filesystem does not take the flag (EINVAL) a plain rename after the
 *     folder's own list had no such name, which holds since the app writes
 *     neither a card's top nor Bios.
 *
 * The file to copy is looked for in the card as the app's box has it (its
 * view on the keeper's stage, with the system's folders hidden), never in
 * the card as the system has it: an app copies into Bios only what it can
 * read itself.
 *
 * A BIOS file is copied to CARDDO_PART in the folder it goes to, written
 * out, and renamed to its name: the name is never half a file. The copy
 * is done a piece at a call (carddo_step), so its caller goes on reading
 * what else happens (the app's end, the second card going out, a second
 * request, which is answered busy). */
#ifndef ZYPEROS_CARDDO_H
#define ZYPEROS_CARDDO_H

#include "cardask.h"

#include <stdbool.h>
#include <stdint.h>

/* The name a BIOS file is copied under until it is whole. The system's form
 * for a file that is being written (*.zyperos-new, which Sync does not send)
 * and no name that ends in ".part", which a card's first walk removes. A
 * part an earlier copy left is asked about before it goes (src/leftover.h):
 * after a power cut in its rename it can be a BIOS file's own data. */
#define CARDDO_PART ".zyperos-bios.zyperos-new"
/* A folder or a file at a card's top that is renamed to its own name in
 * another case of its letters goes through a second name, as a card that
 * ignores case takes such a rename for no change: its NEW name and this
 * ending, the system's form for it (Rename Game's and File Transfer's), so
 * that the name says what it was to become. */
#define CARDDO_RN ".zyperos-rn"

/* carddo_ask's and carddo_step's answer for a copy that goes on */
#define CARDDO_WORKING (-1)

/* The most bytes one carddo_step copies */
#define CARDDO_PIECE (256 * 1024)

struct carddo_card {
	const char *top;   /* the card's top as the system has it, where a change is
	                    * made; NULL while the card is not in */
	const char *view;  /* the same card as the app's box has it, where a file to
	                    * copy is looked for */
};

struct carddo {
	struct carddo_card card[2];   /* the system's, and the second */
	/* A folder at a card's top is written by the app through a layer of
	 * its own in the app's view (tools/zycard.h), which whoever holds the
	 * view makes and takes away around a change: `off` before the folder
	 * `name` is renamed or removed (the kernel renames no folder something
	 * is mounted on), `on` once a folder named `name` is there to be
	 * written: a new one, a renamed one, one that was not removed after
	 * all. Either may be NULL. */
	void *layers;
	void (*off)(void *layers, int card, const char *name);
	void (*on)(void *layers, int card, const char *name);
	/* A change of capitals goes through a second name, and a power cut
	 * between its two renames leaves the entry under that name. `recase_note`
	 * is told the second name's whole path BEFORE the first rename, to write
	 * it down for whoever finishes such a change at the next start: 0, or -1
	 * and the change does not begin. `recase_done` after the change, whatever
	 * became of it. Either may be NULL. */
	int (*recase_note)(const char *via);
	void (*recase_done)(void);
	/* Walk a part at a time even where the kernel has openat2: for a check */
	bool by_parts;
	/* The copy at work */
	struct {
		bool     on;
		uint32_t id;
		int      from_card;
		int      src, dst, dir;         /* the file, its copy, the folder it goes to */
		unsigned long long copied;
		unsigned long long total;       /* the file's bytes as the copy began */
		bool     replace;
		char     name[CARDASK_A_ROOM];  /* the file's name there, as the list spells it */
		char     old[CARDASK_A_ROOM];   /* the one it takes the place of, as the card spells it; "" for none */
	} job;
};

/* A doer with no card in and nothing at work */
void carddo_init(struct carddo *d);

/* A request done: its result (enum cardask_result), or CARDDO_WORKING for
 * a copy that began, which carddo_step goes on with */
int carddo_ask(struct carddo *d, const struct cardask *ask);

/* Whether a copy is at work, and whose request it is */
bool carddo_working(const struct carddo *d, uint32_t *id);

/* One more piece of the copy: CARDDO_WORKING, or its result with the copy
 * ended. A copy that fails leaves nothing behind. */
int carddo_step(struct carddo *d);

/* How far the copy at work is: the bytes copied and the bytes the file
 * had as it began; false with none at work */
bool carddo_far(const struct carddo *d, uint32_t *id, unsigned long long *done, unsigned long long *total);

/* The card `card` goes: a copy from it or onto it ends now, every file of
 * the card closed so the card is held by nothing here, and true says the
 * request `*id` is to be answered CARDASK_GONE */
bool carddo_gone(struct carddo *d, int card, uint32_t *id);

/* The same for the app's end: no one is left to answer */
void carddo_end(struct carddo *d);

#endif

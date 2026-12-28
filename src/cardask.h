/* SPDX-License-Identifier: GPL-3.0-only */
/* What an app with the card permission asks the system to change on a card,
 * and how it asks: the parts that need no handheld and no Linux, so that a
 * computer checks them (tools/zyapp-check.c).
 *
 * A card's top is read only in an app's box, and so is its Bios folder
 * (src/zyrun.h, "A card in the box"): a top an app could write is a top
 * where it makes Developer/authorized_keys, a ZyperOS.next, or a second
 * folder of games in another case of its letters, and some files in Bios
 * are programs the system runs. A file manager still has to make a folder
 * for the player there, rename one, remove an empty one, and put a BIOS
 * file where a system looks for it. So it asks, and a program of the
 * system's outside its box does the change, after it has held every name
 * to the rules here: zyapp's keeper of the cards (tools/zyapp.c), which is
 * there for as long as the app runs.
 *
 * ---- The two pipes ----
 *
 * The keeper makes two pipes with names on its stage, which the box has
 * read only (ZYRUN_STAGE): ZYRUN_ASK, which the app writes and cannot read,
 * and ZYRUN_SAID, which it reads and cannot write. Each is another user's
 * with one bit for everyone else, as the motor's pipe is ("The motor" in
 * src/zyrun.h), so user 0 with no capability can neither change its mode
 * nor put another file in its place. No socket: the filter refuses every
 * local one.
 *
 * What an app writes is a request, CARDASK_RECORD bytes, one write (under
 * PIPE_BUF, so whole or not at all):
 *
 *   0        CARDASK_MARK
 *   1        what: CARDASK_MAKE, _RENAME, _REMOVE, _BIOS_PUT, _BIOS_REMOVE
 *   2        which card: 0 the system's, 1 the second. For _BIOS_PUT the
 *            card the file to copy is on; Bios itself is the system
 *            card's, the one the launcher reads.
 *   3        CARDASK_REPLACE or 0
 *   4..7     the request's number, its low byte first, never 0: the answer
 *            carries it
 *   8..263   a name, its bytes and then zeros to the end
 *   264..1023  a second text the same way: the new name of a rename, the
 *            path of a _BIOS_PUT's file under its card's top
 *
 * A record that breaks any of this is dropped with no answer (cardask_read
 * says which are), and so is a read that is not a whole number of records.
 * Nothing in a record is a path the system opens as it is written: a name
 * is one name at a card's top, a BIOS name is looked up in the system's own
 * list, and the path of the file to copy is walked from the card's top as
 * the app's box has it, a part at a time, never through a link.
 *
 * The answer is CARDASK_SAID bytes: CARDASK_SAID_MARK, a result, two zeros,
 * the request's number. One request at a time: a second one that comes
 * while a copy runs is answered CARDASK_BUSY. The results are the SDK's
 * zy_card_result, number for number (make check-sdk holds the two lists
 * together).
 *
 * While a BIOS file is copied the same pipe says how far the copy is,
 * every CARDASK_FAR_MS at the most, so an app draws a bar and not only a
 * ring: CARDASK_FAR bytes, CARDASK_FAR_MARK, three zeros, the request's
 * number, the bytes copied and the bytes there are, each four bytes with
 * its low byte first. A record's first byte says which of the two it is,
 * and so how long. A copy that is over before the first would be due says
 * none: its answer is all. */
#ifndef ZYPEROS_CARDASK_H
#define ZYPEROS_CARDASK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CARDASK_RECORD    1024
#define CARDASK_MARK      0x5c
#define CARDASK_NAME_MAX  255   /* a name's most bytes, as a card's filesystem and Linux both hold it */
#define CARDASK_A         8
#define CARDASK_A_ROOM    256
#define CARDASK_B         264
#define CARDASK_B_ROOM    760
#define CARDASK_SAID      8
#define CARDASK_SAID_MARK 0xc5
#define CARDASK_FAR       16
#define CARDASK_FAR_MARK  0xc6
#define CARDASK_FAR_MS    250   /* how often a copy says how far it is, at the most */

enum {
	CARDASK_MAKE = 1,     /* a folder named `a` at the card's top */
	CARDASK_RENAME,       /* the folder or the file `a` there becomes `b` */
	CARDASK_REMOVE,       /* the empty folder or the file `a` there goes */
	CARDASK_BIOS_PUT,     /* the file at `b` under the card's top becomes Bios/`a` */
	CARDASK_BIOS_REMOVE,  /* Bios/`a` goes */
	/* A send to another handheld (src/sendask.h), which is no change of a
	 * card and has no card of its own (0): the paths come one a record, as
	 * a list is longer than one record, and then the request itself. Only
	 * the request is answered. */
	CARDASK_SEND_PATH,    /* one more path of the list, in `b`, as the app sees it; `a` is "+" */
	CARDASK_SEND,         /* send the list; `a` is how many paths it has, in digits */
	/* "This is there now" (src/movedlist.h): a thing the app moved, said
	 * so that what the system keeps by its path follows it. No change of a
	 * card and no card of its own (0); the two go with one number, and
	 * NEITHER IS ANSWERED. */
	CARDASK_MOVED_FROM,   /* where it was, in `b`, as the app sees it; `a` is "+". With "!" for both
	                       * texts it is the library's word that a move was made and could not be said */
	CARDASK_MOVED,        /* where it is, in `b`; `a` is "f" for a file, "d" for a folder */
};
/* A path's most bytes in a CARDASK_SEND_PATH and in a move's two records,
 * and a list's most paths: src/sendask.h's own numbers, which
 * src/sendask.c holds these to. The path is as the app sees it: 511 bytes
 * under a card, and before them the card's name in the box with its slash,
 * 14 bytes for the longer one ("/media/Card 2/"). */
#define CARDASK_SEND_PATH_MAX 525
#define CARDASK_SEND_MOST     48

#define CARDASK_REPLACE 1

/* The most bytes a BIOS file may have. The largest one a system here lists
 * is the Dreamcast's, 2 MB (CARDBIOS_LARGEST in src/cardbios.h, which
 * tools/cardgen.py writes and holds under this), so no BIOS is refused and
 * no app fills the card through Bios. */
#define CARDASK_BIOS_MOST (64u * 1024 * 1024)

/* What becomes of a request */
enum cardask_result {
	CARDASK_DONE = 0,
	CARDASK_OWN,         /* the name is ZyperOS's */
	CARDASK_BAD_NAME,    /* not a name a card takes at its top */
	CARDASK_EXISTS,      /* the name is taken already */
	CARDASK_NOT_THERE,   /* nothing there by that name */
	CARDASK_NOT_EMPTY,   /* a folder with something in it */
	CARDASK_NOT_PLAIN,   /* a link, or neither a folder nor a plain file */
	CARDASK_NOT_BIOS,    /* not a name a system lists as its BIOS */
	CARDASK_TOO_LARGE,   /* over CARDASK_BIOS_MOST */
	CARDASK_NO_ROOM,     /* the card is full */
	CARDASK_NO_SOURCE,   /* the file to copy cannot be read */
	CARDASK_GONE,        /* the card went away */
	CARDASK_BUSY,        /* another request is still at work */
	CARDASK_FAILED,      /* the card refused the change */
	CARDASK_RESULTS,
	/* A send's three other ends (CARDASK_DONE is "all were sent"). They
	 * are numbers of their own, far from the results of a card's change:
	 * the library has its own results right after CARDASK_FAILED, and a
	 * new result here must never move one of those. */
	CARDASK_SEND_PART = 32, /* some were sent */
	CARDASK_SEND_NONE,      /* none was: the player left the page, or nobody took them */
	CARDASK_SEND_REFUSED,   /* no page was shown: a path that may not be sent, too many, too often */
};

/* A result as a log says it */
const char *cardask_result_text(int result);

struct cardask {
	int      what;
	int      card;     /* 0 or 1 */
	bool     replace;
	uint32_t id;
	char     a[CARDASK_A_ROOM];
	char     b[CARDASK_B_ROOM];
};

/* A record as it came out of the pipe, into `out`. False for one that is to
 * be dropped: another mark, a `what` that is none, a card that is neither,
 * a flag that is none or that its `what` does not take, the number 0, a
 * text with a byte after its first zero or with none at its end, a name of
 * no bytes or of more than CARDASK_NAME_MAX, a second text where its `what`
 * has none or none where it has one, a second card named for Bios. */
bool cardask_read(const unsigned char record[CARDASK_RECORD], struct cardask *out);

/* The same record written: for a check, and for whatever of the system's
 * own asks. False where `ask` is one cardask_read would drop. */
bool cardask_write(const struct cardask *ask, unsigned char record[CARDASK_RECORD]);

/* How many paths a CARDASK_SEND says its list has, 1 to CARDASK_SEND_MOST:
 * 0 for any other record and for an `a` that is no such number */
int cardask_send_count(const struct cardask *ask);

/* An answer, written and read back */
void cardask_said(unsigned char said[CARDASK_SAID], uint32_t id, int result);
bool cardask_said_read(const unsigned char said[CARDASK_SAID], uint32_t *id, int *result);

/* How far a copy is, written and read back. No BIOS file is over
 * CARDASK_BIOS_MOST, so each number is four bytes. */
void cardask_far(unsigned char record[CARDASK_FAR], uint32_t id, uint32_t done, uint32_t total);
bool cardask_far_read(const unsigned char record[CARDASK_FAR], uint32_t *id, uint32_t *done, uint32_t *total);

/* ---- The names ----
 *
 * A name at a card's top is taken only when the one table says it is
 * nobody's (src/cardown.h's cardown_free: none the box hides or keeps, no
 * games root, none of the system's folders, no dot name, no name Windows
 * keeps), compared as the card compares names: two cases of an ASCII
 * letter are one.
 *
 * And a new name is one the card's filesystem takes as it is written, by
 * exFAT's and FAT's rules, on every card whatever it holds (a second card
 * may be ext4, and is held to the same): 1 to CARDASK_NAME_MAX bytes of
 * whole UTF-8; no control character; none of " * / : < > ? \ |; no space
 * at either end and no dot at its end, which FAT drops, so that "Roms."
 * would be Roms.
 *
 * FAT also keeps a second, short name for each long one: DEVELO~1 for
 * Developer, ZYPERO~1.NEX for ZyperOS.next. A file opened by the short
 * name is the long one's file. Which filesystem a card has is not asked:
 * the shape itself is refused as a new name on every card (eight bytes at
 * the most before the dot and three after it, a "~" and digits at the end
 * of the first part), and a name that is already on the card is acted on
 * only when the card lists it, letter for letter in any case (src/carddo.c
 * reads the folder and takes the name from there), which no short name of
 * a long one is. */
enum cardask_name {
	CARDASK_NAME_OK,
	CARDASK_NAME_BAD,   /* CARDASK_BAD_NAME */
	CARDASK_NAME_OWN,   /* CARDASK_OWN */
};

/* A name for a new folder or file at a card's top */
enum cardask_name cardask_name_new(const char *name);

/* A name of something that is at a card's top already: one name of 1 to
 * CARDASK_NAME_MAX bytes with no "/", and nobody's by the table */
enum cardask_name cardask_name_there(const char *name);

/* Whether `name` has the shape of a FAT short name with a number */
bool cardask_short_twin(const char *name);

/* ---- Bios ----
 *
 * The file names a system's configuration lists as its BIOS, written out
 * of config/systems.cfg as the system is built (src/cardbios.h, by
 * tools/cardgen.py): every name of a shelf's disc bios field, of a bios
 * line and of a firmware line, which is what the launcher's own "needs
 * Bios/..." line under a game reads (src/biosfile.h). A name is a file's,
 * or one folder's and a file's with a "/" between them (dc/dc_boot.bin).
 * The keeper has the list in itself: nothing on the card says what a BIOS
 * is.
 *
 * What the system runs from Bios is never one of them, by its place: the
 * folder of your PICO-8 and the J2ME core's Java runtime (src/zyrun.h).
 * tools/cardgen.py refuses to write a list with such a name in it, and
 * cardask_bios refuses one all the same. */
#define CARDASK_BIOS_RUNS(X) \
	X("PICO-8") \
	X("freej2me")

/* Which of the list `name` is, in any case of its letters: its place in
 * CARDBIOS, or -1 for a name that is none, or that is in a place the
 * system runs programs from */
int cardask_bios(const char *name);

/* How many names the list has, and each as the configuration spells it,
 * with the system it is for; NULL past the last */
int cardask_bios_count(void);
const char *cardask_bios_name(int i);
const char *cardask_bios_system(int i);

/* Whether a BIOS name's first part is a place the system runs programs
 * from: it starts as one of CARDASK_BIOS_RUNS, in any case */
bool cardask_bios_runs(const char *name);

/* The path of a file to copy, under its card's top: parts with a "/"
 * between them, none of them empty, "." or "..", and no "/" at either end.
 * The walk itself is src/carddo.c's, which follows no link. */
bool cardask_path_ok(const char *path);

#endif

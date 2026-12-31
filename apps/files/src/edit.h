/* SPDX-License-Identifier: MIT */
/* edit.h: a text file as lines, changed a line at a time and saved.
 *
 * It is for a settings file and a log: read it, change a line, save. The
 * promises, each held by apps/files/check/edit-check.c:
 *
 *   - The file stays the file it was. Each line keeps the end it had (a
 *     Unix one, a Windows one, an old Mac's), the mark at a UTF-8 file's
 *     start stays or stays away, and a last line with no end has none
 *     after a save. A file saved with nothing changed has the same bytes.
 *   - A file is never half written. A save writes the whole new file under
 *     a part's name beside it (fops.h's FOP_PART_PREFIX), puts it on the
 *     card (fsync), and only then gives it the file's name with one rename.
 *     A save that stops between two of its steps (a full card, the power)
 *     leaves the old one or the new one, whole.
 *   - A save says it is done only when the card confirmed it: the new
 *     file's bytes (fsync of the part) and its name (fsync of the file by
 *     that name, and then of the folder: FAT writes a new name empty until
 *     the file itself is written). Where one was not confirmed the answer is EDIT_E_UNSURE, and
 *     the lines are still to be saved.
 *   - The old file is kept. The first save after a file is opened copies
 *     the file as it is on the card to "<name>.old", the same safe way,
 *     before the new one takes its place. One old file a file: the next
 *     first save replaces it.
 *   - A file of the player's own is never overwritten. An old file is
 *     replaced only where it is one this editor wrote and nobody changed
 *     since: the ledger (a small file in the app's own folder) has the
 *     size and the sum of each old file written, and a "<name>.old" that
 *     is not in it with that size and that sum is somebody's file. The
 *     copy then goes beside it, as "<name>.2.old" (to 99).
 *   - Restore puts the old file in the file's place and the file of now in
 *     the old one's, each written as a part first, so the file is whole at
 *     every step: the one of now until the one rename that makes it the
 *     old one.
 *   - Room is asked before the first byte. A card that fills while a save
 *     is written leaves the file as it was and no part.
 *   - A file that another program wrote while it was open is not
 *     overwritten without a word: edit_stale says so, and the lines can be
 *     saved as a copy beside it. A save over it keeps what the other
 *     program wrote as an old file, at any save and not at the first
 *     alone, and beside the old file the opening has already.
 *
 * What is not text is not opened: a file over EDIT_MOST, one with a zero
 * byte in it, one that is not UTF-8.
 *
 * No screen and none of the SDK in it: plain C and POSIX. */
#ifndef FILES_EDIT_H
#define FILES_EDIT_H

#include "fops.h"

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

/* The most bytes of a file that is edited: what Files' text page reads */
#define EDIT_MOST (1 << 20)
/* What ends an old file's name, and the most copies beside one name */
#define EDIT_OLD ".old"
#define EDIT_OLD_MOST 99
/* The steps Undo keeps */
#define EDIT_UNDO_MOST 200

typedef enum {
	EDIT_OK,
	EDIT_E_GONE,       /* the file, its folder or its card is not there */
	EDIT_E_LARGE,      /* more than EDIT_MOST */
	EDIT_E_NOT_TEXT,   /* a zero byte, or not UTF-8 */
	EDIT_E_ROOM,       /* the card has no room for the save: nothing was written */
	EDIT_E_KEPT,       /* the place is read only */
	EDIT_E_NO_OLD,     /* restore: no old file of this editor's is there */
	EDIT_E_UNSURE,     /* the file has the new text, and the card did not confirm
	                    * its folder: after a power loss it may be the one it was */
	EDIT_E_IO,
	EDIT_E_MEMORY
} edit_err;

/* A line's end */
enum { EDIT_EOL_NONE, EDIT_EOL_LF, EDIT_EOL_CRLF, EDIT_EOL_CR };

typedef struct {
	char *text;              /* without its end */
	unsigned char eol;       /* EDIT_EOL_* */
	bool changed;            /* since the file was opened or saved */
	bool added;              /* a line the card's file has not */
} edit_line;

typedef struct edit_step edit_step;

typedef struct {
	edit_line *line;
	int        n, room;
	bool       bom;          /* the file starts with UTF-8's mark */
	unsigned char eol;       /* the end a new line gets: the file's first, a Unix one where it has none */
	bool       old_made;     /* this opening's old file is written: a save makes no other */
	size_t     card_n;       /* the file as it was read or last saved: its bytes... */
	unsigned   card_sum;     /* ...and their sum */
	unsigned   rev, saved;   /* the text's state now, and as it is on the card */
	bool       unsure;       /* the last save was not confirmed by the card (EDIT_E_UNSURE): still to be saved */
	unsigned   next_rev;
	int        removed;      /* lines taken out since the save, not put back */
	edit_step *undo;
	int        nundo;
} edit_doc;

/* The file at `path` as lines. An empty file is one empty line with no end. */
edit_err edit_load(const char *path, edit_doc **out);
void edit_free(edit_doc *doc);

/* The line `i` becomes `text`; false where it is that already, or no memory */
bool edit_set(edit_doc *doc, int i, const char *text);
/* A new line `text` before the line `i` (doc->n: after the last) */
bool edit_insert(edit_doc *doc, int i, const char *text);
/* The line `i` taken out. The last line of all is emptied and stays. */
bool edit_remove(edit_doc *doc, int i);
/* The last step taken back: the line it was about into *at. False with
 * nothing to take back. */
bool edit_undo(edit_doc *doc, int *at);
/* Two steps as one for Undo: the last two are taken back together (a new
 * line and the text typed into it) */
void edit_join(edit_doc *doc);
/* Whether the text is not what the card has */
bool edit_dirty(const edit_doc *doc);
/* How many lines are changed, new or taken out: 1 at the least where it is dirty */
int edit_changes(const edit_doc *doc);

/* A value with two states: a name, "=" or ":", and true or false, on or
 * off, yes or no, enabled or disabled, in small letters, in capitals or
 * with a capital first, with or without quotes, and whatever comes after it
 * (spaces, a comment after "#", ";" or "//"). `out` is the line with the
 * other state in the value's place, in the same case, and not a byte else
 * changed; *on says whether the value is the first of its pair now. False
 * for any other line. */
bool edit_quick(const char *line, char *out, size_t room, bool *on);

/* Where that value is in `line`: its first byte and its bytes. False for a
 * line edit_quick does not turn. */
bool edit_quick_at(const char *line, size_t *at, size_t *n);

/* Save `doc` to `path`. `ledger` is the file of old files written, in the
 * app's own folder. The first save of a doc writes the old file first, and
 * its path goes into `old` where that is not NULL ("" where none was
 * written: a later save, or a file that is new). EDIT_E_UNSURE
 * is a save the card did not confirm: the file has the text, and the lines
 * are still dirty. After any other error the file and its old files are as
 * they were. A save that gave the file its text ends Undo's steps: what the
 * card has is the text they would go back from. */
edit_err edit_save(edit_doc *doc, const char *path, const char *ledger, const fop_hooks *hooks, char *old, size_t room);

/* Whether the file at `path` is no longer the one `doc` was read from or
 * last saved as: another program wrote it since (File Transfer). A file
 * that is gone is not one that changed. */
bool edit_stale(const edit_doc *doc, const char *path);

/* Save `doc` beside `path` under a name that is free ("name 2.cfg"), never
 * over a file: its path into `copy`. The file at `path` is not touched,
 * and the copy is the file `doc` is of from then on, also where the card did
 * not confirm it (EDIT_E_UNSURE). */
edit_err edit_save_copy(edit_doc *doc, const char *path, const fop_hooks *hooks, char *copy, size_t room);

/* The old file of `path` that this editor wrote and nobody changed: its
 * path into `old`, when it was written into *when. False for none. */
bool edit_old(const char *path, const char *ledger, char *old, size_t room, time_t *when);

/* The old file in the file's place, and the file of now in the old one's.
 * Both texts are on the card under names of their own at every step: the
 * text of now is first held under a free old file's name, and takes the old
 * file's name last. EDIT_OK says that the file is the old text; where the
 * last name could not be given, the text of now is an old file under the
 * held one. EDIT_E_UNSURE says that it is too, and that the card did not
 * confirm it. Any other answer leaves the file as it was. */
edit_err edit_restore(const char *path, const char *ledger, const fop_hooks *hooks);

/* ---- A copy of lines that are not saved ----
 *
 * The app keeps one for a file in its own folder while the lines have
 * changes, so that a pause, a quit or the power does not lose them. It has
 * the file's path, the sum and the size of the file the lines came from, the
 * line the cursor was on and the whole text, and the sum and the size of all
 * that: a copy that is not whole is none. */

/* The start of its name in that folder */
#define EDIT_KEPT "unsaved-"

/* Where the copy for the file `of` is in the folder `dir` */
void edit_kept_name(const char *dir, const char *of, char *out, size_t room);
/* The whole copy of `doc` as bytes, for free(): made at once, so that they
 * can be written while the lines go on changing. NULL with no memory. */
char *edit_kept_make(const edit_doc *doc, const char *of, int cur, size_t *n);
/* Whether the folder of `path` has room for them */
bool edit_kept_room(const char *path, size_t n, const fop_hooks *hooks);
/* Those bytes at `path`, a part first and then its name: whatever fails, the
 * copy that was there is whole, or the new one is. EDIT_E_UNSURE: it is the
 * new one, and the card did not confirm it. */
edit_err edit_kept_write(const char *path, const char *bytes, size_t n, const fop_hooks *hooks);
/* The copy at `path` of the file `of`, whose lines on the card are `card`, as
 * lines still to be saved; the cursor's line into *cur, and into *changed
 * whether the file is another than the one they came from. EDIT_E_GONE for
 * none. One that cannot be read, that is not whole, or that has the text the
 * file has now is removed, and is none. */
edit_err edit_kept_read(const char *path, const char *of, const edit_doc *card, edit_doc **out, int *cur, bool *changed);
void edit_kept_remove(const char *path, const fop_hooks *hooks);

/* What a restore that the power stopped left, put right: called as a file
 * is opened, and by edit_save and edit_restore before they begin. Of this
 * editor's own old files of `path` that nobody changed, the newest one goes
 * where it is the file's twin (the restore had not reached the file: it is
 * taken back), and takes the older one's name where that one is the file's
 * twin (the file was restored: it is finished). Nothing but a twin of the
 * file is ever removed or replaced, so no text is lost by it. */
void edit_settle(const char *path, const char *ledger);

#endif

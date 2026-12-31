/* SPDX-License-Identifier: MIT */
/* fops.h: what Files does to files: copy, move, delete, rename, new folder.
 *
 * A copy gets its name only when every byte of it is on the card. A move to
 * the other card removes the original only after that. What a job leaves out
 * is counted, for the app to say (fop_result's `skipped`). So a copy or a
 * move that ends early (Stop, a full card, a card pulled out, the power) has
 * removed no original whose copy the card had not confirmed. That is all of
 * it: a delete and a file that Replace goes over are gone for good, and
 * "on the card" is the card's own word for it (fsync).
 *
 *   - A copy is written under a short name of its own beside its place
 *     (FOP_PART_PREFIX), put on the card (fsync), its size held to the bytes
 *     that were sent (they are not read back), and only then given its name
 *     with one rename, and that name put on the card. A file with the
 *     real name is never a part of one. The copy keeps the file's time. Its
 *     permission bits are asked for once, as the copy is made, the way cp
 *     asks: a card that keeps none (FAT, exFAT) is never told to set them.
 *   - A move inside one card is one rename. A move to another card is that
 *     copy, and only then is the original removed. A folder is removed
 *     where it was only when all that was in it went.
 *   - After each rename what it changed is put on the card, in this order:
 *     the entry itself by its new name, the folder it went to, and the
 *     folder it left. Done is said, and an original or an emptied folder is
 *     removed, only after all of them. FAT has no journal: power lost
 *     between them can leave the entry under both names. The order is the
 *     one that does not leave it under none.
 *   - Room is checked before the first byte.
 *   - A name that is there already stops the job before it starts, until
 *     the caller says which way: keep both (the new one gets "name 2") or
 *     replace. Replace puts a file over a file, and a folder's files into
 *     the folder that is there; it never removes a folder, and where one
 *     is a file and the other a folder both are kept. It lands on a name
 *     once: the second of two items of one name is kept beside the first.
 *     And it lands on no item of the job itself, or in one, while that is
 *     where it was: a folder moved up into one of its own name can have
 *     another of that name in it, which is kept beside then.
 *     Only a name written the same is replaced: on a card that takes
 *     "A.txt" and "a.txt" as one, the other spelling is kept beside.
 *   - A name that was free when the job looked and that another program
 *     takes before the job's file has it is never landed on: the rename
 *     that gives a file its name is one that fails on a name that is there
 *     (renameat2 with RENAME_NOREPLACE, renamex_np with RENAME_EXCL), and
 *     both are kept then. Only an answer of replace renames over a file.
 *     Where a kernel or a card's driver has no such rename, the name is
 *     looked at right before a plain one, and that moment stays open.
 *   - A name is removed or written over only once no leftover can be a
 *     second name of the same file, after a rename that the power cut off
 *     (fop_spare): such a one is put aside first, hidden, and never touched
 *     again. A folder with one in it is not removed.
 *   - A place the system keeps for itself (the folders it runs files
 *     from are read only to an app) is told apart from a failure: the plan
 *     refuses a job that would write into one or take something out of one
 *     for good (FOP_E_KEPT), and a write that is refused later ends the job
 *     with the same word. A copy out of such a folder works.
 *   - A link is never gone through. A copy and a move leave what is
 *     neither a file nor a folder where it is; a delete removes it.
 *
 * The file is the unit: a stop or a failure leaves the files that went
 * where they went, the file in hand as if never started, and the rest
 * untouched. A folder stopped in the middle is in both places then, each
 * with its files; the same job again, with replace, takes the rest.
 *
 * This file has no screen in it: plain C and POSIX, so the checks drive it
 * on a scratch folder (apps/files/check/). A job runs on the caller's
 * thread until it ends (fop_run); Files runs it on a thread of its own and
 * reads how far it is with fop_progress_of, and stops it with fop_stop. */
#ifndef FILES_FOPS_H
#define FILES_FOPS_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

/* The start of a part's name, in the folder its file is going to. A part
 * left by a pulled card or the power is one of these, and nothing else is. */
#define FOP_PART_PREFIX ".files-part-"

/* The bytes a name can have, on every card */
#define FOP_NAME_MAX 255

/* The room a job leaves on a card, for the system's own writes (a save, the
 * library): a job that would leave less is refused before it starts */
#define FOP_ROOM_KEPT (32LL * 1024 * 1024)

typedef enum { FOP_COPY, FOP_MOVE, FOP_DELETE } fop_kind;

/* What to do with a name that is in the folder already */
typedef enum {
	FOP_CLASH_ASK,      /* not said yet: fop_run refuses, with FOP_E_CLASH */
	FOP_CLASH_KEEP_BOTH,/* the new one is "name 2.ext", "name 3.ext" ... */
	FOP_CLASH_REPLACE   /* a file over a file; a folder into the folder there */
} fop_clash;

typedef enum {
	FOP_OK,
	FOP_E_ARGS,     /* nothing to do, or a path that is no path */
	FOP_E_SAME,     /* a move into the folder the items are in */
	FOP_E_INSIDE,   /* a folder into itself, or into a folder in it */
	FOP_E_CLASH,    /* a name is there already and nobody said which way */
	FOP_E_ROOM,     /* not enough room, before the start or in the middle */
	FOP_E_GONE,     /* the card, the folder or the file is not there now */
	FOP_E_NAME,     /* a name the card cannot hold */
	FOP_E_EXISTS,   /* rename, new folder: the name is taken */
	FOP_E_KEPT,     /* the system keeps this place: nothing is written there (a
	                 * read-only card or folder, EROFS, or one that may not be
	                 * written, EACCES) */
	FOP_E_IO,       /* any other failure; fop_result's `sys` has errno */
	FOP_E_MEMORY
} fop_err;

typedef enum {
	FOP_PLANNED,    /* made, not run yet */
	FOP_DONE,       /* every item is where it was asked to be */
	FOP_STOPPED,    /* fop_stop: what was done stays, the rest is untouched */
	FOP_FAILED      /* an error: the same promise as a stop */
} fop_state;

/* How far a job is. Items are what the caller named; files and bytes are
 * what is in them. `name` is the item in hand. */
typedef struct {
	int       items, items_done;
	long      files, files_done;
	long long bytes, bytes_done;
	char      name[256];
} fop_progress;

typedef struct {
	fop_state state;
	fop_err   err;          /* FOP_OK unless state is FOP_FAILED */
	int       sys;          /* errno of the call that failed, or 0 */
	int       items_done;   /* items that are wholly done */
	bool      changed;      /* something on the card is not as it was: a name was given or
	                         * taken away, also where the call after it failed. False: a run
	                         * that did not end well changed nothing. */
	int       skipped;      /* entries left where they were: for a copy and a move what is neither
	                         * file nor folder, and for each kind a name put aside (fop_kept) */
	char      path[1024];   /* what the error is about, or "" */
	char      first[1024];  /* where the first item landed (copy, move), or "" */
} fop_result;

/* What a check puts in the engine's way. Every member may be NULL. */
typedef struct {
	/* The room in the card of `dir`, in bytes; NULL: statvfs */
	long long (*free_bytes)(void *ctx, const char *dir);
	/* write(2)'s place: returns as write does, with errno. A check fails
	 * a card with it in the middle of a file. */
	ssize_t (*write)(void *ctx, int fd, const void *buf, size_t n);
	/* rename(2)'s place where a move takes an entry to its folder, in
	 * fop_rename, and at each rename of the editor's (edit.h): returns as
	 * rename does, with errno. A check says EXDEV with it, as a card
	 * mounted at two places does, and EEXIST, as the system says of a name
	 * that had to be free and was taken meanwhile, fails a save at each of
	 * its renames, and answers as Linux does for one entry's two spellings. */
	int (*rename)(void *ctx, const char *from, const char *to);
	/* fsync(2)'s place for the folder `dir`, once a name in it has changed:
	 * returns as fsync does, with errno. A check fails a card with it that
	 * took a name and does not confirm it. */
	int (*sync)(void *ctx, const char *dir);
	/* fsync(2)'s place for the entry itself, a file or a folder, that was just
	 * given the name `path`: returns as fsync does, with errno. A check
	 * refuses it, and reads the order of the calls. */
	int (*sync_entry)(void *ctx, const char *path);
	/* Before each entry of the folder `dir` is read where the app itself
	 * reads one (dir.c): 0 goes on, and -1 with errno is a readdir(3) that
	 * failed there. A check fails a card with it in the middle of a folder. */
	int (*read)(void *ctx, const char *dir);
	/* After each piece written, each entry moved and each entry removed:
	 * a check stops the job here */
	void (*tick)(void *ctx);
	void *ctx;
	/* A move copies and then removes, as between two cards, also inside
	 * one file system. Without it the engine asks the system which it is. */
	bool other_card;
} fop_hooks;

typedef struct fop fop;

/* Plan a job on `n` paths. `dest` is the folder they go into (NULL for
 * FOP_DELETE). It reads what is there, adds up the files and the bytes,
 * and refuses what can never work: *err says why, and NULL comes back.
 * Room is checked here and again by fop_run, where bytes are written (a
 * copy, a move to another card). A copy into the folder an item is in is
 * kept beside it ("name 2") with no question. `hooks` may be NULL and is
 * copied. */
fop *fop_plan(fop_kind kind, const char *const *paths, int n, const char *dest,
              const fop_hooks *hooks, fop_err *err);

/* How many of the items have their name in `dest` already, or the name of
 * an item before them */
int fop_clashes(const fop *job);

/* Say which way for those names. Before fop_run. */
void fop_set_clash(fop *job, fop_clash way);

/* Do it, until it is done, stopped or failed. Once for a job. */
fop_result fop_run(fop *job);

/* What a move moved, for whoever keeps something by a path: where each thing
 * was and where it is, in the order it went. Only what is wholly done is in
 * it: a thing that failed or was stopped, or whose original is still there,
 * is not. A folder that went whole is one entry for all that was in it; of
 * one that did not (a stop, something left out, a folder of its name that
 * took its files) each thing in it that went has an entry of its own.
 * fop_keep_moves before fop_run, or nothing is kept: an unpack's move out of
 * its part folder is nobody's. fop_moves once it has ended, good until
 * fop_free: how many. */
typedef struct {
	char *from, *to;
	bool  folder;
} fop_moved;
void fop_keep_moves(fop *job);
int fop_moves(const fop *job, const fop_moved **moves);

/* Ask a running job to stop, from any thread: it ends at its next piece
 * (one write to the card), or between two entries. The file in hand is as
 * if never started. */
void fop_stop(fop *job);

/* How far it is, from any thread */
void fop_progress_of(fop *job, fop_progress *out);

void fop_free(fop *job);

/* ---- The small ones, done at once ---- */

/* Whether a card can hold `name`: not empty, not "." or "..", at most
 * FOP_NAME_MAX bytes, none of \ / : * ? " < > | or a control character, no
 * space or dot at its end, not a part's name (FOP_PART_PREFIX), which
 * the sweep would remove, and not one that is put aside (fop_kept) */
bool fop_name_ok(const char *name);

/* A name for `name` that is free in `dir`: itself, or "stem 2.ext",
 * "stem 3.ext" ... for a file, "name 2", "name 3" ... for a folder, whose
 * dots are no ending. A stem too long for the number gives way to it, at a
 * whole character. False where there is none or it does not fit `room`. */
bool fop_free_name(const char *dir, const char *name, bool folder, char *out, size_t room);

/* Give `old` in `dir` the name `name`. FOP_E_EXISTS where another entry has
 * it (a change of capitals alone is no other entry; a second name of the
 * same file is). FOP_OK for such a change only where the folder reads back
 * the new spelling: a kernel that says done and changes nothing (Linux, on
 * FAT and exFAT) is given it in two renames, by way of a name that is free.
 * Whatever fails, the entry is whole: under its old name, or where the card
 * takes no rename back either, under that free one ("name 2"). `hooks` may
 * be NULL. */
fop_err fop_rename(const char *dir, const char *old, const char *name, const fop_hooks *hooks);

/* Make the folder `name` in `dir` */
fop_err fop_new_folder(const char *dir, const char *name);

/* Remove the parts a dead job left in `dir` (not in the folders in it).
 * Returns how many. Not while a job writes into `dir`: its part is one. One
 * that can be a file of `dir` under a second name is put aside (fop_spare). */
int fop_sweep_parts(const char *dir);

/* ---- One file under two names ----
 *
 * Power that goes between two syncs of a move leaves the entry under both its
 * names on FAT and exFAT: to remove one, or to write over it, frees the
 * clusters of both, and to rename one frees nothing. So before anything is
 * removed or written over, what can be its second name is put aside: renamed
 * to .<name>.zyperos-kept (then 2 to 9) beside the entry <name> it is of,
 * hidden. That entry still has the same data, so where it is to go itself
 * it is put aside too, beside the first. Every caller asks here. */

/* Whether `name` is one put aside, by this app or by the launcher (whose
 * numbers go to 9999): never listed, removed, replaced or copied. A folder
 * with one in it stays. */
bool fop_kept(const char *name);
/* The leftover `left` (a part, an unpack's part folder, an old file) that is
 * to go, held to the entries of `dir`, where it was going: what in it can be
 * one of them under a second name is put aside. 1: `left` itself was. 0: it
 * can be removed. -1 with errno: not known, or the card did not take the
 * rename, and nothing of it or beside it is to be removed. */
int fop_spare(const char *left, const char *dir, const fop_hooks *hooks);
/* fop_spare for each part and part folder in `dir`, before a file of `dir` is
 * removed or written over: 0, or -1 with errno */
int fop_spare_in(const char *dir, const fop_hooks *hooks);
/* The entry `path` is to be removed or written over, and one of its own
 * hidden names can be on its data: it is put aside itself. 1: it was, its name
 * is free, and `*held` (where it is not NULL) is the path it has now, for
 * fop_step_back or free(). 0: it has no such name, and is as it was. -1 with
 * errno: not known, or not taken by the card, and it is not to be removed or
 * written over. What takes its name is whole on the card first. */
int fop_step_aside(const char *path, const fop_hooks *hooks, char **held);
/* ...and what was to take its name did not: `held` has the name `path` again.
 * Frees `held`, which can be NULL, and leaves errno as it is. */
void fop_step_back(char *held, const char *path, const fop_hooks *hooks);
/* Remove the file or the link `path`: 0, it is removed; 1, it was put aside
 * instead (fop_step_aside); -1 with errno, it is still there */
int fop_remove(const char *path, const fop_hooks *hooks);

/* Put the file or the folder at `path` on the card, itself: what a name it was
 * just given points at. -1 with errno. The folder's own sync comes after it. */
int fop_sync_entry(const fop_hooks *hooks, const char *path);

/* rename(2) onto a name that must be free: it never lands on an entry that
 * is there, also one another program made since the caller looked. -1 with
 * EEXIST where one is there, and nothing is changed. */
int fop_rename_free(const char *from, const char *to);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SYNCOLDER_H
#define ZYPEROS_SYNCOLDER_H

/* What ZyperOS itself puts into a shared folder's older copies (.stversions),
 * beside what Syncthing puts there: kept the 30 days the pages say.
 *
 * Syncthing's Staggered File Versioning (lib/versioner in 2.2.0) goes by the
 * time after a name's last "~", and by the name without it, which is the file
 * the version is of. Of one file's versions it removes each that is nearer to
 * the one before it than 30 seconds in its first hour, an hour in its first
 * day and a day after that, and each older than 30 days. So a copy of ours has
 * a name of its own and the time it goes there:
 *
 *   one file      "Moss Knight~20261226-013000~20261226-013000.srm", beside
 *                 the game's other versions. To Syncthing a version of
 *                 "Moss Knight~20261226-013000.srm": put back from its own
 *                 page it lies beside the save, never over it.
 *   a save of     a folder, "ULUS10041DATA00 20261226-013000", with the files
 *   many files    in it by their paths, each named as Syncthing names one.
 *
 * A file goes there as a copy, and is removed from where it was last. exFAT
 * and FAT32 rename by a new entry and the old one taken away, in no order: a
 * rename that is ended in the middle leaves neither name, or two on one data.
 * So the only copy of a save is never what moves.
 *
 * A copy has its own name from the first byte, so a note in the same folder
 * says which one is being made, with its length and its sum: written out
 * before the copy, gone once the copy is on the card. A copy that a note names
 * and whose bytes are others is a part, and goes (its source is still there).
 * One whose bytes are the note's is whole, and stays: a note can show an
 * earlier one's bytes, when its own were never written.
 *
 * Nothing here replaces an older copy, and each step is out on the card before
 * the next one. POSIX only, no SDL. */

#include <stdbool.h>
#include <stddef.h>
#include <sys/stat.h>
#include <time.h>

/* "20261226-013000" and its end: Syncthing's time in a name, local */
#define SYNCOLDER_STAMP 16

void syncolder_stamp(time_t t, char out[SYNCOLDER_STAMP]);
/* `file` as Syncthing names a version of it at `t`: "Moss Knight~<t>.srm" */
void syncolder_name(const char *file, time_t t, char *out, size_t n);
/* Whether `version` is an older copy of `file`, a name with no folder: by one
 * time or by two. In any case of letters. */
bool syncolder_of(const char *file, const char *version);

/* A file as it was looked at, so that only that one is replaced or removed: a
 * copy takes seconds, and a save that Sync or a game puts there meanwhile is
 * another file. It is held open, so no other file gets its number. Its length
 * and time are compared, not its bytes: those take the seconds once more. */
typedef struct { int fd; struct stat st; } syncolder_was;
/* `name` in `dir` as it is, fd -1 for none. False: not known. After either,
 * syncolder_seen */
bool syncolder_look(const char *dir, const char *name, syncolder_was *was);
bool syncolder_still(const char *dir, const char *name, const syncolder_was *was);
void syncolder_seen(syncolder_was *was);

/* Two names can be on one data: a rename that the power cut off, Syncthing's
 * or ours, of any file to any other name here. Removing or replacing either
 * gives back the place of both, and the second one makes a FAT32 card
 * read-only. So whatever is removed or replaced here goes through one question
 * first: has any other file of its folder, or of `also` (the folder the older
 * copies are in, or the saves'; NULL none), its length, its time and its bytes?
 * Then it is renamed instead, hidden, to a kept name of that other one
 * (src/leftover.h), which frees nothing and which nothing removes. A file that
 * was written a moment ago has data of its own: `own`, not asked. */

/* A copy of `name` in `dir` in the older copies in `vdir`, as one of `file`,
 * under a name nothing has (two of one second are a second apart) and with the
 * time `name` has. False when it could not be made whole; `name` stays as it is
 * either way. `made` (or NULL): the copy, syncolder_seen after it. A name with
 * no room for the second time on this card has one, as
 * Syncthing writes it, and Syncthing's thinning out then holds for it; the
 * files with a conflict copy always have the room, as the mark in a conflict
 * copy's name is longer. */
bool syncolder_copy(const char *dir, const char *name, const char *vdir, const char *file, syncolder_was *made);
/* The same, and then `name` is removed. False with `name` still there when the
 * copy could not be made, or `name` is another file since; or when the card did
 * not take the removal. */
bool syncolder_aside(const char *dir, const char *name, const char *vdir, const char *file);
/* `name` itself into the older copies, with no copy: for a file that is written
 * over in any case, on a card with no room for one. A power cut can leave the
 * two names on one data */
bool syncolder_move(const char *dir, const char *name, const char *vdir, const char *file, const syncolder_was *was);
/* `name` in `dir` removed, if it is `was` still, and that out on the card. */
bool syncolder_gone(const char *dir, const char *name, const char *also, const syncolder_was *was, const syncolder_was *own);

/* The bytes of `from` in `fdir` under the name `name` in `dir`, as a save is
 * written (a part beside it, written out, then the name), with `from`'s time,
 * or with the time it is (`now`). `from` stays. Only while `name` is `was`
 * still. False: `name` is as it was, or another file, or the card did not say
 * that it has the new one. `put`: the new one, held, syncolder_seen after it */
bool syncolder_over(const char *fdir, const char *from, const char *dir, const char *name, bool now, const char *also,
                    const syncolder_was *was, const syncolder_was *own, bool spare, syncolder_was *put);

/* Whether `name` can be read to its end; true too when it is not there. One
 * that can't has no copy, so it is never removed or replaced: it stays as it
 * is, or where its name is needed it is renamed, hidden, to a kept name of its
 * own beside it, which nothing removes (syncolder_over's `spare`, at the last
 * moment; syncolder_spare) */
bool syncolder_reads(const char *dir, const char *name);
bool syncolder_spare(const char *dir, const char *name, const syncolder_was *was);

/* The same bytes in both files of `dir` (or a path from it). False too when one can't be read. */
bool syncolder_same(const char *dir, const char *a, const char *b);

/* What a copy that was not ended left in `vdir`, ended. Each copy asks this
 * first, and the list of older copies. False when the card would not have it:
 * `part` (or NULL) is then the name that is not to be used ("" none known). */
bool syncolder_end(const char *vdir, char *part, size_t n);

/* The folder of `save` at the time `stamp`: "<vdir>/<save> <stamp>"; a long
 * name is cut. False when it does not fit in `out`. */
bool syncolder_folder(const char *vdir, const char *save, const char *stamp, char *out, size_t n);
/* `part`, a folder in `vdir` with all of a save's files in it, becomes that of
 * `save` now, by one rename and under a name nothing has. So a folder with a
 * time in its name is a whole one. */
bool syncolder_gathered(const char *vdir, const char *part, const char *save);

#endif

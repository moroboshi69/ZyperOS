/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_IMMICHUP_H
#define ZYPEROS_IMMICHUP_H

/* What of the card is in Immich, and what is not (DESIGN.md 11.68, "The
 * backup"): the list on the card, .album/backup.txt, and the screenshots and
 * recordings that are not in it. No network and no SDL: src/immichd.c sends,
 * and tools/immich-check.c holds this (make check-immich).
 *
 * The list's first line says whose it is: "immich <account id> <address>".
 * The account's id decides, since a home server's address can change under
 * it; the address is there to be read. Then a line a file, "<SHA-1>\t<its
 * size>.<its time>\t<path from the card's root>", once the server has it and
 * it is in its album. The queue is every screenshot and recording with no
 * line, so nothing has to be kept of what waits. A path can come again with
 * another picture in it (OpenBOR takes the first free number, and a clock can
 * go back), so a line is a file's only while its size and its time are the
 * file's too; one that only looks other is known by its SHA-1, and is not
 * sent twice.
 *
 * A line is written after the server said yes, and at the list's end. A
 * power-off before it leaves a file the server has and the list has not: the
 * next run asks the server by the file's SHA-1, is told that it has it, and
 * writes the line. A power-off in the middle of a line leaves half of one,
 * which is no line, and the next write takes it off first.
 *
 * The list says what was handed over, once, and that keeps a picture deleted
 * in Immich from coming back by itself. Whether it is there still only the
 * server knows, so the list is held against it (src/immichd.c), and what it
 * said is a second file, .album/backup-seen.txt: "immich <account id>
 * <when>", then a line a file that is not as the list has it: "gone\t<SHA-1>",
 * "trash\t<SHA-1>" for one in Immich's trash, or "<when>\t<SHA-1>" for one
 * that went there since. A <when> is src/shotname.h's. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IMMUP_LIST ".album/backup.txt"
#define IMMUP_SEEN ".album/backup-seen.txt"

typedef struct immup_list immup_list;
typedef enum {
	IMMUP_NEW,        /* no list on this card */
	IMMUP_OURS,       /* this account's */
	IMMUP_OTHER,      /* another account's: left as it is, and not used */
	IMMUP_UNREAD      /* there is one, and the card would not give it: nothing is written over it */
} immup_whose;

/* The card's list, read for the account `user`; *l is the caller's to free
 * (immup_free), NULL with no memory. IMMUP_NEW gives an empty one. */
immup_whose immup_read(const char *card, const char *user, immup_list **l);
void immup_free(immup_list *l);
/* A list of this account's begun, in place of any other */
bool immup_begin(const char *card, const char *user, const char *url);

bool immup_has(const immup_list *l, const char *path);
/* A file of the same bytes is in the list, under whatever name */
bool immup_has_sha(const immup_list *l, const char *sha);
/* The lines of `n` files written at the list's end, on the card when it
 * returns; false when the card would not have them. immup_note puts one in
 * the list in memory, where a frame can ask for it at once. */
typedef struct {
	char path[256];       /* from the card's root, as src/album.h's */
	long when;            /* as src/shotname.h keeps a time */
	char sha[41];
	long size;            /* and its own time, in seconds: which file the path is */
	long mtime;
} immup_file;
bool immup_add(const char *card, const immup_file *f, int n);
void immup_note(immup_list *l, const immup_file *f);

/* A file the backup takes, by its path from the card's root: a screenshot
 * (Screenshots/<a folder>/<game> <time>.png) or a recording (the same name,
 * .mp4), or OpenBOR's own shot. Its game's part and its time (0 for
 * OpenBOR's, whose name has none); either may be NULL. */
bool immup_takes(const char *path, char *game, size_t n, long *when);
/* The folder it is in: "SNES"; "" for OpenBOR's */
void immup_folder(const char *path, char *out, size_t n);

/* Every file it takes that is not in `l`, the oldest first, into *out (the
 * caller's to free); how many, -1 with no memory. A path of the list with
 * another file in it now waits too, and immup_has says no to it after. */
int immup_waiting(const char *card, immup_list *l, immup_file **out);
/* Every file of the list that is on the card, as the list has it: `path` and
 * `sha` of each, once, into *out (the caller's to free); how many, -1 with no
 * memory */
int immup_held(const char *card, const char *user, immup_file **out);
/* The SHA-1 the list has for `path`, when `file` is that very one still (it
 * may be in Recently Deleted by now); false for none */
bool immup_sha_of(const char *card, const char *user, const char *path, const char *file, char sha[41]);
/* No list yet, or nothing in it */
bool immup_empty(const immup_list *l);

/* What the server said of the list's files, last */
typedef struct immup_seen immup_seen;
typedef enum { IMMUP_S_GONE = 1, IMMUP_S_TRASH = 2 } immup_word;   /* any other: when it went there */
immup_seen *immup_seen_new(long when);
/* This account's on the card; NULL for none */
immup_seen *immup_seen_read(const char *card, const char *user);
bool immup_seen_write(const char *card, const char *user, const immup_seen *s);
void immup_seen_free(immup_seen *s);
void immup_seen_put(immup_seen *s, const char *sha, long word);
/* When the whole list was held against the server: 0 for never */
long immup_seen_when(const immup_seen *s);
/* How many are not there any more, and how many of those are in its trash */
int immup_seen_missing(const immup_seen *s, int *trash);
/* When the list's file `path` was last seen there: 0 when that is not known,
 * -1 when it is not there any more */
long immup_seen_path(const immup_seen *s, const immup_list *l, const char *path);
/* Those that are gone wait again. The ones in its trash do not: it would not
 * have a second one. */
void immup_forget_gone(immup_list *l, const immup_seen *s);

/* A file's SHA-1, in hex; false when it cannot be read whole, or `stop`
 * says so */
bool immup_sha(const char *path, char out[41], bool (*stop)(void *), void *ctx);

#endif

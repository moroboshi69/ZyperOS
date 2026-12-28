/* SPDX-License-Identifier: MIT */
/* kept.h: what the shelf knows of each book, kept between starts.
 *
 * A book's name, its author and its cover are inside its file, and a file
 * that is no EPUB is read whole to find them. So they are kept: a list of
 * the books, and each cover as the book has it in a file of its own. A
 * start then reads the folders and the list, and no book it knows.
 *
 * The list is text: "books-shelf 1", then "by" and the version of Books
 * that wrote it, then a line a book with its size, its time in seconds, its
 * bad mark (a bk_err), its cover mark, its path, its title and its author
 * with a tab between two, and last "end N" with the number of books. A book
 * this version could not open may open in the next: a list by another
 * version loses its bad marks (kept_by), and those books are read again. The books are in the order of their paths. It is taken
 * whole or not at all: it can be made again from the books, so a list with
 * one thing wrong in it is no list. What is read here is exactly what is
 * written here, byte for byte.
 *
 * Nothing here is SDL's or the SDK's: check/kept-check.c links it alone. */
#ifndef BOOKS_KEPT_H
#define BOOKS_KEPT_H

#include <stdbool.h>
#include <stddef.h>

#define KEPT_MOST (4u << 20)    /* the list's size at most, in bytes */
#define KEPT_LINE_MOST 8192     /* a book's line at most: a longer one is not kept */
#define KEPT_NAME 64            /* room for a cover file's name */
#define KEPT_BY 32              /* room for the version that wrote a list */

enum {
	KEPT_NO_COVER,
	KEPT_COVER,             /* it is a file in the folder of covers */
	KEPT_COVER_IN_BOOK      /* too large to keep: it is read from the book when it is shown */
};

typedef struct {
	char *path;             /* as the shelf has it (shelf_book.path) */
	char *title, *author;
	long long size, time;   /* the file's, when the book was read */
	int bad;                /* why it did not open: a bk_err, 0 for one that opens */
	int cover;
	bool here;              /* the shelf has found it in this run: the others are not written */
	bool loose;             /* known in this run and never written: the next start reads the book again */
} kept_book;

typedef struct {
	kept_book *books;       /* by path, no path twice */
	int n, room;
	char by[KEPT_BY];       /* the version of Books that wrote it; "" for a list that was never written */
} kept_list;

/* Read the list in `file`. False, with an empty list, where there is none or
 * anything in it is not as it is written. No book in it is `here` yet. */
bool kept_read(const char *file, kept_list *list);

/* Write the books of the list that are `here` and not loose, whole or not at
 * all. A book whose path has a tab or a line's end in it is left out. */
bool kept_write(const char *file, const kept_list *list);

/* The list is this version's from now on. Where another version wrote it,
 * the books that one could not open leave it. True where it was another's. */
bool kept_by(kept_list *list, const char *version);

/* The book of this path, whatever its size and time, or NULL. It is good
 * until the next kept_put or kept_drop. */
kept_book *kept_find(const kept_list *list, const char *path);

/* What was read of a book put in the list, in the place of what was there
 * of this path. It is `here`. NULL with no memory, and the list is as it was. */
kept_book *kept_put(kept_list *list, const char *path, long long size, long long time, const char *title, const char *author, int bad, int cover);

/* The book of this path is gone */
void kept_drop(kept_list *list, const char *path);

void kept_free(kept_list *list);

/* The name of a book's cover file: of its path, its size and its time, so
 * that a book that changed has another */
void kept_cover_name(const char *path, long long size, long long time, char out[KEPT_NAME]);

/* Remove from the folder of covers each file that is no cover of a book that
 * kept_write writes */
void kept_sweep(const char *dir, const kept_list *list);

/* A file written whole or not at all, and on the card when this says true */
bool kept_write_file(const char *to, const void *bytes, size_t n);

#endif

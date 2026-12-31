/* SPDX-License-Identifier: MIT */
/* epub.h: an EPUB opened: what it is, what it holds, and in which order.
 *
 * EPUB 2 and 3. The archive's container names the package file; the
 * package names the book (title, author, language), lists its files, and
 * puts some of them in reading order, the spine. The contents come from
 * EPUB 3's navigation file where there is one and from EPUB 2's NCX
 * otherwise. Every path is made whole here, from the folder of the file
 * that named it, so the rest of the reader asks for a file by one name.
 *
 * A book whose pages are encrypted is refused as locked. One that encrypts
 * only its fonts opens: the reader sets its own faces. */
#ifndef BOOKS_EPUB_H
#define BOOKS_EPUB_H

#include <stddef.h>

#include "err.h"
#include "unzip.h"

typedef struct {
	char *id;       /* as the package names it */
	char *path;     /* in the archive, whole */
	char *type;     /* its media type, "" where none is given */
} bk_item;

typedef struct {
	char *title;
	char *path;     /* the file it is in */
	char *part;     /* the place inside it (an id), "" for its start */
	int depth;      /* 0 for a chapter, 1 for what is under one */
} bk_nav;

typedef struct {
	bk_zip *zip;            /* NULL for a book made from parts (the checks) */
	char *title, *author, *language, *about;   /* "" where the book says none */
	bk_item *items;
	int n_items;
	int *spine;             /* items, in reading order */
	int n_spine;
	bk_nav *toc;            /* none where the book has no contents */
	int n_toc;
	int cover;              /* the item that is its cover's picture, or -1 */
	int nav, ncx;           /* the items that hold its contents, or -1 */
	int right_to_left;      /* its pages go from right to left */
} bk_epub;

/* Open the book at `path`. NULL where it cannot, with the reason in *why
 * (which may be NULL). */
bk_epub *bk_epub_open(const char *path, bk_err *why);

/* The same from an archive that is open, which is the book's from this call
 * on: closed with it, and here where the book does not open. A NULL archive
 * gives NULL with *why as it was given. */
bk_epub *bk_epub_open_zip(bk_zip *zip, bk_err *why);

/* Close it. NULL does nothing. */
void bk_epub_close(bk_epub *book);

/* The file of place `i` of the reading order as UTF-8 from malloc, a 0
 * after it, its length in *n; NULL where it cannot (*why) */
char *bk_epub_text(bk_epub *book, int i, size_t *n, bk_err *why);

/* A book from its package file alone, and its navigation file and NCX
 * where given (NULL for none), each as text; `dir` is the folder the
 * package is in ("" or "OEBPS/"). What open does once the archive is read,
 * for the checks. NULL with no memory. */
bk_epub *bk_epub_from_parts(const char *dir, const char *package, size_t package_n,
                            const char *nav, size_t nav_n, const char *ncx, size_t ncx_n);

/* `href` as a file named in the folder `dir` names it: its escapes read,
 * "./" and "../" worked out (never above the archive's top), and what is
 * after a "#" given apart in *part (from malloc, "" for none; may be
 * NULL). The path is from malloc; NULL with no memory. */
char *bk_epub_path(const char *dir, const char *href, size_t href_n, char **part);

#endif

/* SPDX-License-Identifier: MIT */
/* other.h: a book that is one file and no EPUB.
 *
 * Plain text (.txt), a web page (.html, .htm, .xhtml) and a FictionBook
 * (.fb2, and one inside a .fb2.zip). Each is made
 * into what an EPUB is, in memory: an archive with a package and the text
 * as pages of the book's own kind, which the rest of the reader then reads
 * as it reads any book. Nothing is written to the card.
 *
 * Plain text is read as UTF-8, UTF-16 by its mark, or Windows-1252, and cut
 * into parts of some tens of kilobytes at a paragraph's end, so that a very
 * long text opens a part at a time. A blank line ends a paragraph; in a
 * text with no blank lines every line is one. A web page is one part, as it
 * is; pictures beside it on the card are not shown. The book's name is the
 * page's title where it has one, else the file's name.
 *
 * A FictionBook is XML of its own: its name, author, language and what it
 * says of itself from its description, each section of a body a part (a
 * deeper one too where the part is long), a section's title a heading and
 * an entry of the contents, a link to a note the note's mark, and its
 * pictures (base64 at the file's end) files of the archive, the cover among
 * them. Read as UTF-8, UTF-16 by its mark, or Windows-1251 where its first
 * line names it. It is read as a book's XML is read: whatever its tags do,
 * it gives pages. A file with no body is no book. */
#ifndef BOOKS_OTHER_H
#define BOOKS_OTHER_H

#include <stddef.h>

#include "epub.h"

/* Whether the reader opens a file of this name, by its end */
int bk_book_name(const char *name);

/* What a file of this name is, for a book's page: "EPUB", "TXT", "HTML", "FB2" */
const char *bk_book_kind(const char *name);

/* Open the book at `path`, of any kind the reader opens; as bk_epub_open */
bk_epub *bk_book_open(const char *path, bk_err *why);

/* The same for a reading that may be asked to give way: once `*stop` is
 * not 0, a text or a FictionBook is read no further, nothing more is made
 * of it, and what was made is given back; NULL then, and `why` says
 * nothing of the book. For a thread that reads books while the loop may
 * want the memory for the book the player opens. An EPUB is opened as
 * always: it is read in small parts. */
bk_epub *bk_book_open_stop(const char *path, bk_err *why, const volatile int *stop);

/* The same for a file's `n` bytes, named `name`: for the checks. Not for
 * an EPUB, which is NULL with BK_NOT_A_BOOK here. */
bk_epub *bk_book_from_bytes(const char *name, const void *bytes, size_t n, bk_err *why);

#endif

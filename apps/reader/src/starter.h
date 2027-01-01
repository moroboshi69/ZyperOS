/* SPDX-License-Identifier: MIT */
/* starter.h: the books the reader comes with, put where every book is.
 *
 * The pack carries a few free books (data/books/). At the first start they
 * are copied into the card's Books folder, so that they are files like any
 * other: File Transfer shows them, Remove Book deletes them, and one that
 * was deleted does not come back, since the copy is made once. */
#ifndef BOOKS_STARTER_H
#define BOOKS_STARTER_H

/* Copy every ".epub" of the folder `from` into the folder `to`, a file that
 * is there already left as it is. Each copy is whole or not there: it is
 * written under another name and given its own at the end. Returns how
 * many were copied, or -1 where a copy failed (the card is full, or out);
 * the ones before it stay. */
int bk_starter_copy(const char *from, const char *to);

#endif

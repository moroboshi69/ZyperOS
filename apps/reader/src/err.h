/* SPDX-License-Identifier: MIT */
/* Why a book did not open, as the reader's parts say it to each other. The
 * screens turn each into words: a read that failed is "the card is out"
 * (a second card can be pulled while the reader runs), and everything else
 * is said of the book, which stays on the shelf with its mark. */
#ifndef BOOKS_ERR_H
#define BOOKS_ERR_H

typedef enum {
	BK_OK = 0,
	BK_NO_FILE,      /* there is no such file */
	BK_READ,         /* the card gave an error, or less than it promised */
	BK_NOT_A_BOOK,   /* not a format the reader opens */
	BK_DAMAGED,      /* the file is not whole, or its parts disagree */
	BK_TOO_LARGE,    /* a part larger than the reader takes */
	BK_LOCKED,       /* encrypted: a store's lock */
	BK_SCRIPT,       /* in a script from right to left, or whose letters join: not set yet */
	BK_NO_MEMORY
} bk_err;

/* One sentence for the log, never for the screen */
const char *bk_err_text(bk_err e);

#endif

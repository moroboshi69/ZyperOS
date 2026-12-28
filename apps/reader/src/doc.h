/* SPDX-License-Identifier: MIT */
/* doc.h: a page of a book as the reader sets it: blocks of text, each with
 * its runs.
 *
 * A book's XHTML is turned into a list of blocks, one after another: a
 * paragraph, a heading, a line of a poem, a list's item, a table's row, a
 * picture, a rule. A block's text is plain UTF-8, its spaces already folded,
 * with "\n" where the book forces a line to end; its runs say which bytes
 * are italic, bold, a link. What the book's CSS and tags say of it is kept
 * as a few facts (css.h), each marked as said or not, so the reader's own
 * page style fills in only what the book left open.
 *
 * Nothing here knows a typeface or a page's size: the same blocks are laid
 * out again when the person changes the type. A place in a book is a block
 * and a byte of its text, which a new size does not move. */
#ifndef BOOKS_DOC_H
#define BOOKS_DOC_H

#include <stddef.h>

#include "css.h"

enum { BK_BLOCK_TEXT, BK_BLOCK_PICTURE, BK_BLOCK_RULE };

/* A run's marks: a bit each */
enum {
	BK_RUN_ITALIC = 1 << 0, BK_RUN_BOLD = 1 << 1, BK_RUN_SMALL = 1 << 2, BK_RUN_CAPS = 1 << 3,
	BK_RUN_UNDER = 1 << 4, BK_RUN_STRIKE = 1 << 5, BK_RUN_SUPER = 1 << 6, BK_RUN_SUB = 1 << 7,
	BK_RUN_MONO = 1 << 8, BK_RUN_LARGE = 1 << 9
};

typedef struct {
	unsigned start, len;    /* bytes of the block's text */
	unsigned short marks;   /* BK_RUN_* */
	short link;             /* which of the page's links it is, or -1 */
} bk_run;

enum { BK_ITEM_NONE, BK_ITEM_BULLET, BK_ITEM_NUMBER };

typedef struct {
	unsigned char kind;         /* BK_BLOCK_* */
	unsigned char heading;      /* 1 to 6 for <h1> to <h6>, else 0 */
	unsigned char align;        /* BK_ALIGN_*, where `said` has BK_SET_ALIGN */
	unsigned char pre;          /* spaces and line ends as written */
	unsigned char break_before; /* a page starts with it */
	unsigned char item;         /* BK_ITEM_*: a list's item, with its mark */
	unsigned char cell;         /* a table's row: its cells are apart by a tab */
	unsigned said;              /* BK_SET_INDENT, _TOP, _BOTTOM, _ALIGN: the book said it */
	short number;               /* a numbered item's number */
	short indent, top, bottom;  /* hundredths of an em, where said */
	short left;                 /* the left side, with every quote and list it is in */
	char *text;                 /* a picture's is its words (alt), or "" */
	unsigned text_n;
	bk_run *runs;
	int n_runs;
	char *src;                  /* a picture's file in the archive, else NULL */
} bk_block;

typedef struct {
	char *id;
	int block;                  /* the block it is in or before (may be n_blocks: the end) */
	unsigned at;                /* the byte of that block's text */
} bk_anchor;

typedef struct {
	char *path, *part;          /* as epub.h's contents: a file and a place in it */
	unsigned char note;         /* the book marks it as a note's mark */
} bk_link;

typedef struct {
	bk_block *blocks;
	int n_blocks;
	bk_anchor *anchors;
	int n_anchors;
	bk_link *links;
	int n_links;
} bk_doc;

/* Gives a style sheet the page names: its text from malloc with its length
 * in *n, or NULL for one it does not have */
typedef char *(*bk_doc_sheet)(void *ctx, const char *path, size_t *n);

/* Read `n` bytes of XHTML, a file in the folder `dir` ("OEBPS/text/"), into
 * blocks. `sheet` (which may be NULL) is asked for each sheet the page
 * links, the first 32 of them. NULL with no memory. */
bk_doc *bk_doc_read(const char *text, size_t n, const char *dir, bk_doc_sheet sheet, void *ctx);

void bk_doc_free(bk_doc *doc);

/* The anchor named `id`, or NULL */
const bk_anchor *bk_doc_anchor(const bk_doc *doc, const char *id);

#endif

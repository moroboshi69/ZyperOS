/* SPDX-License-Identifier: MIT */
/* layout.h: a page's blocks (doc.h) set as lines on pages.
 *
 * The layout knows a box in units, the type's size and how wide a piece of
 * text is, which it asks through `measure`: it draws nothing and knows no
 * typeface, so it runs with no screen, and the checks give it a measure of
 * their own. It gives pieces: a word, or a part of one, with the place of
 * its left end and its baseline on its page; a picture with its box; a
 * rule; a list item's mark. Drawing a page is drawing its pieces.
 *
 * A line is filled word by word and broken at a space, after a hyphen that
 * is written, at a soft hyphen, between two Chinese or Japanese characters,
 * and where `hyphens` allows inside a word. A justified line that ended by
 * being full has its spaces opened to the box's edge, unless they would
 * open too far, and then it stays ragged.
 *
 * A page's place is the block and the byte it starts with. The same blocks
 * at another size give other pages, and the page of a place is asked for
 * again (bk_layout_page_of): that is how a place is kept.
 *
 * A long file need not be set at once: a layout is started and set on in
 * parts, a block (a paragraph) at the least, and its first pages are whole
 * and final while the rest is still to come. Set in parts or at once, the
 * pages are the same. */
#ifndef BOOKS_LAYOUT_H
#define BOOKS_LAYOUT_H

#include <stddef.h>

#include "doc.h"

/* How wide `n` bytes of text are, in units, set with `marks` (BK_RUN_*) in
 * a heading of level `heading` (0: the body). The size a mark or a heading
 * sets is the measurer's own to apply, as the drawer applies it. */
typedef float (*bk_measure)(void *ctx, unsigned marks, int heading, const char *text, size_t n);

/* Where a word may be broken: for the `n` bytes of `word` (letters only),
 * set can[i] where a break may come after byte i. May be NULL. */
typedef void (*bk_hyphens)(void *ctx, const char *word, size_t n, unsigned char *can);

/* A picture's size in pixels; false for one that is not there */
typedef int (*bk_picture)(void *ctx, const char *src, int *w, int *h);

typedef struct {
	float width, height;    /* the text's box */
	float size;             /* the body's em */
	float line;             /* from one baseline of the body to the next */
	float ascent;           /* from a line's top to its baseline */
	float indent;           /* a paragraph's first line, in em, where the book says none */
	int justify;            /* the body's lines, where the book says no side */
	bk_measure measure;
	bk_hyphens hyphens;
	bk_picture picture;
	void *ctx;
} bk_page_style;

enum { BK_PIECE_TEXT, BK_PIECE_PICTURE, BK_PIECE_RULE, BK_PIECE_MARK };

typedef struct {
	float x, y;             /* its left end, and its baseline (a picture's or a rule's top) */
	float w, h;             /* how wide it is; a picture's height */
	int block;
	unsigned from, len;     /* the bytes of the block's text it is */
	unsigned short marks;   /* BK_RUN_* */
	short link;
	unsigned char kind;     /* BK_PIECE_* */
	unsigned char heading;
	unsigned char hyphen;   /* a hyphen is drawn after it */
	short number;           /* a mark's: 0 a bullet, else the item's number */
} bk_piece;

typedef struct {
	int first, count;       /* its pieces */
	int block;              /* its place: the block it starts in */
	unsigned at;            /* and the byte of that block */
} bk_page;

typedef struct {
	bk_piece *pieces;       /* (they move as more is set: keep no pointer over bk_layout_more) */
	int n_pieces;
	bk_page *pages;         /* one at least, even for a page with nothing */
	int n_pages;            /* the pages begun: the last is still being filled until all is set */
	int whole;              /* the pages that are whole and final: all of them once all is set */
	int blocks;             /* the blocks that are set */
	int done;               /* all is set (or memory ran out: what is there is all there is) */
	struct bk_setting *setting;     /* the layout's own, while it is not done */
} bk_layout;

/* Set all of `doc`. NULL with no memory. */
bk_layout *bk_layout_make(const bk_doc *doc, const bk_page_style *style);
void bk_layout_free(bk_layout *layout);

/* Start a layout of `doc` with nothing set yet. `doc` must stay until the
 * layout is done or freed; `style` is copied. NULL with no memory. */
bk_layout *bk_layout_start(const bk_doc *doc, const bk_page_style *style);

/* Set it on until `pages` pages are whole and `blocks` blocks are set, or
 * until all is. False with no memory: the layout is then done as it is. */
int bk_layout_more(bk_layout *layout, int pages, int blocks);

/* The page that holds the place (block, at): the last that starts at or
 * before it. It is the place's page once the place's block is set. */
int bk_layout_page_of(const bk_layout *layout, int block, unsigned at);

/* While not all is set: how many pages there will be, and the page of a
 * place, as near as what is set tells (by the bytes of text a page took so
 * far). Exact for what is set, and for all of it once it is done. */
int bk_layout_pages_near(const bk_layout *layout);
int bk_layout_page_near(const bk_layout *layout, int block, unsigned at);

/* How much larger a heading of `level` is than the body */
float bk_heading_scale(int level);

#endif

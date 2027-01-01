/* SPDX-License-Identifier: MIT */
/* markup.h: XML and XHTML as books write them, a token at a time.
 *
 * A book's files are meant to be XML and often are not: a tag left open, an
 * attribute with no quotes, an entity XML does not know, a stray "<". A
 * strict parser stops at the first of these and the book does not open, so
 * this one never stops: whatever the bytes are, it gives tokens until the
 * end and takes each byte once. What the tokens mean (which tag closes
 * which) is for the part that reads them.
 *
 * A token points into the text it was given, which must stay as it is
 * while the tokens are used. Names and values are as written: compare a
 * name with bk_name_is, and turn a value or a run of text into plain UTF-8
 * with bk_markup_decode. */
#ifndef BOOKS_MARKUP_H
#define BOOKS_MARKUP_H

#include <stddef.h>

typedef enum {
	BK_TOK_END,     /* no more */
	BK_TOK_OPEN,    /* <name ...>, and <name .../> with `closed` set */
	BK_TOK_CLOSE,   /* </name> */
	BK_TOK_TEXT     /* what is between tags */
} bk_tok_kind;

#define BK_ATTRS_MOST 24

typedef struct {
	const char *name, *value;
	size_t name_n, value_n;
} bk_attr;

typedef struct {
	bk_tok_kind kind;
	const char *name;       /* a tag's name, with its prefix if it has one */
	size_t name_n;
	int closed;             /* an open tag that closes itself */
	int raw;                /* text to take as it is: CDATA, a script's or a style's */
	const char *text;
	size_t text_n;
	bk_attr attr[BK_ATTRS_MOST];
	int n_attr;             /* attributes past BK_ATTRS_MOST are read past */
} bk_token;

typedef struct {
	const char *at, *end;
	const char *raw_until;  /* inside <script> or <style>: its name */
	size_t raw_until_n;
	/* Set after bk_markup_start for a file that is no page: there <style>
	 * is a tag like any other (a FictionBook marks words with it), and
	 * its inside is read as text and tags */
	int no_raw;
} bk_markup;

/* Start on `n` bytes of UTF-8 */
void bk_markup_start(bk_markup *m, const char *text, size_t n);

/* The next token; false, and BK_TOK_END in it, at the end */
int bk_markup_next(bk_markup *m, bk_token *token);

/* Whether a name is `want`, with no regard to the case of ASCII letters
 * and to a prefix before a colon: "dc:Title" is "title" */
int bk_name_is(const char *name, size_t n, const char *want);

/* The attribute `want` of an open tag, by the same rule; NULL for none */
const bk_attr *bk_attr_get(const bk_token *token, const char *want);

/* `n` bytes of a value or of text as plain UTF-8 in `out`: each entity
 * (&amp; &#233; &#xE9; &eacute; and the rest of HTML 4's) is its character,
 * one this reader does not know stays as written, and every run of spaces,
 * tabs and line ends is one space when `fold` is set. `raw` text has no
 * entities. It writes at most n bytes and a 0 after them (so `out` needs
 * n + 1), and returns how many it wrote. */
size_t bk_markup_decode(const char *text, size_t n, int raw, int fold, char *out);

/* A copy from malloc of a value or of text, decoded and folded, with no
 * space at either end; NULL with no memory */
char *bk_markup_copy(const char *text, size_t n);

/* ---- Bytes to UTF-8 ---- */

/* `n` bytes of a file as UTF-8 from malloc, a 0 after them, their count in
 * *out_n: UTF-8 as it is, less its mark; UTF-16 by its mark; and where the
 * bytes are not UTF-8, as Windows-1252, which is what an old file with
 * accents is. Every wrong sequence becomes U+FFFD. NULL with no memory. */
char *bk_to_utf8(const void *bytes, size_t n, size_t *out_n);

/* Write code point `c` as UTF-8 at `out` (4 bytes at most); how many */
int bk_utf8_put(unsigned long c, char *out);

#endif

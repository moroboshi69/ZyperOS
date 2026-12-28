/* SPDX-License-Identifier: MIT */
/* css.h: the part of a book's style sheets that a reader keeps.
 *
 * A book's CSS says a great deal that is not the reader's to follow: its
 * faces, its sizes in points, its colors, its widths. The person reading
 * chose those. What is kept is what the writer meant by the text: this is
 * italic, this is a heading, this line is centered, this paragraph has no
 * indent, a page starts here, this part is hidden. Everything else is read
 * past, and so is every rule the reader cannot place (a pseudo-class, an
 * attribute, a sibling), which is then as if the book had not written it.
 *
 * Selectors: a tag, a class, an id, together or alone ("p.note", "#top",
 * ".a.b"), one inside another ("div.poem p", and "a > b" taken as inside),
 * several with commas. Heavier selectors win over lighter, later over
 * earlier, as CSS has it; a style="" on the tag wins over both. */
#ifndef BOOKS_CSS_H
#define BOOKS_CSS_H

#include <stddef.h>

/* Which of bk_style's facts a rule sets: a bit each */
enum {
	BK_SET_SHOW = 1 << 0, BK_SET_ITALIC = 1 << 1, BK_SET_BOLD = 1 << 2, BK_SET_ALIGN = 1 << 3,
	BK_SET_INDENT = 1 << 4, BK_SET_TOP = 1 << 5, BK_SET_BOTTOM = 1 << 6, BK_SET_LEFT = 1 << 7,
	BK_SET_BREAK_BEFORE = 1 << 8, BK_SET_BREAK_AFTER = 1 << 9, BK_SET_CAPS = 1 << 10,
	BK_SET_LINE = 1 << 11, BK_SET_UPPER = 1 << 12, BK_SET_PRE = 1 << 13, BK_SET_MONO = 1 << 14,
	BK_SET_RAISE = 1 << 15, BK_SET_SIZE = 1 << 16
};

enum { BK_SHOW_INLINE, BK_SHOW_BLOCK, BK_SHOW_NONE };
enum { BK_ALIGN_START, BK_ALIGN_CENTER, BK_ALIGN_END, BK_ALIGN_JUSTIFY };
enum { BK_LINE_NONE, BK_LINE_UNDER, BK_LINE_THROUGH };
enum { BK_RAISE_NONE, BK_RAISE_SUPER, BK_RAISE_SUB };

typedef struct {
	unsigned set;               /* BK_SET_*: the fields a rule gave */
	unsigned char show;         /* BK_SHOW_* */
	unsigned char italic, bold, small_caps, upper, pre, mono;
	unsigned char align;        /* BK_ALIGN_* */
	unsigned char line;         /* BK_LINE_* */
	unsigned char raise;        /* BK_RAISE_* */
	unsigned char break_before, break_after;   /* a page starts, a page ends */
	signed char size;           /* -1 smaller than the text around it, 1 larger */
	/* Lengths in hundredths of an em of the text, held to what a small
	 * page can give: an indent to 3 em, a space above or under to 4, the
	 * left side to 6 */
	short indent, top, bottom, left;
} bk_style;

/* A tag as a selector sees it; its class is the attribute as written, the
 * names with spaces between them. None of the three need a 0 after them. */
typedef struct {
	const char *tag, *id, *classes;
	size_t tag_n, id_n, classes_n;
} bk_element;

typedef struct bk_css bk_css;

/* A book's sheets, empty; NULL with no memory */
bk_css *bk_css_new(void);
void bk_css_free(bk_css *css);

/* Add a sheet's rules after the ones there. False with no memory; a sheet
 * that is not CSS at all adds nothing and is true. */
int bk_css_add(bk_css *css, const char *text, size_t n);

/* How many rules are kept */
int bk_css_count(const bk_css *css);

/* Lay over `style` what the sheets say of the tag path[depth - 1], whose
 * tags around it are path[0] (the outermost) to path[depth - 2] */
void bk_css_match(const bk_css *css, const bk_element *path, int depth, bk_style *style);

/* Lay over `style` what a style="" attribute says */
void bk_css_inline(const char *text, size_t n, bk_style *style);

/* Lay `over` over `style`: each fact `over` sets */
void bk_style_lay(bk_style *style, const bk_style *over);

#endif

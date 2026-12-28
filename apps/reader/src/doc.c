/* SPDX-License-Identifier: MIT */
/* doc.c: XHTML into blocks and runs (doc.h). One pass over the page's
 * tokens with the tags that are open kept on a stack; a tag HTML closes by
 * itself (a <p> at the next <p>) is closed as a browser closes it. */
#include "doc.h"

#include <stdlib.h>
#include <string.h>

#include "epub.h"
#include "markup.h"

#define DEPTH_MOST 96       /* tags open at once; past it an outer one makes room */
#define BLOCKS_MOST 400000
/* What a page may take of sheets. Each link has its sheet read and parsed
 * again, so a short page that links one long sheet a thousand times would
 * hold the reader for minutes. A real page links a few, of some kilobytes. */
#define SHEETS_MOST 32              /* links followed */
#define SHEETS_BYTES_MOST (2u << 20) /* all of them, with the page's own <style> */

enum { TAG_INLINE, TAG_BLOCK, TAG_SKIP, TAG_VOID };

typedef struct {
	const char *name;
	unsigned char kind;
	unsigned short marks;       /* what it marks its text with */
	unsigned char heading;
} tag_info;

/* What each tag is before any sheet speaks. One not here is inline. */
static const tag_info tags[] = {
	{ "p", TAG_BLOCK, 0, 0 }, { "div", TAG_BLOCK, 0, 0 }, { "br", TAG_VOID, 0, 0 },
	{ "i", TAG_INLINE, BK_RUN_ITALIC, 0 }, { "em", TAG_INLINE, BK_RUN_ITALIC, 0 },
	{ "b", TAG_INLINE, BK_RUN_BOLD, 0 }, { "strong", TAG_INLINE, BK_RUN_BOLD, 0 },
	{ "span", TAG_INLINE, 0, 0 }, { "a", TAG_INLINE, 0, 0 }, { "font", TAG_INLINE, 0, 0 },
	{ "h1", TAG_BLOCK, BK_RUN_BOLD, 1 }, { "h2", TAG_BLOCK, BK_RUN_BOLD, 2 }, { "h3", TAG_BLOCK, BK_RUN_BOLD, 3 },
	{ "h4", TAG_BLOCK, BK_RUN_BOLD, 4 }, { "h5", TAG_BLOCK, BK_RUN_BOLD, 5 }, { "h6", TAG_BLOCK, BK_RUN_BOLD, 6 },
	{ "li", TAG_BLOCK, 0, 0 }, { "ul", TAG_BLOCK, 0, 0 }, { "ol", TAG_BLOCK, 0, 0 },
	{ "td", TAG_INLINE, 0, 0 }, { "th", TAG_INLINE, BK_RUN_BOLD, 0 }, { "tr", TAG_BLOCK, 0, 0 },
	{ "table", TAG_BLOCK, 0, 0 }, { "tbody", TAG_BLOCK, 0, 0 }, { "thead", TAG_BLOCK, 0, 0 }, { "tfoot", TAG_BLOCK, 0, 0 },
	{ "caption", TAG_BLOCK, 0, 0 }, { "blockquote", TAG_BLOCK, 0, 0 }, { "pre", TAG_BLOCK, BK_RUN_MONO, 0 },
	{ "hr", TAG_VOID, 0, 0 }, { "img", TAG_VOID, 0, 0 }, { "image", TAG_VOID, 0, 0 },
	{ "cite", TAG_INLINE, BK_RUN_ITALIC, 0 }, { "var", TAG_INLINE, BK_RUN_ITALIC, 0 }, { "dfn", TAG_INLINE, BK_RUN_ITALIC, 0 },
	{ "u", TAG_INLINE, BK_RUN_UNDER, 0 }, { "ins", TAG_INLINE, BK_RUN_UNDER, 0 },
	{ "s", TAG_INLINE, BK_RUN_STRIKE, 0 }, { "strike", TAG_INLINE, BK_RUN_STRIKE, 0 }, { "del", TAG_INLINE, BK_RUN_STRIKE, 0 },
	{ "sup", TAG_INLINE, BK_RUN_SUPER, 0 }, { "sub", TAG_INLINE, BK_RUN_SUB, 0 },
	{ "small", TAG_INLINE, BK_RUN_SMALL, 0 }, { "big", TAG_INLINE, BK_RUN_LARGE, 0 },
	{ "code", TAG_INLINE, BK_RUN_MONO, 0 }, { "tt", TAG_INLINE, BK_RUN_MONO, 0 },
	{ "kbd", TAG_INLINE, BK_RUN_MONO, 0 }, { "samp", TAG_INLINE, BK_RUN_MONO, 0 },
	{ "body", TAG_BLOCK, 0, 0 }, { "html", TAG_BLOCK, 0, 0 }, { "section", TAG_BLOCK, 0, 0 },
	{ "article", TAG_BLOCK, 0, 0 }, { "header", TAG_BLOCK, 0, 0 }, { "footer", TAG_BLOCK, 0, 0 },
	{ "nav", TAG_BLOCK, 0, 0 }, { "aside", TAG_BLOCK, 0, 0 }, { "main", TAG_BLOCK, 0, 0 },
	{ "figure", TAG_BLOCK, 0, 0 }, { "figcaption", TAG_BLOCK, 0, 0 }, { "address", TAG_BLOCK, BK_RUN_ITALIC, 0 },
	{ "center", TAG_BLOCK, 0, 0 }, { "dl", TAG_BLOCK, 0, 0 }, { "dt", TAG_BLOCK, BK_RUN_BOLD, 0 }, { "dd", TAG_BLOCK, 0, 0 },
	{ "hgroup", TAG_BLOCK, 0, 0 }, { "details", TAG_BLOCK, 0, 0 }, { "summary", TAG_BLOCK, 0, 0 }, { "form", TAG_BLOCK, 0, 0 },
	{ "head", TAG_SKIP, 0, 0 }, { "script", TAG_SKIP, 0, 0 }, { "style", TAG_SKIP, 0, 0 }, { "title", TAG_SKIP, 0, 0 },
	{ "rt", TAG_SKIP, 0, 0 }, { "rp", TAG_SKIP, 0, 0 }, { "template", TAG_SKIP, 0, 0 }, { "object", TAG_SKIP, 0, 0 },
	{ "audio", TAG_SKIP, 0, 0 }, { "video", TAG_SKIP, 0, 0 }, { "iframe", TAG_SKIP, 0, 0 }, { "math", TAG_SKIP, 0, 0 },
	{ "meta", TAG_VOID, 0, 0 }, { "link", TAG_VOID, 0, 0 }, { "input", TAG_VOID, 0, 0 }, { "wbr", TAG_VOID, 0, 0 },
	{ "col", TAG_VOID, 0, 0 }, { "area", TAG_VOID, 0, 0 }, { "base", TAG_VOID, 0, 0 }, { "source", TAG_VOID, 0, 0 },
};

static const tag_info *tag_of(const char *name, size_t n)
{
	static const tag_info plain = { "", TAG_INLINE, 0, 0 };

	for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); i++)
		if (bk_name_is(name, n, tags[i].name))
			return &tags[i];
	return &plain;
}

/* A tag that is open */
typedef struct {
	const char *name;
	size_t name_n;
	bk_element as;              /* for the sheets */
	const tag_info *info;
	unsigned char block, hidden, pre, upper, list;   /* list: BK_ITEM_* its items get */
	unsigned short marks;       /* its text's, with all it is inside */
	short link;
	bk_style style;             /* its own, from tags and sheets */
	short left;                 /* its left side, with all it is inside */
	unsigned said;              /* BK_SET_INDENT, BK_SET_ALIGN: said for it, by it or around it */
	short indent;
	unsigned char align;
	short number;               /* the next item's number, in a list */
	short top;                  /* space above still owed to its first block */
	unsigned char breaks;       /* a page break still owed to its first block */
	int first_block;            /* how many blocks there were when it opened */
} open_tag;

typedef struct {
	bk_doc *doc;
	bk_css *css;
	const char *dir;
	bk_doc_sheet sheet;
	void *ctx;
	open_tag stack[DEPTH_MOST];
	bk_element path[DEPTH_MOST];
	int depth;
	int sheets;                 /* links to a sheet followed */
	size_t sheets_n;            /* bytes of sheets read */
	int open;                   /* the block text goes into, or -1 */
	size_t text_room;           /* of the open block's text */
	int runs_room;
	int owed_break;             /* a page ended: the next block starts one */
	int cell_gap;               /* a table's cell ended: a tab before the next */
	char cap[4];                /* a first letter that was a picture, for the text after it */
	char *scratch;              /* as long as the page */
	int failed;                 /* no memory */
} reader;

static char *dup_n(const char *s, size_t n)
{
	char *out = malloc(n + 1);

	if (out) {
		memcpy(out, s, n);
		out[n] = 0;
	}
	return out;
}

/* ---- Blocks ---- */

static open_tag *block_tag(reader *r)
{
	for (int i = r->depth - 1; i >= 0; i--)
		if (r->stack[i].block)
			return &r->stack[i];
	return NULL;
}

/* A new block, with what the tags around it say of it; -1 with no room */
static int block_new(reader *r, int kind)
{
	bk_doc *d = r->doc;
	open_tag *bt = block_tag(r);
	bk_block *b;

	if (d->n_blocks >= BLOCKS_MOST)
		return -1;
	if (d->n_blocks % 256 == 0) {
		bk_block *more = realloc(d->blocks, (size_t)(d->n_blocks + 256) * sizeof(*more));

		if (!more) {
			r->failed = 1;
			return -1;
		}
		d->blocks = more;
	}
	b = &d->blocks[d->n_blocks];
	memset(b, 0, sizeof(*b));
	b->kind = (unsigned char)kind;
	b->break_before = (unsigned char)r->owed_break;
	r->owed_break = 0;
	if (bt) {
		const bk_style *s = &bt->style;

		b->heading = bt->info->heading;
		b->pre = bt->pre;
		b->left = bt->left;
		/* The indent and the side a line stands at pass from a tag to
		 * the tags inside it, as CSS has it */
		b->said = bt->said;
		b->indent = bt->indent;
		b->align = bt->align;
		(void)s;
	}
	/* The space above, and a page break, of every tag that starts with
	 * this block: the most of them, as margins fold into one */
	for (int i = 0; i < r->depth; i++) {
		open_tag *t = &r->stack[i];

		if (t->first_block != d->n_blocks || !t->block)
			continue;
		if (t->style.set & BK_SET_TOP) {
			b->said |= BK_SET_TOP;
			if (t->style.top > b->top)
				b->top = t->style.top;
		}
		if (t->style.break_before)
			b->break_before = 1;
		/* An item's mark goes on the first block of the item */
		if (bk_name_is(t->name, t->name_n, "li") && i > 0) {
			open_tag *list = NULL;

			for (int k = i - 1; k >= 0 && !list; k--)
				if (r->stack[k].list)
					list = &r->stack[k];
			b->item = list ? list->list : BK_ITEM_BULLET;
			if (list && list->list == BK_ITEM_NUMBER)
				b->number = list->number++;
		}
	}
	b->text = dup_n("", 0);
	if (!b->text) {
		r->failed = 1;
		return -1;
	}
	r->text_room = 1;
	r->runs_room = 0;
	return d->n_blocks++;
}

/* End the block text goes into. One with nothing in it is taken back,
 * unless a page starts with it. */
static void block_end(reader *r)
{
	bk_doc *d = r->doc;
	bk_block *b;

	if (r->open < 0)
		return;
	b = &d->blocks[r->open];
	/* No space at a block's end */
	while (b->text_n && (b->text[b->text_n - 1] == ' ' || b->text[b->text_n - 1] == '\n')) {
		b->text[--b->text_n] = 0;
		if (b->n_runs && b->runs[b->n_runs - 1].start + b->runs[b->n_runs - 1].len > b->text_n
		    && --b->runs[b->n_runs - 1].len == 0)
			b->n_runs--;
	}
	/* A place noted after a space that is gone is at the text's end */
	for (int i = d->n_anchors - 1; i >= 0 && d->anchors[i].block >= r->open; i--)
		if (d->anchors[i].block == r->open && d->anchors[i].at > b->text_n)
			d->anchors[i].at = b->text_n;
	if (!b->text_n && r->open == d->n_blocks - 1) {
		r->owed_break |= b->break_before;
		free(b->text);
		free(b->runs);
		d->n_blocks--;
		/* What started with it starts with the next */
		for (int i = 0; i < r->depth; i++)
			if (r->stack[i].first_block > d->n_blocks)
				r->stack[i].first_block = d->n_blocks;
	}
	r->open = -1;
	r->cell_gap = 0;
}

/* Add `n` bytes to the open block's text, marked as the innermost tag says */
static void text_add(reader *r, const char *text, size_t n)
{
	open_tag *top = r->depth ? &r->stack[r->depth - 1] : NULL;
	unsigned short marks = top ? top->marks : 0;
	short link = top ? top->link : -1;
	bk_block *b;
	bk_run *run;

	if (!n || r->failed)
		return;
	if (r->open < 0 && (r->open = block_new(r, BK_BLOCK_TEXT)) < 0)
		return;
	b = &r->doc->blocks[r->open];
	if (b->text_n + n + 1 > r->text_room) {
		size_t room = (b->text_n + n + 1) * 2;
		char *more = realloc(b->text, room);

		if (!more) {
			r->failed = 1;
			return;
		}
		b->text = more;
		r->text_room = room;
	}
	memcpy(b->text + b->text_n, text, n);
	run = b->n_runs ? &b->runs[b->n_runs - 1] : NULL;
	if (run && run->marks == marks && run->link == link && run->start + run->len == b->text_n) {
		run->len += (unsigned)n;
	} else {
		if (b->n_runs == r->runs_room) {
			int room = r->runs_room ? r->runs_room * 2 : 4;
			bk_run *more = realloc(b->runs, (size_t)room * sizeof(*more));

			if (!more) {
				r->failed = 1;
				return;
			}
			b->runs = more;
			r->runs_room = room;
		}
		run = &b->runs[b->n_runs++];
		run->start = b->text_n;
		run->len = (unsigned)n;
		run->marks = marks;
		run->link = link;
	}
	b->text_n += (unsigned)n;
	b->text[b->text_n] = 0;
}

/* A first letter that no text came after is a line of its own */
static void cap_alone(reader *r)
{
	if (!r->cap[0])
		return;
	block_end(r);
	text_add(r, r->cap, strlen(r->cap));
	r->cap[0] = 0;
	block_end(r);
}

/* Text between tags: decoded, its spaces folded against what is there */
static void text_token(reader *r, const bk_token *t)
{
	open_tag *top = r->depth ? &r->stack[r->depth - 1] : NULL;
	int pre = top && top->pre;
	size_t n = bk_markup_decode(t->text, t->text_n, t->raw, !pre, r->scratch), from = 0;
	bk_block *b;

	/* A first letter that was a picture starts the text that follows it */
	if (r->cap[0] && n && !(n == 1 && r->scratch[0] == ' ')) {
		char cap[4];

		memcpy(cap, r->cap, sizeof(cap));
		r->cap[0] = 0;
		text_add(r, cap, strlen(cap));
		if (r->scratch[0] == ' ') {
			memmove(r->scratch, r->scratch + 1, n - 1);
			n--;
		}
	}
	b = r->open >= 0 ? &r->doc->blocks[r->open] : NULL;

	if (!pre) {
		/* A space at a block's start, or after a space, is no space */
		int after_space = !b || !b->text_n || b->text[b->text_n - 1] == ' ' || b->text[b->text_n - 1] == '\n';

		if (after_space && n && r->scratch[0] == ' ')
			from = 1;
		if (n == from)
			return;
	} else {
		/* As written, with one kind of line end */
		size_t w = 0;

		for (size_t i = 0; i < n; i++)
			if (r->scratch[i] != '\r')
				r->scratch[w++] = r->scratch[i];
			else if (i + 1 >= n || r->scratch[i + 1] != '\n')
				r->scratch[w++] = '\n';
		n = w;
	}
	if (r->cell_gap && r->open >= 0) {
		r->doc->blocks[r->open].cell = 1;
		text_add(r, "\t", 1);
	}
	r->cell_gap = 0;
	if (top && top->upper)
		for (size_t i = from; i < n; i++) {
			unsigned char c = (unsigned char)r->scratch[i];

			if (c >= 'a' && c <= 'z')
				r->scratch[i] = (char)(c - 32);
			else if (c == 0xC3 && i + 1 < n && (unsigned char)r->scratch[i + 1] >= 0xA0
			         && (unsigned char)r->scratch[i + 1] != 0xB7 && (unsigned char)r->scratch[i + 1] != 0xBF)
				r->scratch[++i] -= 0x20;    /* à to þ, as À to Þ */
		}
	text_add(r, r->scratch + from, n - from);
}

/* ---- Anchors and links ---- */

static void anchor_add(reader *r, const bk_attr *id)
{
	bk_doc *d = r->doc;
	bk_anchor a = { 0 }, *more;

	if (!id || !id->value || !id->value_n || d->n_anchors >= BLOCKS_MOST)
		return;
	a.id = bk_markup_copy(id->value, id->value_n);
	more = a.id ? realloc(d->anchors, (size_t)(d->n_anchors + 1) * sizeof(*more)) : NULL;
	if (!more) {
		free(a.id);
		r->failed = 1;
		return;
	}
	d->anchors = more;
	a.block = r->open >= 0 ? r->open : d->n_blocks;
	a.at = r->open >= 0 ? d->blocks[r->open].text_n : 0;
	d->anchors[d->n_anchors++] = a;
}

static short link_add(reader *r, const bk_attr *href, int note)
{
	bk_doc *d = r->doc;
	bk_link l = { .note = (unsigned char)note }, *more;

	if (!href || !href->value || !href->value_n || d->n_links >= 32000)
		return -1;
	/* A link out of the book (http:, mailto:) is no link in a reader */
	for (size_t i = 0; i < href->value_n && href->value[i] != '/' && href->value[i] != '#'; i++)
		if (href->value[i] == ':')
			return -1;
	/* "#note" is a place in this same file, which the caller knows */
	l.path = bk_epub_path(r->dir, href->value, href->value_n, &l.part);
	if (l.path && href->value[0] == '#')
		l.path[0] = 0;
	more = l.path && l.part ? realloc(d->links, (size_t)(d->n_links + 1) * sizeof(*more)) : NULL;
	if (!more) {
		free(l.path);
		free(l.part);
		r->failed = 1;
		return -1;
	}
	d->links = more;
	d->links[d->n_links] = l;
	return (short)d->n_links++;
}

/* ---- Tags ---- */

static void pop(reader *r)
{
	open_tag *t = &r->stack[--r->depth];
	bk_doc *d = r->doc;

	if (t->block) {
		block_end(r);
		/* Its space under goes to its last block, and its page end to
		 * whatever comes next */
		if (d->n_blocks > t->first_block && (t->style.set & BK_SET_BOTTOM)) {
			bk_block *last = &d->blocks[d->n_blocks - 1];

			last->said |= BK_SET_BOTTOM;
			if (t->style.bottom > last->bottom)
				last->bottom = t->style.bottom;
		}
		if (t->style.break_after)
			r->owed_break = 1;
	} else if (bk_name_is(t->name, t->name_n, "td") || bk_name_is(t->name, t->name_n, "th")) {
		r->cell_gap = 1;
	}
}

/* The nearest open tag named `name`, not looking past one named `stop`
 * (or `stop2`); -1 for none */
static int find_open(const reader *r, const char *name, const char *stop, const char *stop2)
{
	for (int i = r->depth - 1; i >= 0; i--) {
		const open_tag *t = &r->stack[i];

		if (bk_name_is(t->name, t->name_n, name))
			return i;
		if ((stop && bk_name_is(t->name, t->name_n, stop)) || (stop2 && bk_name_is(t->name, t->name_n, stop2)))
			return -1;
	}
	return -1;
}

static void pop_to(reader *r, int i)
{
	while (i >= 0 && r->depth > i)
		pop(r);
}

/* Take tag `i` off the stack and leave the tags inside it open: they keep
 * what they have from it */
static void drop(reader *r, int i)
{
	size_t inside = (size_t)(--r->depth - i);

	memmove(&r->stack[i], &r->stack[i + 1], inside * sizeof(r->stack[0]));
	memmove(&r->path[i], &r->path[i + 1], inside * sizeof(r->path[0]));
}

/* The open tag to drop where there is room for no more: the outermost that
 * only marks its text (a <font> nobody closed), as the tags inside it have its
 * marks already. A cell and a link still have their end to come. */
static int spare(const reader *r)
{
	for (int i = 0; i < r->depth; i++) {
		const open_tag *t = &r->stack[i];

		if (!t->block && !bk_name_is(t->name, t->name_n, "a") && !bk_name_is(t->name, t->name_n, "td")
		    && !bk_name_is(t->name, t->name_n, "th"))
			return i;
	}
	return 0;
}

/* Whether a tag is one that only a page's body has. One the reader does not
 * know may be anything. */
static int body_only(const tag_info *info)
{
	if (info->kind == TAG_VOID)
		return strcmp(info->name, "img") == 0 || strcmp(info->name, "image") == 0
		       || strcmp(info->name, "hr") == 0 || strcmp(info->name, "br") == 0;
	return info->kind != TAG_SKIP && info->name[0] && strcmp(info->name, "html") != 0;
}

/* A head with no </head> ends at <body>, or at the first tag that is not a
 * head's. What stands inside a <title> or an <object> of the head is theirs. */
static void close_head(reader *r, const tag_info *info)
{
	if (!r->depth || !r->stack[r->depth - 1].hidden || !body_only(info))
		return;
	if (strcmp(info->name, "body") == 0) {
		pop_to(r, find_open(r, "head", NULL, NULL));
		return;
	}
	for (int i = r->depth - 1; i >= 0; i--) {
		const open_tag *t = &r->stack[i];

		if (bk_name_is(t->name, t->name_n, "head")) {
			pop_to(r, i);
			return;
		}
		if (t->info->kind == TAG_SKIP || bk_name_is(t->name, t->name_n, "noscript"))
			return;
	}
}

/* An <a> ends the <a> it is written in, unless a table's cell is between
 * them. Only that one: a paragraph or a bold word open inside it goes on. */
static void close_link(reader *r)
{
	int at = find_open(r, "a", "td", "th");
	short link, around;

	if (at < 0)
		return;
	if (at == r->depth - 1 || r->stack[at].hidden) {
		pop_to(r, at);
		return;
	}
	link = r->stack[at].link;
	around = at ? r->stack[at - 1].link : -1;
	for (int i = at + 1; i < r->depth; i++)
		if (r->stack[i].link == link)
			r->stack[i].link = around;
	drop(r, at);
}

/* What HTML closes without a close tag when `t` opens */
static void close_implied(reader *r, const tag_info *info, const bk_token *t)
{
	const char *name = t->name;
	size_t n = t->name_n;

	close_head(r, info);
	/* "<a id="x"/>" is a place, and may stand inside a link */
	if (bk_name_is(name, n, "a") && !t->closed)
		close_link(r);
	if (bk_name_is(name, n, "li")) {
		pop_to(r, find_open(r, "li", "ul", "ol"));
	} else if (bk_name_is(name, n, "tr")) {
		pop_to(r, find_open(r, "tr", "table", NULL));
	} else if (bk_name_is(name, n, "td") || bk_name_is(name, n, "th")) {
		int at = find_open(r, "td", "tr", "table");

		pop_to(r, at >= 0 ? at : find_open(r, "th", "tr", "table"));
	} else if (bk_name_is(name, n, "dt") || bk_name_is(name, n, "dd")) {
		int at = find_open(r, "dd", "dl", NULL);

		pop_to(r, at >= 0 ? at : find_open(r, "dt", "dl", NULL));
	}
	/* A block ends the paragraph it is written in */
	if (info->kind == TAG_BLOCK && r->depth) {
		int at = -1;

		for (int i = r->depth - 1; i >= 0 && at < 0; i--) {
			if (bk_name_is(r->stack[i].name, r->stack[i].name_n, "p"))
				at = i;
			else if (r->stack[i].block)
				break;
		}
		pop_to(r, at);
	}
}

/* Add a sheet's rules, while the page has bytes left for it */
static void sheet_add(reader *r, const char *text, size_t n)
{
	if (n > SHEETS_BYTES_MOST - r->sheets_n)
		return;
	r->sheets_n += n;
	if (!bk_css_add(r->css, text, n))
		r->failed = 1;
}

static void sheet_link(reader *r, const bk_token *t)
{
	const bk_attr *rel = bk_attr_get(t, "rel"), *href = bk_attr_get(t, "href");
	char *words, *path, *text;
	size_t n = 0;

	if (!r->sheet || r->sheets >= SHEETS_MOST || !rel || !rel->value || !href || !href->value || !href->value_n)
		return;
	words = bk_markup_copy(rel->value, rel->value_n);
	path = bk_epub_path(r->dir, href->value, href->value_n, NULL);
	if (!words || !path) {
		r->failed = 1;
	} else if (strstr(words, "stylesheet") && !strstr(words, "alternate")) {
		r->sheets++;
		if ((text = r->sheet(r->ctx, path, &n)) != NULL)
			sheet_add(r, text, n);
		free(text);
	}
	free(words);
	free(path);
}

/* Whether a picture's words are one letter, as a drawn first letter's are:
 * A to Z, or one with an accent or of another alphabet (two bytes from
 * U+00C0, and U+1E00 to U+1FFF). A number is none, and neither is a Chinese
 * character, which is a word. */
static int one_letter(const char *text, size_t n)
{
	const unsigned char *c = (const unsigned char *)text;

	if (n == 1)
		return (c[0] >= 'A' && c[0] <= 'Z') || (c[0] >= 'a' && c[0] <= 'z');
	if (n == 2)     /* but for the signs of times and division */
		return c[0] >= 0xC3 && c[0] <= 0xDF && c[1] >= 0x80 && c[1] <= 0xBF
		       && !(c[0] == 0xC3 && (c[1] == 0x97 || c[1] == 0xB7));
	return n == 3 && c[0] == 0xE1 && c[1] >= 0xB8 && c[1] <= 0xBF && c[2] >= 0x80 && c[2] <= 0xBF;
}

static void picture(reader *r, const bk_token *t)
{
	const bk_attr *src = bk_attr_get(t, "src"), *alt = bk_attr_get(t, "alt");
	bk_block *b;
	int at;

	if (!src)
		src = bk_attr_get(t, "href");     /* <image xlink:href> in an <svg> */
	if (!src || !src->value || !src->value_n)
		return;
	/* A paragraph's first letter drawn as a picture says its letter in its
	 * alt: the letter is set, or the paragraph would start without it. One
	 * with text before it in its paragraph is a picture like any other. */
	if (alt && alt->value && one_letter(alt->value, alt->value_n) && r->open < 0 && !r->cap[0]) {
		/* Kept for the text that comes next, in its block or the next one */
		memcpy(r->cap, alt->value, alt->value_n);
		r->cap[alt->value_n] = 0;
		return;
	}
	cap_alone(r);
	/* A picture is a block of its own: the text it is in goes on after */
	block_end(r);
	if ((at = block_new(r, BK_BLOCK_PICTURE)) < 0)
		return;
	b = &r->doc->blocks[at];
	b->src = bk_epub_path(r->dir, src->value, src->value_n, NULL);
	if (alt && alt->value && alt->value_n) {
		char *words = bk_markup_copy(alt->value, alt->value_n);

		if (words) {
			free(b->text);
			b->text = words;
			b->text_n = (unsigned)strlen(words);
		}
	}
	if (!b->src)
		r->failed = 1;
}

/* Whether `text` has `word` somewhere in it */
static int holds(const char *text, size_t n, const char *word)
{
	size_t w = strlen(word);

	for (size_t i = 0; i + w <= n; i++)
		if (memcmp(text + i, word, w) == 0)
			return 1;
	return 0;
}

static void tag_open(reader *r, const bk_token *t)
{
	const tag_info *info = tag_of(t->name, t->name_n);
	const bk_attr *id = bk_attr_get(t, "id"), *cls = bk_attr_get(t, "class"), *st = bk_attr_get(t, "style");
	open_tag *up, *me;
	bk_style s = { 0 };
	int hidden_up;

	if (bk_name_is(t->name, t->name_n, "link")) {
		sheet_link(r, t);
		return;
	}
	close_implied(r, info, t);
	up = r->depth ? &r->stack[r->depth - 1] : NULL;
	hidden_up = up && up->hidden;
	if (info->kind == TAG_VOID) {
		if (hidden_up)
			return;
		if (id)
			anchor_add(r, id);
		if (bk_name_is(t->name, t->name_n, "br")) {
			if (r->open >= 0)
				text_add(r, "\n", 1);
		} else if (bk_name_is(t->name, t->name_n, "hr")) {
			cap_alone(r);
			block_end(r);
			block_new(r, BK_BLOCK_RULE);
		} else if (bk_name_is(t->name, t->name_n, "img") || bk_name_is(t->name, t->name_n, "image")) {
			picture(r, t);
		}
		return;
	}
	/* A tag with nothing in it, "<a id="x"/>", is a place and no more */
	if (t->closed && info->kind != TAG_BLOCK) {
		if (id && !hidden_up)
			anchor_add(r, id);
		return;
	}
	if (r->depth == DEPTH_MOST) {
		/* Tags nobody closed, or deeper than any book goes. A hidden part
		 * has nothing to show, and its own tag must stay for its close to
		 * find. Everywhere else the new tag is kept, as its text is, and an
		 * outer one goes. */
		if (hidden_up)
			return;
		drop(r, spare(r));
		up = &r->stack[r->depth - 1];
	}
	/* Its own style: the tag's, then the sheets', then its style="" */
	me = &r->stack[r->depth];
	memset(me, 0, sizeof(*me));
	me->name = t->name;
	me->name_n = t->name_n;
	me->info = info;
	me->as.tag = t->name;
	me->as.tag_n = t->name_n;
	if (id && id->value) { me->as.id = id->value; me->as.id_n = id->value_n; }
	if (cls && cls->value) { me->as.classes = cls->value; me->as.classes_n = cls->value_n; }
	r->path[r->depth] = me->as;
	s.set = BK_SET_SHOW;
	s.show = info->kind == TAG_BLOCK ? BK_SHOW_BLOCK : info->kind == TAG_SKIP ? BK_SHOW_NONE : BK_SHOW_INLINE;
	if (bk_name_is(t->name, t->name_n, "center")) { s.set |= BK_SET_ALIGN; s.align = BK_ALIGN_CENTER; }
	if (bk_name_is(t->name, t->name_n, "pre")) { s.set |= BK_SET_PRE; s.pre = 1; }
	if (info->kind != TAG_SKIP && !hidden_up) {
		bk_css_match(r->css, r->path, r->depth + 1, &s);
		if (st && st->value) {
			size_t n = bk_markup_decode(st->value, st->value_n, 0, 0, r->scratch);

			bk_css_inline(r->scratch, n, &s);
		}
		if (bk_attr_get(t, "hidden"))
			s.show = BK_SHOW_NONE;
	}
	me->style = s;
	me->hidden = hidden_up || s.show == BK_SHOW_NONE;
	me->block = !me->hidden && s.show == BK_SHOW_BLOCK;
	me->pre = (s.set & BK_SET_PRE) ? s.pre : up ? up->pre : 0;
	me->upper = (s.set & BK_SET_UPPER) ? s.upper : up ? up->upper : 0;
	me->link = up ? up->link : -1;
	me->left = up ? up->left : 0;
	me->said = up ? up->said : 0;
	me->indent = (s.set & BK_SET_INDENT) ? s.indent : up ? up->indent : 0;
	me->align = (s.set & BK_SET_ALIGN) ? s.align : up ? up->align : 0;
	me->said |= s.set & (BK_SET_INDENT | BK_SET_ALIGN);
	me->first_block = r->doc->n_blocks;
	/* Marks: what is around it, its tag's, and each the sheets turn on or off */
	me->marks = (unsigned short)((up ? up->marks : 0) | info->marks);
#define MARK(bit, flag, on) if (s.set & (bit)) me->marks = (unsigned short)((on) ? me->marks | (flag) : me->marks & ~(flag))
	MARK(BK_SET_ITALIC, BK_RUN_ITALIC, s.italic);
	MARK(BK_SET_BOLD, BK_RUN_BOLD, s.bold);
	MARK(BK_SET_CAPS, BK_RUN_CAPS, s.small_caps);
	MARK(BK_SET_MONO, BK_RUN_MONO, s.mono);
	MARK(BK_SET_LINE, BK_RUN_UNDER, s.line == BK_LINE_UNDER);
	MARK(BK_SET_LINE, BK_RUN_STRIKE, s.line == BK_LINE_THROUGH);
	MARK(BK_SET_RAISE, BK_RUN_SUPER, s.raise == BK_RAISE_SUPER);
	MARK(BK_SET_RAISE, BK_RUN_SUB, s.raise == BK_RAISE_SUB);
	MARK(BK_SET_SIZE, BK_RUN_SMALL, s.size < 0);
	MARK(BK_SET_SIZE, BK_RUN_LARGE, s.size > 0);
#undef MARK
	if (me->block) {
		int quote = bk_name_is(t->name, t->name_n, "blockquote"), list = bk_name_is(t->name, t->name_n, "ul")
		            || bk_name_is(t->name, t->name_n, "ol"), dd = bk_name_is(t->name, t->name_n, "dd");
		long left = me->left + ((s.set & BK_SET_LEFT) ? s.left : quote ? 200 : list || dd ? 150 : 0);

		block_end(r);
		me->first_block = r->doc->n_blocks;
		me->left = (short)(left > 900 ? 900 : left);
		if (list) {
			const bk_attr *start = bk_attr_get(t, "start");
			int from = 0;

			for (size_t i = 0; start && start->value && i < start->value_n && i < 5
			     && start->value[i] >= '0' && start->value[i] <= '9'; i++)
				from = from * 10 + (start->value[i] - '0');
			me->list = bk_name_is(t->name, t->name_n, "ol") ? BK_ITEM_NUMBER : BK_ITEM_BULLET;
			me->number = (short)(start && start->value && start->value_n ? from : 1);
		}
	}
	r->depth++;
	if (me->hidden) {
		if (t->closed)
			pop(r);
		return;
	}
	if (id)
		anchor_add(r, id);
	if (bk_name_is(t->name, t->name_n, "a")) {
		const bk_attr *type = bk_attr_get(t, "type"), *name = bk_attr_get(t, "name");
		const bk_attr *role = bk_attr_get(t, "role"), *class = bk_attr_get(t, "class");
		/* A note's mark, as books say it: EPUB 3's type, its role, and
		 * the class the older books' tools write */
		int note = (type && type->value && holds(type->value, type->value_n, "noteref"))
			|| (role && role->value && holds(role->value, role->value_n, "doc-noteref"))
			|| (class && class->value && (holds(class->value, class->value_n, "fnanchor") || holds(class->value, class->value_n, "noteref")));
		short l = link_add(r, bk_attr_get(t, "href"), note);

		if (l >= 0)
			me->link = l;
		if (name && !id)
			anchor_add(r, name);
	}
	if (t->closed)
		pop(r);
}

static int same_name(const char *a, size_t a_n, const char *b, size_t b_n)
{
	if (a_n != b_n)
		return 0;
	for (size_t i = 0; i < a_n; i++) {
		int x = (unsigned char)a[i], y = (unsigned char)b[i];

		if (x >= 'A' && x <= 'Z') x += 32;
		if (y >= 'A' && y <= 'Z') y += 32;
		if (x != y)
			return 0;
	}
	return 1;
}

/* A close with no open tag of its name is read past; one that closes a tag
 * further out closes what is open inside it too. A "</p>" alone is an empty
 * paragraph to a browser, and nothing to a reader. */
static void tag_close(reader *r, const bk_token *t)
{
	for (int i = r->depth - 1; i >= 0; i--)
		if (same_name(r->stack[i].name, r->stack[i].name_n, t->name, t->name_n)) {
			pop_to(r, i);
			return;
		}
}

bk_doc *bk_doc_read(const char *text, size_t n, const char *dir, bk_doc_sheet sheet, void *ctx)
{
	reader *r = calloc(1, sizeof(*r));
	bk_doc *doc = calloc(1, sizeof(*doc));
	bk_markup m;
	bk_token t;

	if (r) {
		r->doc = doc;
		r->css = bk_css_new();
		r->scratch = malloc(n + 2);
		r->dir = dir;
		r->sheet = sheet;
		r->ctx = ctx;
		r->open = -1;
	}
	if (!r || !doc || !r->css || !r->scratch) {
		if (r) {
			bk_css_free(r->css);
			free(r->scratch);
		}
		free(r);
		free(doc);
		return NULL;
	}
	bk_markup_start(&m, text, n);
	while (!r->failed && bk_markup_next(&m, &t)) {
		open_tag *top = r->depth ? &r->stack[r->depth - 1] : NULL;

		if (t.kind == BK_TOK_OPEN) {
			tag_open(r, &t);
		} else if (t.kind == BK_TOK_CLOSE) {
			tag_close(r, &t);
		} else if (top && bk_name_is(top->name, top->name_n, "style")) {
			sheet_add(r, t.text, t.text_n);
		} else if (!(top && top->hidden)) {
			text_token(r, &t);
		}
	}
	while (r->depth)
		pop(r);
	cap_alone(r);
	block_end(r);
	bk_css_free(r->css);
	free(r->scratch);
	if (r->failed) {
		bk_doc_free(doc);
		doc = NULL;
	}
	free(r);
	return doc;
}

void bk_doc_free(bk_doc *d)
{
	if (!d)
		return;
	for (int i = 0; i < d->n_blocks; i++) {
		free(d->blocks[i].text);
		free(d->blocks[i].runs);
		free(d->blocks[i].src);
	}
	for (int i = 0; i < d->n_anchors; i++)
		free(d->anchors[i].id);
	for (int i = 0; i < d->n_links; i++) {
		free(d->links[i].path);
		free(d->links[i].part);
	}
	free(d->blocks);
	free(d->anchors);
	free(d->links);
	free(d);
}

const bk_anchor *bk_doc_anchor(const bk_doc *d, const char *id)
{
	for (int i = 0; d && i < d->n_anchors; i++)
		if (strcmp(d->anchors[i].id, id) == 0)
			return &d->anchors[i];
	return NULL;
}

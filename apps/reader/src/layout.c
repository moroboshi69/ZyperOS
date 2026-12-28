/* SPDX-License-Identifier: MIT */
/* layout.c: blocks into lines, lines onto pages (layout.h). */
#include "layout.h"

#include <stdlib.h>
#include <string.h>

/* A word or a part of one: bytes of a block that stay on one line */
typedef struct {
	unsigned from, len;
	float w, space;             /* its width; the space before it, 0 for none */
	unsigned short marks;
	short link;
	unsigned char glued;        /* no break before it: it is part of the word before */
	unsigned char soft;         /* a break may come after it, with a hyphen drawn */
	unsigned char ends_line;    /* the book ends the line after it */
	unsigned char tried;        /* its breaks inside were asked for already */
} frag;

typedef struct bk_setting {
	const bk_doc *doc;
	const bk_page_style *st;
	bk_page_style style;        /* (st is this one: the caller's may be gone) */
	bk_layout *out;
	frag *frags;
	int n_frags, room_frags, room_pieces, room_pages;
	float y;                    /* the next line's top on the open page */
	float owed;                 /* space under the last block, still to fold with the next's */
	int prev_plain;             /* the block before was a plain paragraph */
	int failed;
	double weight, set;         /* the doc's bytes of text (weight_of), and those of the blocks set */
} setter;

/* What a block counts for where pages are told ahead of their setting: its
 * text's bytes, and a picture as a few lines */
static double weight_of(const bk_block *b)
{
	return (double)b->text_n + (b->kind == BK_BLOCK_PICTURE ? 600 : 16);
}

float bk_heading_scale(int level)
{
	static const float scale[7] = { 1.0f, 1.5f, 1.3f, 1.15f, 1.0f, 1.0f, 1.0f };

	return scale[level < 0 || level > 6 ? 0 : level];
}

static bk_piece *piece_new(setter *s)
{
	bk_layout *l = s->out;

	if (l->n_pieces == s->room_pieces) {
		int room = s->room_pieces ? s->room_pieces * 2 : 256;
		bk_piece *more = realloc(l->pieces, (size_t)room * sizeof(*more));

		if (!more) {
			s->failed = 1;
			return NULL;
		}
		l->pieces = more;
		s->room_pieces = room;
	}
	memset(&l->pieces[l->n_pieces], 0, sizeof(bk_piece));
	l->pieces[l->n_pieces].link = -1;
	l->pages[l->n_pages - 1].count++;
	return &l->pieces[l->n_pieces++];
}

static void page_new(setter *s, int block, unsigned at)
{
	bk_layout *l = s->out;

	if (l->n_pages == s->room_pages) {
		int room = s->room_pages ? s->room_pages * 2 : 32;
		bk_page *more = realloc(l->pages, (size_t)room * sizeof(*more));

		if (!more) {
			s->failed = 1;
			return;
		}
		l->pages = more;
		s->room_pages = room;
	}
	l->pages[l->n_pages].first = l->n_pieces;
	l->pages[l->n_pages].count = 0;
	l->pages[l->n_pages].block = block;
	l->pages[l->n_pages].at = at;
	l->n_pages++;
	s->y = 0;
	s->owed = 0;
}

/* Room for `h` units more on the open page, on a new page where there is
 * none. A page with nothing on it yet takes whatever comes. */
static void need(setter *s, float h, int block, unsigned at)
{
	bk_page *p = &s->out->pages[s->out->n_pages - 1];

	if (p->count == 0) {
		/* Its place is what it starts with */
		p->block = block;
		p->at = at;
		s->y = 0;
		return;
	}
	if (s->y + h > s->st->height + 0.01f)
		page_new(s, block, at);
}

static frag *frag_new(setter *s, int at)
{
	if (s->n_frags == s->room_frags) {
		int room = s->room_frags ? s->room_frags * 2 : 128;
		frag *more = realloc(s->frags, (size_t)room * sizeof(*more));

		if (!more) {
			s->failed = 1;
			return NULL;
		}
		s->frags = more;
		s->room_frags = room;
	}
	memmove(s->frags + at + 1, s->frags + at, (size_t)(s->n_frags - at) * sizeof(frag));
	s->n_frags++;
	memset(&s->frags[at], 0, sizeof(frag));
	return &s->frags[at];
}

/* How long the UTF-8 character at `p` is, by its first byte */
static unsigned char_len(const char *p, unsigned left)
{
	unsigned char c = (unsigned char)p[0];
	unsigned n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;

	return n > left ? left : n;
}

/* Whether the character at `p` is one a line may break around with no
 * space: Chinese, Japanese kana and kanji, their punctuation, Korean */
static int is_wide(const char *p, unsigned left)
{
	unsigned char a = (unsigned char)p[0], b = left > 1 ? (unsigned char)p[1] : 0;

	if (a < 0xE2)
		return 0;
	if (a == 0xE2)
		return b >= 0xBA;                       /* U+2E80 on: radicals */
	if (a <= 0xED)
		return a != 0xEA || b >= 0xB0;          /* U+3000 to U+D7FF, less U+A000 to U+ABFF */
	if (a == 0xEF)
		return b == 0xA4 || b == 0xA5 || b >= 0xBC;   /* compatibility kanji, full-width forms */
	return a == 0xF0 && b >= 0xA0;              /* U+20000 on: more kanji */
}

/* Signs a line does not start with (closing marks, small kana's long mark)
 * and signs a line does not end with (opening marks) */
static int in_set(const char *p, unsigned n, const char *set)
{
	for (const char *q = set; *q; q += char_len(q, 4))
		if (char_len(q, 4) == n && memcmp(p, q, n) == 0)
			return 1;
	return 0;
}
static const char no_start[] = "\xE3\x80\x81\xE3\x80\x82\xEF\xBC\x8C\xEF\xBC\x8E\xEF\xBC\x89\xE3\x80\x8D\xE3\x80\x8F\xE3\x80\x91"
	"\xE3\x80\x95\xEF\xBC\x81\xEF\xBC\x9F\xE3\x83\xBC\xEF\xBC\x9A\xEF\xBC\x9B\xE3\x80\x89\xE3\x80\x8B\xE2\x80\x99\xE2\x80\x9D";
static const char no_end[] = "\xEF\xBC\x88\xE3\x80\x8C\xE3\x80\x8E\xE3\x80\x90\xE3\x80\x94\xE3\x80\x88\xE3\x80\x8A\xE2\x80\x98\xE2\x80\x9C";

static int is_letter(const char *p, unsigned left)
{
	unsigned char c = (unsigned char)p[0];

	(void)left;
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0xC3 && c <= 0xD4);
}

/* A block's text as fragments, measured */
static void split(setter *s, const bk_block *b)
{
	const bk_page_style *st = s->st;
	float pending = 0;
	int glue = 0, ends = 0;

	s->n_frags = 0;
	for (int r = 0; r < b->n_runs && !s->failed; r++) {
		const bk_run *run = &b->runs[r];
		unsigned i = run->start, end = run->start + run->len, from = i;

#define CLOSE(to, is_soft) do { \
		if ((to) > from) { \
			frag *f = frag_new(s, s->n_frags); \
			if (!f) return; \
			f->from = from; f->len = (to) - from; f->marks = run->marks; f->link = run->link; \
			f->space = pending; f->glued = (unsigned char)(glue && pending == 0); f->soft = (unsigned char)(is_soft); \
			f->w = st->measure(st->ctx, run->marks, b->heading, b->text + from, f->len); \
			if (ends && s->n_frags > 1) s->frags[s->n_frags - 2].ends_line = 1; \
			pending = 0; glue = 1; ends = 0; \
		} } while (0)
		while (i < end) {
			const char *p = b->text + i;
			unsigned n = char_len(p, end - i);

			if (*p == ' ' || *p == '\t') {
				CLOSE(i, 0);
				pending += *p == '\t' ? st->size * 2 : st->measure(st->ctx, run->marks, b->heading, " ", 1);
				glue = 0;
				from = i + 1;
			} else if (*p == '\n') {
				CLOSE(i, 0);
				/* The line ends after what was last set; an empty line is one */
				if (s->n_frags && !s->frags[s->n_frags - 1].ends_line)
					s->frags[s->n_frags - 1].ends_line = 1;
				else
					ends = 1;
				pending = 0;
				glue = 0;
				from = i + 1;
			} else if (n == 2 && (unsigned char)p[0] == 0xC2 && (unsigned char)p[1] == 0xAD) {
				CLOSE(i, 1);        /* a soft hyphen: not set, a break allowed */
				from = i + 2;
			} else if (is_wide(p, end - i)) {
				/* A character that is a word: a break before it and after
				 * it, but for the signs that hold on to their neighbor */
				int holds = in_set(p, n, no_start) || (i > from ? 0 : s->n_frags
				            && in_set(b->text + s->frags[s->n_frags - 1].from, s->frags[s->n_frags - 1].len, no_end));

				CLOSE(i, 0);
				glue = holds;
				from = i;
				CLOSE(i + n, 0);
				glue = 0;
				from = i + n;
			} else if (*p == '-' && i > from && i + 1 < end && is_letter(p + 1, end - i - 1)) {
				CLOSE(i + 1, 0);    /* "rabbit-hole": a break after its hyphen */
				glue = 0;
				from = i + 1;
				if (s->n_frags)
					s->frags[s->n_frags - 1].tried = 1;
			}
			i += n;
		}
		CLOSE(end, 0);
#undef CLOSE
	}
}

/* Whether a line may end before fragment `k` */
static int may_break(const setter *s, int k)
{
	const frag *f = &s->frags[k], *prev = &s->frags[k - 1];

	return f->space > 0 || prev->soft || !f->glued;
}

/* Cut fragment `k` in two after `bytes` of it; the first part gets `soft`.
 * False with no memory. */
static int cut(setter *s, const bk_block *b, int k, unsigned bytes, int soft)
{
	const bk_page_style *st = s->st;
	frag *second = frag_new(s, k + 1), *first;

	if (!second)
		return 0;
	first = &s->frags[k];
	*second = *first;
	second->from = first->from + bytes;
	second->len = first->len - bytes;
	second->space = 0;
	second->glued = 1;
	second->w = st->measure(st->ctx, second->marks, b->heading, b->text + second->from, second->len);
	first->len = bytes;
	first->soft = (unsigned char)soft;
	first->ends_line = 0;
	first->tried = 1;
	first->w = st->measure(st->ctx, first->marks, b->heading, b->text + first->from, first->len);
	return 1;
}

/* Fragment `k` does not fit in `room`: break it inside, where the language
 * allows, so that its first part and a hyphen fit. The word is the letters
 * of the fragment: the signs before and after them ("reading," and "(the")
 * stay with their end. True when it was cut. */
static int hyphenate(setter *s, const bk_block *b, int k, float room)
{
	const bk_page_style *st = s->st;
	frag *f = &s->frags[k];
	unsigned char can[64];
	const char *text = b->text + f->from;
	unsigned from = 0, to = f->len;
	float hyphen_w;

	if (!st->hyphens || f->tried || b->pre)
		return 0;
	f->tried = 1;
	while (from < to && !is_letter(text + from, to - from))
		from += char_len(text + from, to - from);
	while (to > from && (((unsigned char)text[to - 1] & 0xC0) == 0x80 || !is_letter(text + to - 1, 1))) {
		/* Back over one character: a sign, or a letter's last byte */
		unsigned back = to - 1;

		while (back > from && ((unsigned char)text[back] & 0xC0) == 0x80)
			back--;
		if (is_letter(text + back, to - back))
			break;
		to = back;
	}
	if (to - from < 5 || to - from > sizeof(can))
		return 0;
	for (unsigned i = from; i < to; i += char_len(text + i, to - i))
		if (!is_letter(text + i, to - i))
			return 0;
	memset(can, 0, sizeof(can));
	st->hyphens(st->ctx, text + from, to - from, can);
	hyphen_w = st->measure(st->ctx, f->marks, b->heading, "-", 1);
	for (unsigned at = to - 2; at >= from + 2; at--)
		if (can[at - 1 - from] && ((unsigned char)text[at] & 0xC0) != 0x80
		    && st->measure(st->ctx, f->marks, b->heading, text, at) + hyphen_w <= room)
			return cut(s, b, k, at, 1);
	return 0;
}

/* Fragment `k` is wider than a whole line: cut it at the last character
 * that fits, one at least */
static int force_cut(setter *s, const bk_block *b, int k, float room)
{
	const bk_page_style *st = s->st;
	const frag *f = &s->frags[k];
	const char *word = b->text + f->from;
	unsigned fit = char_len(word, f->len);

	for (unsigned at = fit; at < f->len; at += char_len(word + at, f->len - at)) {
		if (st->measure(st->ctx, f->marks, b->heading, word, at) > room)
			break;
		fit = at;
	}
	return fit < f->len ? cut(s, b, k, fit, 0) : 1;
}

static void text_block(setter *s, int bi)
{
	const bk_page_style *st = s->st;
	const bk_block *b = &s->doc->blocks[bi];
	float scale = bk_heading_scale(b->heading), line = st->line * scale;
	float left = (float)b->left / 100 * st->size, hang = b->item ? st->size * 1.4f : 0;
	/* A paragraph of prose: not a heading, an item, a row, or lines the
	 * book ends itself (verse, an address) */
	int plain = !b->heading && !b->item && !b->pre && !b->cell && !memchr(b->text, '\n', b->text_n);
	int align = (b->said & BK_SET_ALIGN) ? b->align : (st->justify && plain ? BK_ALIGN_JUSTIFY : BK_ALIGN_START);
	float indent = (b->said & BK_SET_INDENT) ? (float)b->indent / 100 * st->size
	             : plain && s->prev_plain && align != BK_ALIGN_CENTER && align != BK_ALIGN_END ? st->indent * st->size : 0;
	float top = (b->said & BK_SET_TOP) ? (float)b->top / 100 * st->size : b->heading ? st->line : 0;
	float bottom = (b->said & BK_SET_BOTTOM) ? (float)b->bottom / 100 * st->size : b->heading ? st->line * 0.5f : 0;
	int k = 0, first_line = 1;

	if (left > st->width * 0.4f)
		left = st->width * 0.4f;
	left += hang;
	/* A box so narrow that the sides leave no line: the sides give way */
	if (st->width - left - indent < st->size * 4) {
		indent = 0;
		left = st->width > st->size * 4 ? st->width - st->size * 4 : 0;
		hang = hang > left ? left : hang;
	}
	split(s, b);
	if (s->failed || !s->n_frags)
		return;
	if (b->break_before && s->out->pages[s->out->n_pages - 1].count)
		page_new(s, bi, 0);
	/* The space above folds with the space under the block before; a
	 * heading is not left alone at a page's foot */
	if (s->out->pages[s->out->n_pages - 1].count)
		s->y += top > s->owed ? top : s->owed;
	s->owed = 0;
	need(s, b->heading ? line + st->line * 2 : line, bi, 0);
	while (k < s->n_frags && !s->failed) {
		float avail = st->width - left - (first_line ? indent : 0), w = 0, x, extra, each = 0;
		int start = k, end, spaces = 0, wrapped = 0;

		for (end = start; end < s->n_frags;) {
			const frag *f = &s->frags[end];
			/* A line's first space is not set, but where spaces are kept as written */
			float add = (end == start && !b->pre ? 0 : f->space) + f->w;
			int at;

			if (w + add <= avail + 0.01f) {
				w += add;
				end++;
				if (f->ends_line)
					break;
				continue;
			}
			wrapped = 1;
			if (end == start) {
				/* One word wider than a whole line: broken where the
				 * language allows, else at the last character that fits */
				if (!hyphenate(s, b, start, avail) && !force_cut(s, b, start, avail))
					return;
				w = s->frags[start].w;
				end = start + 1;
				break;
			}
			/* The word that does not fit, broken inside where it may be */
			if (may_break(s, end) && hyphenate(s, b, end, avail - w - f->space)) {
				w += s->frags[end].space + s->frags[end].w;
				end++;
				break;
			}
			/* Else back to the last place a line may end. A run of parts
			 * with no such place ends the line where it is. */
			for (at = end; at > start && !may_break(s, at); at--)
				;
			if (at > start) {
				for (int i = at; i < end; i++)
					w -= s->frags[i].space + s->frags[i].w;
				end = at;
			}
			break;
		}
		need(s, line, bi, s->frags[start].from);
		for (int i = start + 1; i < end; i++)
			spaces += s->frags[i].space > 0;
		extra = avail - w - (wrapped && s->frags[end - 1].soft ? st->measure(st->ctx, s->frags[end - 1].marks, b->heading, "-", 1) : 0);
		x = left + (first_line ? indent : 0);
		if (align == BK_ALIGN_CENTER)
			x += extra / 2;
		else if (align == BK_ALIGN_END)
			x += extra;
		else if (align == BK_ALIGN_JUSTIFY && wrapped && spaces && extra > 0 && extra / (float)spaces <= st->size * 0.6f)
			each = extra / (float)spaces;
		if (first_line && b->item) {
			bk_piece *m = piece_new(s);

			if (!m)
				return;
			m->kind = BK_PIECE_MARK;
			m->x = left - hang;
			m->y = s->y + st->ascent * scale;
			m->block = bi;
			m->from = s->frags[start].from;
			m->number = b->item == BK_ITEM_NUMBER ? b->number : 0;
		}
		for (int i = start; i < end; i++) {
			const frag *f = &s->frags[i];
			bk_piece *p = piece_new(s);

			if (!p)
				return;
			if (i > start || b->pre)
				x += f->space + (f->space > 0 && i > start ? each : 0);
			p->kind = BK_PIECE_TEXT;
			p->x = x;
			p->y = s->y + st->ascent * scale - ((f->marks & BK_RUN_SUPER) ? st->size * 0.35f : 0)
			       + ((f->marks & BK_RUN_SUB) ? st->size * 0.15f : 0);
			p->w = f->w;
			p->block = bi;
			p->from = f->from;
			p->len = f->len;
			p->marks = f->marks;
			p->link = f->link;
			p->heading = b->heading;
			p->hyphen = (unsigned char)(i == end - 1 && wrapped && f->soft);
			x += f->w;
		}
		s->y += line;
		first_line = 0;
		k = end;
	}
	s->owed = bottom;
	s->prev_plain = plain;
}

static void picture_block(setter *s, int bi)
{
	const bk_page_style *st = s->st;
	const bk_block *b = &s->doc->blocks[bi];
	int pw = 0, ph = 0;
	float w, h;
	bk_piece *p;

	s->prev_plain = 0;
	if (!st->picture || !st->picture(st->ctx, b->src, &pw, &ph) || pw < 1 || ph < 1)
		return;     /* a picture the reader cannot show takes no room */
	/* A picture made for a page fills the box's width; a small one keeps
	 * the share of a page it was made for */
	w = pw >= 300 ? st->width : st->width * (float)pw / 300;
	h = w * (float)ph / (float)pw;
	if (h > st->height) {
		h = st->height;
		w = h * (float)pw / (float)ph;
	}
	if (b->break_before && s->out->pages[s->out->n_pages - 1].count)
		page_new(s, bi, 0);
	if (s->out->pages[s->out->n_pages - 1].count)
		s->y += s->owed > st->line * 0.5f ? s->owed : st->line * 0.5f;
	s->owed = 0;
	need(s, h, bi, 0);
	if (!(p = piece_new(s)))
		return;
	p->kind = BK_PIECE_PICTURE;
	p->x = (st->width - w) / 2;
	p->y = s->y;
	p->w = w;
	p->h = h;
	p->block = bi;
	s->y += h;
	s->owed = st->line * 0.5f;
}

bk_layout *bk_layout_start(const bk_doc *doc, const bk_page_style *style)
{
	bk_layout *l = calloc(1, sizeof(*l));
	setter *s = calloc(1, sizeof(*s));

	if (!l || !s) {
		free(l);
		free(s);
		return NULL;
	}
	s->doc = doc;
	s->style = *style;
	s->st = &s->style;
	s->out = l;
	l->setting = s;
	for (int i = 0; i < doc->n_blocks; i++)
		s->weight += weight_of(&doc->blocks[i]);
	page_new(s, 0, 0);
	if (s->failed) {
		bk_layout_free(l);
		return NULL;
	}
	/* (a doc with no block is one page with nothing, and done) */
	bk_layout_more(l, 0, 0);
	return l;
}

/* The blocks are all set, or cannot be: the pages there are are whole */
static void finish(bk_layout *l)
{
	free(l->setting->frags);
	free(l->setting);
	l->setting = NULL;
	l->done = 1;
	l->whole = l->n_pages;
}

int bk_layout_more(bk_layout *l, int pages, int blocks)
{
	setter *s = l->setting;
	const bk_page_style *style;

	if (l->done)
		return 1;
	style = s->st;
	while (l->blocks < s->doc->n_blocks && (l->whole < pages || l->blocks < blocks)) {
		int i = l->blocks;
		const bk_block *b = &s->doc->blocks[i];

		if (b->kind == BK_BLOCK_TEXT) {
			text_block(s, i);
		} else if (b->kind == BK_BLOCK_PICTURE) {
			picture_block(s, i);
		} else {
			bk_piece *p;

			if (l->pages[l->n_pages - 1].count)
				s->y += s->owed;
			s->owed = 0;
			need(s, style->line, i, 0);
			if ((p = piece_new(s)) != NULL) {
				p->kind = BK_PIECE_RULE;
				p->x = style->width * 0.3f;
				p->w = style->width * 0.4f;
				p->y = s->y + style->line * 0.5f;
				p->block = i;
			}
			s->y += style->line;
			s->prev_plain = 0;
		}
		if (s->failed) {
			/* No memory: the pages before the one being filled stay */
			if (l->n_pages > 1)
				l->n_pages--;
			l->n_pieces = l->pages[l->n_pages - 1].first + l->pages[l->n_pages - 1].count;
			finish(l);
			return 0;
		}
		s->set += weight_of(b);
		l->blocks = i + 1;
		l->whole = l->n_pages - 1;
	}
	if (l->blocks >= s->doc->n_blocks)
		finish(l);
	return 1;
}

bk_layout *bk_layout_make(const bk_doc *doc, const bk_page_style *style)
{
	bk_layout *l = bk_layout_start(doc, style);

	if (l && !bk_layout_more(l, 0, doc->n_blocks)) {
		bk_layout_free(l);
		return NULL;
	}
	return l;
}

void bk_layout_free(bk_layout *l)
{
	if (!l)
		return;
	if (l->setting)
		free(l->setting->frags);
	free(l->setting);
	free(l->pieces);
	free(l->pages);
	free(l);
}

int bk_layout_page_of(const bk_layout *l, int block, unsigned at)
{
	int page = 0;

	for (int i = 1; l && i < l->n_pages; i++)
		if (l->pages[i].block < block || (l->pages[i].block == block && l->pages[i].at <= at))
			page = i;
	return page;
}

int bk_layout_pages_near(const bk_layout *l)
{
	const setter *s = l->setting;
	int all;

	if (l->done || !s)
		return l->n_pages;
	/* As many as the whole doc makes at the rate of the part that is set */
	all = s->set > 0 ? (int)((double)(l->whole ? l->whole : 1) * s->weight / s->set + 0.5) : l->n_pages;
	return all > l->n_pages ? all : l->n_pages;
}

int bk_layout_page_near(const bk_layout *l, int block, unsigned at)
{
	const setter *s = l->setting;
	double before = 0;
	int page, all;

	if (l->done || !s || block < l->blocks)
		return bk_layout_page_of(l, block, at);
	/* A place in the part to come: as far into the pages there will be as
	 * it is into the doc */
	for (int i = 0; i < block && i < s->doc->n_blocks; i++)
		before += weight_of(&s->doc->blocks[i]);
	before += block < s->doc->n_blocks ? (double)at : 0;
	all = bk_layout_pages_near(l);
	page = s->weight > 0 ? (int)((double)all * before / s->weight) : 0;
	if (page < l->whole)
		page = l->whole;
	return page >= all ? all - 1 : page;
}

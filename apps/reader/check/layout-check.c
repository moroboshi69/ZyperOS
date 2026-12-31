/* SPDX-License-Identifier: MIT */
/* check-layout: blocks set as lines on pages (src/layout.c), with a measure
 * of the check's own (every character half an em, a bold one a little more)
 * so that it needs no screen and no typeface. For pages of text in several
 * shapes, at several sizes of box and type, each layout is held to what any
 * layout must keep:
 *
 *   - every byte of every text block is set once, in order, but for the
 *     spaces, tabs, line ends and soft hyphens a line break takes;
 *   - no piece is outside the box, and the pieces of a line do not overlap;
 *   - each page starts after the one before, and the page of a place is
 *     the page that holds it;
 *   - set in parts (a page more at a time, a block more at a time) it is
 *     the layout set at once, piece for piece, the pages that are said to
 *     be whole never change after, and the pages told ahead are never
 *     fewer than those there are.
 *
 * LAYOUT_PRINT=1 LAYOUT_PAGE=n writes page n's lines out, to read them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/layout.h"

static int failures;

static float measure(void *ctx, unsigned marks, int heading, const char *text, size_t n)
{
	float em = *(float *)ctx * bk_heading_scale(heading) * ((marks & (BK_RUN_SMALL | BK_RUN_SUPER | BK_RUN_SUB)) ? 0.75f : 1);
	float w = 0;

	for (size_t i = 0; i < n; i++)
		if (((unsigned char)text[i] & 0xC0) != 0x80)
			w += (unsigned char)text[i] >= 0xE2 ? em : (marks & BK_RUN_BOLD) ? em * 0.55f : em * 0.5f;
	return w;
}

/* A break after every third letter: no language, and enough for the rules */
static void hyphens(void *ctx, const char *word, size_t n, unsigned char *can)
{
	(void)ctx;
	(void)word;
	for (size_t i = 2; i + 2 < n; i += 3)
		can[i] = 1;
}

static int picture(void *ctx, const char *src, int *w, int *h)
{
	(void)ctx;
	if (strstr(src, "missing"))
		return 0;
	*w = strstr(src, "small") ? 120 : 800;
	*h = strstr(src, "tall") ? 2400 : 600;
	return 1;
}

static void fail(const char *name, const char *what, int page)
{
	fprintf(stderr, "check-layout: FAIL %s: %s (page %d)\n", name, what, page);
	failures++;
}

static void hold(const char *name, const bk_doc *d, const bk_layout *l, const bk_page_style *st)
{
	int block = -1, last_block = 0;
	unsigned at = 0, last_at = 0;

	if (!l || l->n_pages < 1) {
		fail(name, "no layout", 0);
		return;
	}
	for (int p = 0; p < l->n_pages; p++) {
		const bk_page *pg = &l->pages[p];
		float line_y = -1, line_x = 0;

		if (p && (pg->count == 0 || pg->block < last_block || (pg->block == last_block && pg->at <= last_at && d->blocks[pg->block].kind == BK_BLOCK_TEXT && pg->at < last_at)))
			fail(name, "a page that does not start after the one before", p);
		last_block = pg->block;
		last_at = pg->at;
		if (pg->count && bk_layout_page_of(l, pg->block, pg->at) != p && !(p && l->pages[p - 1].block == pg->block && l->pages[p - 1].at == pg->at))
			fail(name, "the page of a page's own place is another page", p);
		for (int i = pg->first; i < pg->first + pg->count; i++) {
			const bk_piece *pc = &l->pieces[i];
			const bk_block *b = &d->blocks[pc->block];

			if (pc->x < -0.01f || pc->y < -0.01f || pc->y > st->height + 0.01f
			    || (pc->kind == BK_PIECE_PICTURE && (pc->y + pc->h > st->height + 0.01f || pc->x + pc->w > st->width + 0.01f)))
				fail(name, "a piece outside the box", p);
			if (pc->kind != BK_PIECE_TEXT)
				continue;
			/* A fragment that is one character wider than the box is the
			 * one thing that may stand past its edge */
			if (pc->x + pc->w > st->width + 0.01f && pc->len > 4)
				fail(name, "text past the box's edge", p);
			if (pc->block != block) {
				/* The block before it was set to its end */
				if (block >= 0 && d->blocks[block].kind == BK_BLOCK_TEXT && at != d->blocks[block].text_n)
					fail(name, "a block not set to its end", p);
				for (int k = block + 1; k < pc->block; k++)
					if (d->blocks[k].kind == BK_BLOCK_TEXT)
						fail(name, "a text block left out", p);
				block = pc->block;
				at = 0;
			}
			/* Between two pieces: only what a break takes */
			for (; at < pc->from; at++) {
				unsigned char c = (unsigned char)b->text[at];

				if (c != ' ' && c != '\n' && c != '\t' && c != 0xC2 && c != 0xAD) {
					fail(name, "a byte of text that was not set", p);
					break;
				}
			}
			if (pc->from != at || pc->from + pc->len > b->text_n)
				fail(name, "a piece out of its order", p);
			at = pc->from + pc->len;
			if (pc->y != line_y) {
				line_y = pc->y;
				line_x = -1;
			}
			if (!(pc->marks & (BK_RUN_SUPER | BK_RUN_SUB)) && pc->x + 0.01f < line_x)
				fail(name, "two pieces of a line over each other", p);
			line_x = pc->x + pc->w;
		}
	}
	if (block >= 0 && at != d->blocks[block].text_n)
		fail(name, "the last block not set to its end", l->n_pages - 1);
	for (int k = block + 1; k < d->n_blocks; k++)
		if (d->blocks[k].kind == BK_BLOCK_TEXT)
			fail(name, "a text block at the end left out", l->n_pages - 1);
}

/* A page's lines as text, a line a line, "|" where a line was full to its edge */
static void write_out(const bk_doc *d, const bk_layout *l, const bk_page_style *st, char *out, size_t room)
{
	size_t w = 0;

#define ADD(...) w += (size_t)snprintf(out + w, w < room ? room - w : 0, __VA_ARGS__)
	out[0] = 0;
	for (int p = 0; p < l->n_pages; p++) {
		float y = -1, end = 0;

		ADD("page %d from %d:%u\n", p + 1, l->pages[p].block, l->pages[p].at);
		for (int i = l->pages[p].first; i < l->pages[p].first + l->pages[p].count; i++) {
			const bk_piece *pc = &l->pieces[i];

			if (pc->kind == BK_PIECE_PICTURE) { ADD("%s[picture %.0f x %.0f at %.0f,%.0f]", y >= 0 ? "\n" : "", pc->w, pc->h, pc->x, pc->y); y = pc->y; end = 0; continue; }
			if (pc->kind == BK_PIECE_RULE) { ADD("%s[rule]", y >= 0 ? "\n" : ""); y = pc->y; end = 0; continue; }
			if (pc->kind == BK_PIECE_MARK) { ADD("%s%s", y >= 0 ? "\n" : "", pc->number ? "N. " : "* "); y = pc->y; end = pc->x; continue; }
			if (pc->y != y && !(pc->marks & (BK_RUN_SUPER | BK_RUN_SUB))) {
				if (y >= 0) ADD("%s\n", end > st->width - 0.5f ? "|" : "");
				ADD("%*s", (int)(pc->x / (st->size * 0.5f) + 0.5f), "");
				y = pc->y;
			} else if (pc->x > end + 0.01f) {
				ADD(" ");
			}
			ADD("%.*s%s", (int)pc->len, d->blocks[pc->block].text + pc->from, pc->hyphen ? "-" : "");
			end = pc->x + pc->w + (pc->hyphen ? st->size * 0.5f : 0);
		}
		ADD("%s\n", end > st->width - 0.5f ? "|" : "");
	}
#undef ADD
}

/* The same doc set in parts: by pages where `by_pages`, else by blocks */
static void parts(const char *name, const bk_doc *d, const bk_layout *all, const bk_page_style *st, int by_pages)
{
	bk_layout *l = bk_layout_start(d, st);
	bk_page *were = NULL;
	int n_were = 0;

	if (!l) {
		fail(name, "a layout in parts did not start", 0);
		return;
	}
	while (!l->done) {
		int whole = l->whole, blocks = l->blocks;

		if (!bk_layout_more(l, by_pages ? whole + 1 : 0, by_pages ? 0 : blocks + 1)) {
			fail(name, "a layout in parts ran out of memory", l->n_pages);
			break;
		}
		if (l->whole < whole || l->blocks < blocks || (l->whole == whole && l->blocks == blocks && !l->done))
			fail(name, "a part set nothing more", l->n_pages);
		if (l->whole > l->n_pages || (!l->done && l->whole != l->n_pages - 1))
			fail(name, "the whole pages are not all but the one being filled", l->n_pages);
		if (bk_layout_pages_near(l) < l->n_pages)
			fail(name, "fewer pages told ahead than there are", l->n_pages);
		/* The pages that were whole are as they were */
		for (int p = 0; p < n_were; p++)
			if (memcmp(&were[p], &l->pages[p], sizeof(bk_page)) != 0)
				fail(name, "a whole page changed as more was set", p);
		free(were);
		n_were = l->whole;
		were = malloc((size_t)(n_were ? n_were : 1) * sizeof(bk_page));
		if (were)
			memcpy(were, l->pages, (size_t)n_were * sizeof(bk_page));
		else
			n_were = 0;
		/* A place in a whole page is told as it is; one to come is told inside the pages to come */
		for (int p = 0; p < l->whole; p++)
			if (l->pages[p].count && l->pages[p].block < l->blocks && bk_layout_page_near(l, l->pages[p].block, l->pages[p].at) != bk_layout_page_of(l, l->pages[p].block, l->pages[p].at))
				fail(name, "the page of a place that is set was told otherwise", p);
		if (!l->done && bk_layout_page_near(l, d->n_blocks, 0) >= bk_layout_pages_near(l))
			fail(name, "the page of the doc's end was told past the pages there will be", l->n_pages);
	}
	free(were);
	if (l->n_pages != all->n_pages || l->n_pieces != all->n_pieces || l->whole != l->n_pages || bk_layout_pages_near(l) != l->n_pages)
		fail(name, by_pages ? "set a page at a time, it has other pages" : "set a block at a time, it has other pages", l->n_pages);
	else if (memcmp(l->pages, all->pages, (size_t)l->n_pages * sizeof(bk_page)) != 0 || memcmp(l->pieces, all->pieces, (size_t)l->n_pieces * sizeof(bk_piece)) != 0)
		fail(name, by_pages ? "set a page at a time, its pieces are others" : "set a block at a time, its pieces are others", l->n_pages);
	bk_layout_free(l);
}

static const char *pages[][2] = {
	{ "a chapter", "<body><h1>Chapter I<br/>Down the Rabbit-Hole</h1><p>Alice was beginning to get <i>very</i> tired of sitting by her sister on the bank, and of having nothing to do: once or twice she had peeped into the book her sister was reading, but it had no pictures or conversations in it.</p><p>So she was considering in her own mind whether the pleasure of making a daisy-chain would be worth the trouble of getting up and picking the daisies, when suddenly a White Rabbit with pink eyes ran close by her.<sup>1</sup></p><p style='text-align:center'>* * *</p><p>There was nothing so remarkable in that.</p></body>" },
	{ "a poem, a list, a quote", "<body><p>Before the poem.</p><div style='margin-left:2em'><p>How doth the little crocodile<br/>Improve his shining tail,<br/>And pour the waters of the Nile<br/>On every golden scale!</p></div><ul><li>One item that is long enough to go over the end of its line and on to the next</li><li>Two</li></ul><ol><li>First</li><li>Second</li></ol><blockquote><p>A quote that is set in from the left side and wraps.</p></blockquote><pre>  kept\n    as written</pre></body>" },
	{ "long words and soft hyphens", "<body><p>Donaudampfschifffahrtsgesellschaftskapit\xC3\xA4n and super\xC2\xAD""cali\xC2\xAD""fragilistic\xC2\xAD""expi\xC2\xAD""alidocious and a-b-c-d-e-f-g-h-i-j-k-l-m-n-o-p-q-r-s-t-u-v-w-x-y-z and https://example.org/a/very/long/address/with/no/place/to/break/it/anywhere/at/all.html end.</p></body>" },
	{ "Japanese", "<body><p>\xE5\x90\xBE\xE8\xBC\xA9\xE3\x81\xAF\xE7\x8C\xAB\xE3\x81\xA7\xE3\x81\x82\xE3\x82\x8B\xE3\x80\x82\xE5\x90\x8D\xE5\x89\x8D\xE3\x81\xAF\xE3\x81\xBE\xE3\x81\xA0\xE7\x84\xA1\xE3\x81\x84\xE3\x80\x82\xE3\x81\xA9\xE3\x81\x93\xE3\x81\xA7\xE7\x94\x9F\xE3\x82\x8C\xE3\x81\x9F\xE3\x81\x8B\xE3\x81\xA8\xE3\x82\x93\xE3\x81\xA8\xE8\xA6\x8B\xE5\xBD\x93\xE3\x81\x8C\xE3\x81\xA4\xE3\x81\x8B\xE3\x81\xAC\xE3\x80\x82\xE3\x80\x8C\xE3\x83\x8B\xE3\x83\xA3\xE3\x83\xBC\xE3\x83\x8B\xE3\x83\xA3\xE3\x83\xBC\xE3\x80\x8D\xE3\x81\xA8\xE6\xB3\xA3\xE3\x81\x84\xE3\x81\xA6\xE3\x81\x84\xE3\x81\x9F\xE4\xBA\x8B\xE3\x81\xA0\xE3\x81\x91\xE3\x81\xAF\xE8\xA8\x98\xE6\x86\xB6\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x84\xE3\x82\x8B\xE3\x80\x82 Alice and \xE7\x8C\xAB mixed.</p></body>" },
	{ "pictures, rules, breaks, a table", "<body><p>Text.</p><img src='big.jpg'/><p>After a picture.</p><img src='small.png'/><img src='tall.jpg'/><img src='missing.jpg' alt='gone'/><hr/><h2 style='page-break-before:always'>A New Page</h2><table><tr><td>a</td><td>b</td></tr><tr><td>c</td><td>d</td></tr></table><h3>A heading at the foot</h3><p>Its paragraph, which must stay with it and is long enough to need more than one line of the page.</p></body>" },
};

int main(void)
{
	static const float boxes[][3] = { { 880, 648, 49 }, { 880, 648, 37 }, { 1040, 648, 37 }, { 928, 684, 70 }, { 400, 300, 44 }, { 180, 140, 37 } };
	int n_layouts = 0;
	char *got = malloc(1 << 16);

	for (size_t p = 0; p < sizeof(pages) / sizeof(pages[0]); p++) {
		bk_doc *d = bk_doc_read(pages[p][1], strlen(pages[p][1]), "", NULL, NULL);

		for (size_t k = 0; d && k < sizeof(boxes) / sizeof(boxes[0]) * 2; k++) {
			float em = boxes[k / 2][2];
			bk_page_style st = { .width = boxes[k / 2][0], .height = boxes[k / 2][1], .size = em, .line = (float)(int)(em * 1.45f),
				.ascent = em, .indent = 1.3f, .justify = (int)(k % 2), .measure = measure, .hyphens = k % 4 < 2 ? hyphens : NULL,
				.picture = picture, .ctx = &em };
			bk_layout *l = bk_layout_make(d, &st);
			char name[96];

			snprintf(name, sizeof(name), "%s at %.0f in %.0f x %.0f%s", pages[p][0], em, st.width, st.height, st.justify ? ", justified" : "");
			hold(name, d, l, &st);
			if (l) {
				parts(name, d, l, &st, 1);
				parts(name, d, l, &st, 0);
			}
			if (getenv("LAYOUT_PAGE") && (int)p == atoi(getenv("LAYOUT_PAGE")) && k == 1 && l) {
				write_out(d, l, &st, got, 1 << 16);
				if (getenv("LAYOUT_PRINT"))
					printf("%s", got);
			}
			bk_layout_free(l);
			n_layouts++;
		}
		if (!d)
			fail(pages[p][0], "no blocks", 0);
		bk_doc_free(d);
	}
	free(got);
	if (failures) {
		fprintf(stderr, "check-layout: %d failed\n", failures);
		return 1;
	}
	printf("check-layout: PASS (%d layouts of %zu pages, each also set in parts)\n", n_layouts, sizeof(pages) / sizeof(pages[0]));
	return 0;
}

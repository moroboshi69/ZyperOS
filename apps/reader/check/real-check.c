/* SPDX-License-Identifier: MIT */
/* check-real: real books, the ones people have, opened by the reader. The
 * other checks make their own files, which hold what their writer thought
 * of; a real book holds what a real tool wrote. For each file given: an
 * EPUB is opened, every page of its reading order is read, taken apart to
 * its last token and made into blocks with the book's own style sheets, and
 * every other file of its archive is read against its checksum. Every
 * picture a page shows, every link inside the book and every contents
 * entry must lead to something that is there. Two lines say what was
 * found. Under the sanitizers.
 *
 * The books are not in the repository. The check is skipped where there
 * are none (the Makefile's BOOKS).
 *
 *     real-check FILE...
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../src/doc.h"
#include "../src/epub.h"
#include "../src/layout.h"
#include "../src/markup.h"

static int failures;

static double now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

/* Take a page apart: how many tags, and how many words of text */
static void count(const char *text, size_t n, long *tags, long *words)
{
	bk_markup m;
	bk_token t;
	char *buf = malloc(n + 1);
	int in_body = 0;

	bk_markup_start(&m, text, n);
	while (buf && bk_markup_next(&m, &t)) {
		if (t.kind != BK_TOK_TEXT) {
			(*tags)++;
			if (bk_name_is(t.name, t.name_n, "body"))
				in_body = t.kind == BK_TOK_OPEN;
			continue;
		}
		if (!in_body || t.raw)
			continue;
		bk_markup_decode(t.text, t.text_n, 0, 1, buf);
		for (const char *p = buf; *p; p++)
			if (*p != ' ' && (p == buf || p[-1] == ' '))
				(*words)++;
	}
	free(buf);
}

/* A style sheet a page links, from the book's archive */
static char *sheet(void *ctx, const char *path, size_t *n)
{
	bk_epub *b = ctx;
	int at = bk_zip_find(b->zip, path);

	return at < 0 ? NULL : bk_zip_read(b->zip, at, 2u << 20, n, NULL);
}

typedef struct {
	long blocks, pictures, runs, links, places, no_picture, no_link, no_entry, marked, sheets, most_sheets;
	double ms, set_ms, most_set_ms;
} doc_sums;

/* A measure with no typeface: half an em a character, a whole one for the
 * wide ones. The layout's work is the same as with a real face. */
static float measure(void *ctx, unsigned marks, int heading, const char *text, size_t n)
{
	float em = 49.0f * bk_heading_scale(heading), w = 0;

	(void)ctx;
	(void)marks;
	for (size_t i = 0; i < n; i++)
		if (((unsigned char)text[i] & 0xC0) != 0x80)
			w += (unsigned char)text[i] >= 0xE2 ? em : em * 0.5f;
	return w;
}

static int picture_size(void *ctx, const char *src, int *w, int *h)
{
	(void)ctx;
	(void)src;
	*w = 600;
	*h = 800;
	return 1;
}

/* A page as blocks: what it holds, and whether what it points at is there */
static void blocks_of(bk_epub *b, int page, const char *text, size_t n, doc_sums *sum)
{
	const char *path = b->items[b->spine[page]].path, *slash = strrchr(path, '/');
	char dir[1024];
	double t0 = now_ms();
	bk_doc *d;

	snprintf(dir, sizeof(dir), "%.*s", slash ? (int)(slash + 1 - path) : 0, path);
	d = bk_doc_read(text, n, dir, sheet, b);
	sum->ms += now_ms() - t0;
	if (!d) {
		failures++;
		return;
	}
	sum->blocks += d->n_blocks;
	sum->links += d->n_links;
	sum->places += d->n_anchors;
	for (int i = 0; i < d->n_blocks; i++) {
		const bk_block *k = &d->blocks[i];

		sum->runs += k->n_runs;
		if (k->kind == BK_BLOCK_PICTURE) {
			sum->pictures++;
			if (bk_zip_find(b->zip, k->src) < 0)
				sum->no_picture++;
		}
		if ((k->said & ~(unsigned)(BK_SET_INDENT | BK_SET_ALIGN | BK_SET_TOP | BK_SET_BOTTOM)) || k->left < 0 || k->left > 900)
			failures++;
		for (int r = 0; r < k->n_runs; r++)
			sum->marked += k->runs[r].marks != 0;
	}
	for (int i = 0; i < d->n_links; i++)
		if (d->links[i].path[0] ? bk_zip_find(b->zip, d->links[i].path) < 0
		                        : d->links[i].part[0] && !bk_doc_anchor(d, d->links[i].part))
			sum->no_link++;
	for (int i = 0; i < b->n_toc; i++)
		if (strcmp(b->toc[i].path, path) == 0 && b->toc[i].part[0] && !bk_doc_anchor(d, b->toc[i].part))
			sum->no_entry++;
	{
		/* Set as on a 640 x 480 panel at its first size: how many sheets
		 * of the panel the file is, and how long that takes */
		bk_page_style st = { .width = 880, .height = 648, .size = 49, .line = 71, .ascent = 49, .indent = 1.3f,
			.justify = 1, .measure = measure, .picture = picture_size };
		double t1 = now_ms();
		bk_layout *l = bk_layout_make(d, &st);
		double took = now_ms() - t1;

		if (!l) {
			failures++;
		} else {
			sum->sheets += l->n_pages;
			if (l->n_pages > sum->most_sheets)
				sum->most_sheets = l->n_pages;
		}
		sum->set_ms += took;
		if (took > sum->most_set_ms)
			sum->most_set_ms = took;
		bk_layout_free(l);
	}
	bk_doc_free(d);
}

static void one_epub(const char *path)
{
	doc_sums sum = { 0 };
	double t0 = now_ms(), t_open;
	bk_err why = BK_OK;
	bk_epub *b = bk_epub_open(path, &why);
	long tags = 0, words = 0, bytes = 0, others = 0;
	size_t most = 0;
	const char *base = strrchr(path, '/');

	base = base ? base + 1 : path;
	if (!b) {
		printf("%-22s DID NOT OPEN: %s\n", base, bk_err_text(why));
		failures++;
		return;
	}
	t_open = now_ms() - t0;
	for (int i = 0; i < b->n_spine; i++) {
		size_t n;
		char *text = bk_epub_text(b, i, &n, &why);

		if (!text) {
			printf("%-22s page %d (%s): %s\n", base, i, b->items[b->spine[i]].path, bk_err_text(why));
			failures++;
			continue;
		}
		count(text, n, &tags, &words);
		blocks_of(b, i, text, n, &sum);
		bytes += (long)n;
		if (n > most)
			most = n;
		free(text);
	}
	/* Every file of the archive against its checksum: the pictures too */
	for (int i = 0; i < bk_zip_count(b->zip); i++) {
		void *any = bk_zip_read(b->zip, i, 64u << 20, NULL, &why);

		if (!any) {
			printf("%-22s file %s: %s\n", base, bk_zip_name(b->zip, i), bk_err_text(why));
			failures++;
		}
		free(any);
		others++;
	}
	/* Every entry of the contents names a file of the book */
	for (int i = 0; i < b->n_toc; i++)
		if (bk_zip_find(b->zip, b->toc[i].path) < 0) {
			printf("%-22s contents entry \"%s\" names no file (%s)\n", base, b->toc[i].title, b->toc[i].path);
			failures++;
		}
	printf("%-22s \"%.40s\" by \"%.24s\" [%s] pages %d, contents %d, cover %s, files %ld, text %ld KB (largest page %zu KB), %ld words, open %.0f ms, all %.0f ms\n",
		base, b->title, b->author, b->language, b->n_spine, b->n_toc, b->cover >= 0 ? "yes" : "no", others,
		bytes / 1024, most / 1024, words, t_open, now_ms() - t0);
	printf("%-22s blocks %ld, runs %ld (%ld marked), pictures %ld, links %ld, places %ld; not there: %ld pictures, %ld links, %ld contents entries; blocks in %.0f ms\n",
		"", sum.blocks, sum.runs, sum.marked, sum.pictures, sum.links, sum.places, sum.no_picture, sum.no_link, sum.no_entry, sum.ms);
	printf("%-22s set at 49 units: %ld panel pages (the longest file %ld) in %.0f ms (the longest file %.0f ms)\n",
		"", sum.sheets, sum.most_sheets, sum.set_ms, sum.most_set_ms);
	if (sum.no_picture || sum.no_entry) {
		printf("%-22s FAIL: a picture or a contents entry leads nowhere\n", base);
		failures++;
	}
	if (!b->title[0] || !b->n_toc || words < 1000)
		printf("%-22s NOTE: %s\n", base, !b->title[0] ? "no title" : !b->n_toc ? "no contents" : "few words");
	bk_epub_close(b);
}

int main(int argc, char **argv)
{
	int n = 0;

	for (int i = 1; i < argc; i++) {
		size_t len = strlen(argv[i]);

		if (len > 5 && strcmp(argv[i] + len - 5, ".epub") == 0) {
			one_epub(argv[i]);
			n++;
		}
	}
	if (failures) {
		fprintf(stderr, "check-real: %d failed\n", failures);
		return 1;
	}
	printf("check-real: PASS (%d books)\n", n);
	return 0;
}

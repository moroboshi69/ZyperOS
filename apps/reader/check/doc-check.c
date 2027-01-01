/* SPDX-License-Identifier: MIT */
/* check-doc: a page of XHTML into blocks and runs (src/doc.c). Each case of
 * doc-cases.txt is a page and what the reader must make of it, written a
 * block a line:
 *
 *     T h2 break align=center top=200 |its text| [0+4 i] [9+3 b>0]
 *
 * T text, P a picture (its file after "src="), R a rule; then what the book
 * said of it; its text between bars ("\n" a forced line end, "\t" between a
 * row's cells); then each run that has a mark or a link: where it starts,
 * its length, its marks (i italic, b bold, s small, L large, c small caps,
 * u under, x through, ^ raised, v lowered, m mono) and ">" with its link.
 * Then "#id block at" for each place and ">n path#part" for each link.
 *
 *     doc-check CASES_FILE            check
 *     doc-check CASES_FILE --print    write what the reader makes of each
 *
 * Then every case's page with bytes changed at random, 1000 times, each
 * result held to its own bounds, under the sanitizers. Then the pages of
 * broken HTML below, and the ones too long to write down: tags never closed,
 * tags too deep, more sheets than a page may have. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/doc.h"

#define GOT_ROOM (1 << 16)

static int failures;

static char *sheet(void *ctx, const char *path, size_t *n)
{
	/* One sheet a case can link: its name says what it holds */
	const char *text = strcmp(path, "OEBPS/css/book.css") == 0 ? "p { text-indent: 1em } .c { text-align: center }" : NULL;
	char *copy;

	(void)ctx;
	if (!text)
		return NULL;
	copy = malloc(strlen(text) + 1);
	strcpy(copy, text);
	*n = strlen(text);
	return copy;
}

static void dump(const bk_doc *d, char *out, size_t room)
{
	static const char *align[] = { "start", "center", "end", "justify" };
	static const char marks[] = "ibscux^vmL";
	size_t w = 0;

	out[0] = 0;
#define ADD(...) w += (size_t)snprintf(out + w, w < room ? room - w : 0, __VA_ARGS__)
	for (int i = 0; i < d->n_blocks; i++) {
		const bk_block *b = &d->blocks[i];

		ADD("%c", "TPR"[b->kind]);
		if (b->heading) ADD(" h%d", b->heading);
		if (b->break_before) ADD(" break");
		if (b->item == BK_ITEM_BULLET) ADD(" item");
		if (b->item == BK_ITEM_NUMBER) ADD(" item=%d", b->number);
		if (b->pre) ADD(" pre");
		if (b->cell) ADD(" cells");
		if (b->left) ADD(" left=%d", b->left);
		if (b->said & BK_SET_ALIGN) ADD(" align=%s", align[b->align]);
		if (b->said & BK_SET_INDENT) ADD(" indent=%d", b->indent);
		if (b->said & BK_SET_TOP) ADD(" top=%d", b->top);
		if (b->said & BK_SET_BOTTOM) ADD(" bottom=%d", b->bottom);
		if (b->src) ADD(" src=%s", b->src);
		ADD(" |");
		for (unsigned k = 0; k < b->text_n; k++) {
			if (b->text[k] == '\n') ADD("\\n");
			else if (b->text[k] == '\t') ADD("\\t");
			else ADD("%c", b->text[k]);
		}
		ADD("|");
		for (int k = 0; k < b->n_runs; k++) {
			const bk_run *r = &b->runs[k];

			if (!r->marks && r->link < 0)
				continue;
			ADD(" [%u+%u ", r->start, r->len);
			for (int m = 0; m < 10; m++)
				if (r->marks & (1 << m)) ADD("%c", marks[m]);
			if (r->link >= 0) ADD(">%d", r->link);
			ADD("]");
		}
		ADD("\n");
	}
	for (int i = 0; i < d->n_anchors; i++)
		ADD("#%s %d %u\n", d->anchors[i].id, d->anchors[i].block, d->anchors[i].at);
	for (int i = 0; i < d->n_links; i++)
		ADD(">%d %s#%s%s\n", i, d->links[i].path, d->links[i].part, d->links[i].note ? " note" : "");
#undef ADD
}

/* What every result must hold to, whatever the page was */
static int sound(const bk_doc *d)
{
	for (int i = 0; i < d->n_blocks; i++) {
		const bk_block *b = &d->blocks[i];
		unsigned at = 0;

		if (!b->text || strlen(b->text) != b->text_n || b->kind > BK_BLOCK_RULE || b->left < 0 || b->left > 900
		    || (b->kind == BK_BLOCK_PICTURE) != (b->src != NULL) || (b->kind == BK_BLOCK_TEXT && !b->text_n))
			return 0;
		for (int k = 0; k < b->n_runs; k++) {
			const bk_run *r = &b->runs[k];

			if (r->start != at || !r->len || r->start + r->len > b->text_n || r->link >= d->n_links)
				return 0;
			at = r->start + r->len;
		}
		if (b->kind == BK_BLOCK_TEXT && at != b->text_n)
			return 0;
	}
	for (int i = 0; i < d->n_anchors; i++) {
		const bk_anchor *a = &d->anchors[i];

		if (a->block < 0 || a->block > d->n_blocks || (a->block < d->n_blocks && a->at > d->blocks[a->block].text_n)
		    || (a->block == d->n_blocks && a->at))
			return 0;
	}
	return 1;
}

static uint64_t rng = 11;
static unsigned rnd(void)
{
	rng = rng * 6364136223846793005ull + 1442695040888963407ull;
	return (unsigned)(rng >> 33);
}

static int n_damaged;

/* The same page with bytes changed, `times` times: a result within its bounds */
static void damaged(const char *name, const char *page, size_t page_n, int times, char *got)
{
	for (int k = 0; k < times && !failures; k++) {
		static const char bits[] = "<>&;\"'=/ \n.#!-\0";
		size_t cut = k % 5 ? page_n : rnd() % (page_n + 1);
		char *copy = malloc(cut ? cut : 1);
		int hits = (int)(rnd() % 5);
		bk_doc *m;

		memcpy(copy, page, cut);
		while (cut && hits--)
			copy[rnd() % cut] = rnd() % 3 ? bits[rnd() % (sizeof(bits) - 1)] : (char)rnd();
		m = bk_doc_read(copy, cut, k % 2 ? "" : "a/b/", k % 3 ? sheet : NULL, NULL);
		n_damaged++;
		if (!m || !sound(m)) {
			fprintf(stderr, "check-doc: FAIL %s: a damaged copy (%d) gave a result out of its bounds\n", name, k);
			if (m) {
				dump(m, got, GOT_ROOM);
				fprintf(stderr, "--- the copy\n%.*s\n--- gave\n%s", (int)cut, copy, got);
			}
			failures++;
		}
		bk_doc_free(m);
		free(copy);
	}
}

/* ---- Broken HTML, as old books have it ---- */

static const struct { const char *name, *page, *want; } broken[] = {
	/* A head with no </head> ends where a browser ends it */
	{ "a head that <body> ends", "<html><head><title>T</title><body><p>Hi</p></body></html>", "T |Hi|\n" },
	{ "a head that a paragraph ends", "<html><head><title>T</title><p>Hi</p>", "T |Hi|\n" },
	{ "a head that a bold word ends", "<html><head><title>T</title><b>Hi</b>", "T |Hi| [0+2 b]\n" },
	{ "a head that a picture ends", "<html><head><title>T</title><img src=\"a.png\"><p>Hi</p>", "P src=OEBPS/text/a.png ||\nT |Hi|\n" },
	{ "a head with a tag that never closes", "<html><head><title>T</title><basefont size=3><h1>Hi</h1>", "T h1 |Hi| [0+2 b]\n" },
	{ "a title that <body> ends", "<html><head><title>T<body><p>Hi</p>", "T |Hi|\n" },
	{ "a title with tags in it", "<html><head><title>A <i>fine</i> <p>book</p></title><meta name=\"a\"><style>p { text-align: center }</style></head><body><p>Hi</p>",
	  "T align=center |Hi|\n" },
	/* A hidden tag that closes itself hides nothing after it. Its id is no
	 * place, as no hidden tag's is. */
	{ "a hidden page mark that closes itself",
	  "<head><style>.pagebreak{display:none}</style></head><body><p>One.</p><div class=\"pagebreak\" id=\"p12\"/><p>Two.</p>",
	  "T |One.|\nT |Two.|\n" },
	{ "a hidden paragraph that closes itself", "<body><p>One.</p><p hidden=\"\" />Two. <i>Three.</i><p>Four.</p>",
	  "T |One.|\nT |Two. Three.| [5+6 i]\nT |Four.|\n" },
	/* An <a> ends the one before it, and the paragraph goes on */
	{ "a link that the next <a> ends", "<body><p><a href=\"#n\">one <a name=\"x\">two</p>", "T |one two| [0+4 >0]\n#x 0 4\n>0 #n\n" },
	{ "a link around a paragraph that the next <a> ends", "<body><a href=\"#n\"><p>one <a name=\"x\">two</p><p>three</p>",
	  "T |one two| [0+4 >0]\nT |three|\n#x 0 4\n>0 #n\n" },
	{ "a bold word inside a link that the next <a> ends", "<body><p><a href=\"#n\">one <b>two <a name=\"x\">three</a> four</b> five</p>",
	  "T |one two three four five| [0+4 >0] [4+4 b>0] [8+10 b]\n#x 0 8\n>0 #n\n" },
	{ "a place that closes itself inside a link", "<body><p><a href=\"#n\">one <a id=\"x\"/>two</a></p>", "T |one two| [0+7 >0]\n#x 0 4\n>0 #n\n" },
	/* Only one letter, before any other text of its paragraph, is a first letter */
	{ "a picture named with a short word", "<body><p><img src=\"map.png\" alt=\"Map\"/></p>", "P src=OEBPS/text/map.png |Map|\n" },
	{ "a picture named with a number", "<body><p><img src=\"1.png\" alt=\"1\"/></p><p>Text.</p>", "P src=OEBPS/text/1.png |1|\nT |Text.|\n" },
	{ "a picture named with a Chinese character", "<body><p><img src=\"m.png\" alt=\"\xE5\x9B\xBE\"/></p>", "P src=OEBPS/text/m.png |\xE5\x9B\xBE|\n" },
	{ "a picture inside a line, named with a letter", "<body><p>Let <img src=\"x.png\" alt=\"x\"/> be.</p>",
	  "T |Let|\nP src=OEBPS/text/x.png |x|\nT |be.|\n" },
	{ "a first letter", "<body><p><img src=\"t.png\" alt=\"T\"/>HE next.</p>", "T |THE next.|\n" },
	{ "a first letter with an accent", "<body><p><img src=\"e.png\" alt=\"\xC3\x89\"/>TAIT une fois.</p>", "T |\xC3\x89TAIT une fois.|\n" },
};

#define EXPECT(what, ok) do { \
	if (!(ok)) { \
		fprintf(stderr, "check-doc: FAIL %s: %s\n", what, #ok); \
		failures++; \
	} \
} while (0)

/* Whether block `i` is the text `want` */
static int says(const bk_doc *d, int i, const char *want)
{
	return i < d->n_blocks && d->blocks[i].kind == BK_BLOCK_TEXT && strcmp(d->blocks[i].text, want) == 0;
}

/* Whether the place `id` is at the start of block `block` */
static int place(const bk_doc *d, const char *id, int block)
{
	const bk_anchor *a = bk_doc_anchor(d, id);

	return a && a->block == block && a->at == 0;
}

/* The room of the page the long cases are written into */
#define PAGE_ROOM (1 << 16)

/* `text` after what `page` holds, `times` times */
static size_t more(char *page, size_t n, const char *text, int times)
{
	while (times--)
		n += (size_t)snprintf(page + n, PAGE_ROOM - n, "%s", text);
	return n;
}

/* Tags that nobody closes, more of them than are kept: no text is lost */
static void deep(char *page, char *got)
{
	char want[64], id[16];
	size_t n;
	bk_doc *d;
	int right = 0, places = 0;

	/* Old books mark each page with an <a> they never close */
	n = more(page, 0, "<body>", 1);
	for (int i = 1; i <= 100; i++)
		n += (size_t)snprintf(page + n, PAGE_ROOM - n, "<a name=\"%d\"><p>Words %d.</p>", i, i);
	d = bk_doc_read(page, n, "", NULL, NULL);
	EXPECT("a hundred open <a>", d && sound(d) && d->n_blocks == 100);
	for (int i = 1; d && i <= 100; i++) {
		snprintf(want, sizeof(want), "Words %d.", i);
		snprintf(id, sizeof(id), "%d", i);
		right += says(d, i - 1, want);
		places += place(d, id, i - 1);
	}
	EXPECT("a hundred open <a>", right == 100);
	EXPECT("a hundred open <a>", places == 100);
	bk_doc_free(d);

	/* A paragraph stays one block with tags of its own inside it, and what is
	 * hidden stays hidden */
	n = more(page, 0, "<body>", 1);
	for (int i = 1; i <= 300; i++)
		n += (size_t)snprintf(page + n, PAGE_ROOM - n, "<p id=\"p%d\">Words %d, <font>so <i>far</i></font> on.</p><font><b>", i, i);
	n = more(page, n, "<script>no</script><p hidden>no</p><p>End.</p>", 1);
	d = bk_doc_read(page, n, "", NULL, NULL);
	EXPECT("300 open <font><b>", d && sound(d) && d->n_blocks == 301);
	right = places = 0;
	for (int i = 1; d && i <= 300; i++) {
		snprintf(want, sizeof(want), "Words %d, so far on.", i);
		snprintf(id, sizeof(id), "p%d", i);
		right += says(d, i - 1, want);
		places += place(d, id, i - 1);
	}
	EXPECT("300 open <font><b>", right == 300);
	EXPECT("300 open <font><b>", places == 300);
	EXPECT("300 open <font><b>", d && says(d, 300, "End.") && d->blocks[300].runs[0].marks == BK_RUN_BOLD);
	bk_doc_free(d);
	damaged("300 open <font><b>", page, n, 200, got);

	/* The hidden part ends with its own close, whatever is open in it */
	n = more(page, 0, "<body><div hidden>no", 1);
	n = more(page, n, "<font>", 200);
	n = more(page, n, "no</div><p>After.</p>", 1);
	d = bk_doc_read(page, n, "", NULL, NULL);
	EXPECT("200 open <font> in a hidden part", d && sound(d) && d->n_blocks == 1 && says(d, 0, "After."));
	bk_doc_free(d);

	/* Nothing but blocks, each closed */
	n = more(page, 0, "<body>", 1);
	n = more(page, n, "<div>", 200);
	n = more(page, n, "Deep.", 1);
	n = more(page, n, "</div>", 200);
	n = more(page, n, "<p>After.</p>", 1);
	d = bk_doc_read(page, n, "", NULL, NULL);
	EXPECT("200 <div>", d && sound(d) && d->n_blocks == 2 && says(d, 0, "Deep.") && says(d, 1, "After."));
	bk_doc_free(d);
}

typedef struct {
	int calls;
	size_t size;                /* how long each sheet is */
} sheets;

/* Sheet "s3.css" centers the class "s3", and is as long as it is asked to be */
static char *sheet_counted(void *ctx, const char *path, size_t *n)
{
	sheets *s = ctx;
	char *text = malloc(s->size + 1);
	int w;

	s->calls++;
	memset(text, ' ', s->size);
	text[s->size] = 0;
	w = snprintf(text, s->size + 1, ".s%d { text-align: center }", atoi(path + 1));
	text[w] = ' ';
	*n = s->size;
	return text;
}

/* A page that links sheets without end: so many are read and no more */
static void many_sheets(char *page)
{
	sheets s = { 0, 100 };
	size_t n = 0;
	bk_doc *d;

	for (int i = 1; i <= 100; i++)
		n += (size_t)snprintf(page + n, PAGE_ROOM - n, "<link rel=\"stylesheet\" href=\"s%d.css\"/>", i);
	n = more(page, n, "<body><p class=\"s2\">a</p><p class=\"s3\">b</p><p class=\"s32\">c</p><p class=\"s33\">d</p>", 1);
	d = bk_doc_read(page, n, "", sheet_counted, &s);
	EXPECT("100 sheets", s.calls == 32);
	EXPECT("100 sheets", d && d->n_blocks == 4 && (d->blocks[2].said & BK_SET_ALIGN) && !(d->blocks[3].said & BK_SET_ALIGN));
	bk_doc_free(d);

	/* Two of 1 MB are all the bytes a page may have */
	s.size = 1u << 20;
	d = bk_doc_read(page, n, "", sheet_counted, &s);
	EXPECT("sheets of 1 MB", d && d->n_blocks == 4 && (d->blocks[0].said & BK_SET_ALIGN) && !(d->blocks[1].said & BK_SET_ALIGN));
	bk_doc_free(d);
}

int main(int argc, char **argv)
{
	int print = argc == 3 && strcmp(argv[2], "--print") == 0, n_cases = 0;
	char *all, *at, *got = malloc(GOT_ROOM);
	FILE *f;
	long len;

	if (argc < 2 || !(f = fopen(argv[1], "rb"))) {
		fprintf(stderr, "usage: doc-check CASES_FILE [--print]\n");
		return 2;
	}
	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);
	all = malloc((size_t)len + 1);
	if (fread(all, 1, (size_t)len, f) != (size_t)len)
		return 2;
	all[len] = 0;
	fclose(f);
	/* "=== name\n", the page, "---\n", what it must give, then the next */
	for (at = strstr(all, "=== "); at;) {
		char *name = at + 4, *page = strchr(name, '\n'), *want = page ? strstr(page, "\n---\n") : NULL;
		char *next = want ? strstr(want, "\n=== ") : NULL;
		size_t page_n, want_n;
		bk_doc *d;

		if (!page || !want)
			break;
		*page++ = 0;
		page_n = (size_t)(want - page);
		want += 5;
		want_n = next ? (size_t)(next + 1 - want) : strlen(want);
		d = bk_doc_read(page, page_n, "OEBPS/text/", sheet, NULL);
		n_cases++;
		if (!d) {
			fprintf(stderr, "check-doc: FAIL %s: no result\n", name);
			failures++;
		} else {
			dump(d, got, GOT_ROOM);
			if (print) {
				printf("=== %s\n%.*s\n---\n%s", name, (int)page_n, page, got);
			} else if (!sound(d) || strlen(got) != want_n || memcmp(got, want, want_n) != 0) {
				fprintf(stderr, "check-doc: FAIL %s\n--- wanted\n%.*s--- got\n%s", name, (int)want_n, want, got);
				failures++;
			}
			if (!print)
				damaged(name, page, page_n, 1000, got);
		}
		bk_doc_free(d);
		at = next ? next + 1 : NULL;
	}
	free(all);
	if (print) {
		free(got);
		return 0;
	}
	if (!n_cases) {
		fprintf(stderr, "check-doc: FAIL no case in %s\n", argv[1]);
		failures++;
	}
	for (size_t i = 0; i < sizeof(broken) / sizeof(broken[0]); i++) {
		bk_doc *d = bk_doc_read(broken[i].page, strlen(broken[i].page), "OEBPS/text/", sheet, NULL);

		n_cases++;
		got[0] = 0;
		if (d)
			dump(d, got, GOT_ROOM);
		if (!d || !sound(d) || strcmp(got, broken[i].want) != 0) {
			fprintf(stderr, "check-doc: FAIL %s\n--- wanted\n%s--- got\n%s", broken[i].name, broken[i].want, got);
			failures++;
		}
		bk_doc_free(d);
		damaged(broken[i].name, broken[i].page, strlen(broken[i].page), 1000, got);
	}
	{
		char *page = malloc(PAGE_ROOM);

		deep(page, got);
		many_sheets(page);
		n_cases += 6;
		free(page);
	}
	free(got);
	if (failures) {
		fprintf(stderr, "check-doc: %d failed of %d\n", failures, n_cases);
		return 1;
	}
	printf("check-doc: PASS (%d pages, %d damaged copies)\n", n_cases, n_damaged);
	return 0;
}

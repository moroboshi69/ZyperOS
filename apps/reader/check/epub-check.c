/* SPDX-License-Identifier: MIT */
/* check-epub: books made for it (epub-fixtures.py) opened by the reader:
 * EPUB 2 with an NCX, EPUB 3 with a navigation file, one a careless tool
 * wrote, each against what the reader must say of it; a locked book and
 * broken ones refused with their reason; paths worked out; and a package, a
 * navigation file and an NCX with bytes changed at random, which must give
 * a book or none and never crash, under the sanitizers.
 *
 *     epub-check FIXTURES_DIR
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../src/epub.h"

static int failures, paths;
static long mutations;

static void fail(const char *what, const char *detail)
{
	fprintf(stderr, "check-epub: FAIL %s: %s\n", what, detail);
	failures++;
}

static char *slurp(const char *dir, const char *name, size_t *n)
{
	char path[1024];
	FILE *f;
	char *b;
	long len;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	f = fopen(path, "rb");
	if (n)
		*n = 0;
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = malloc((size_t)len + 1);
	if (b && fread(b, 1, (size_t)len, f) != (size_t)len) {
		free(b);
		b = NULL;
	}
	fclose(f);
	if (b) {
		b[len] = 0;
		if (n)
			*n = (size_t)len;
	}
	return b;
}

static const char *err_name(bk_err e)
{
	/* (in bk_err's order: one more reason there is one more name here) */
	static const char *names[] = { "OK", "NO_FILE", "READ", "NOT_A_BOOK", "DAMAGED",
		"TOO_LARGE", "LOCKED", "SCRIPT", "NO_MEMORY" };

	return (size_t)e < sizeof(names) / sizeof(names[0]) ? names[e] : "?";
}

/* What the reader says of a book, as the .want files write it */
static void describe(bk_epub *b, char *out, size_t room)
{
	size_t w = 0;

	w += (size_t)snprintf(out + w, room - w, "title: %s\nauthor: %s\nlanguage: %s\nabout: %s\nright to left: %d\ncover: %s\n",
		b->title, b->author, b->language, b->about, b->right_to_left,
		b->cover >= 0 ? b->items[b->cover].path : "-");
	for (int i = 0; i < b->n_spine && w < room; i++) {
		bk_err why;
		char *text = bk_epub_text(b, i, NULL, &why);
		const char *mark = text ? strstr(text, "MARK[") : NULL, *end = mark ? strchr(mark, ']') : NULL;

		w += (size_t)snprintf(out + w, room - w, "page: %s [%.*s]\n", b->items[b->spine[i]].path,
			end ? (int)(end - mark - 5) : 3, end ? mark + 5 : err_name(why));
		free(text);
	}
	for (int i = 0; i < b->n_toc && w < room; i++)
		w += (size_t)snprintf(out + w, room - w, "contents: %d %s -> %s#%s\n", b->toc[i].depth,
			b->toc[i].title, b->toc[i].path, b->toc[i].part);
}

static void expect_path(const char *dir, const char *href, const char *want, const char *want_part)
{
	char *part, *got = bk_epub_path(dir, href, strlen(href), &part);

	paths++;
	if (!got || strcmp(got, want) != 0 || !part || strcmp(part, want_part) != 0) {
		fprintf(stderr, "check-epub: FAIL path [%s] + [%s]: wanted [%s] # [%s], got [%s] # [%s]\n",
			dir, href, want, want_part, got ? got : "", part ? part : "");
		failures++;
	}
	free(got);
	free(part);
}

static uint64_t rng;
static unsigned rnd(void)
{
	rng = rng * 6364136223846793005ull + 1442695040888963407ull;
	return (unsigned)(rng >> 33);
}

/* A copy of `text` with a few bytes changed, with no 0 after it */
static char *damaged(const char *text, size_t n, size_t *out_n)
{
	static const char bits[] = "<>&;\"'=/![]-?#%. \0\xFF";
	size_t len = rnd() % 6 ? n : rnd() % (n + 1);
	char *copy = malloc(len ? len : 1);
	int hits = (int)(rnd() % 5);

	memcpy(copy, text, len);
	while (len && hits--)
		copy[rnd() % len] = rnd() % 3 ? bits[rnd() % (sizeof(bits) - 1)] : (char)rnd();
	*out_n = len;
	return copy;
}

static void case_mutate(const char *dir, int count, unsigned seed)
{
	size_t n[4];
	char *part[4] = { slurp(dir, "package.txt", &n[0]), slurp(dir, "nav.txt", &n[1]),
	                  slurp(dir, "ncx.txt", &n[2]), slurp(dir, "messy.txt", &n[3]) };

	rng = seed;
	for (int k = 0; k < count && part[0] && part[1] && part[2] && part[3]; k++) {
		size_t pn, vn, xn;
		char *p = damaged(part[k % 4 == 3 ? 3 : 0], n[k % 4 == 3 ? 3 : 0], &pn);
		char *v = damaged(part[1], n[1], &vn), *x = damaged(part[2], n[2], &xn);
		bk_epub *b = bk_epub_from_parts(k % 2 ? "OEBPS/" : "", p, pn, k % 3 ? v : NULL, vn, x, xn);

		if (b) {
			/* Everything it gives is a string, and every index holds */
			size_t sum = strlen(b->title) + strlen(b->author) + strlen(b->language) + strlen(b->about);

			for (int i = 0; i < b->n_items; i++)
				sum += strlen(b->items[i].id) + strlen(b->items[i].path) + strlen(b->items[i].type);
			for (int i = 0; i < b->n_spine; i++)
				if (b->spine[i] < 0 || b->spine[i] >= b->n_items)
					fail("a damaged package", "a place in the order that is no file");
			for (int i = 0; i < b->n_toc; i++)
				sum += strlen(b->toc[i].title) + strlen(b->toc[i].path) + strlen(b->toc[i].part);
			if (b->cover >= b->n_items || b->nav >= b->n_items || b->ncx >= b->n_items || sum > (64u << 20))
				fail("a damaged package", "an index past its list");
		}
		bk_epub_close(b);
		free(p);
		free(v);
		free(x);
		mutations++;
	}
	if (!part[0] || !part[1] || !part[2] || !part[3])
		fail("mutate", "no texts to change");
	for (int i = 0; i < 4; i++)
		free(part[i]);
}

/* The most files and places in the order that the reader takes of a package */
#define LIMIT 20000

/* A package of LIMIT files and as many places, the last file first, or with
 * `same` every place the first file. NULL with no memory. */
static bk_epub *full_package(int same, double *seconds)
{
	size_t room = (size_t)LIMIT * 120 + 200, w = 0;
	char *text = malloc(room);
	bk_epub *b;
	clock_t from;

	if (!text)
		return NULL;
	w += (size_t)snprintf(text + w, room - w, "<package><manifest>");
	for (int i = 0; i < LIMIT; i++)
		w += (size_t)snprintf(text + w, room - w, "<item id=\"i%05d\" href=\"%05d.html\" media-type=\"text/html\"/>", i, i);
	w += (size_t)snprintf(text + w, room - w, "</manifest><spine>");
	for (int i = 0; i < LIMIT; i++)
		w += (size_t)snprintf(text + w, room - w, "<itemref idref=\"i%05d\"/>", same ? 0 : LIMIT - 1 - i);
	w += (size_t)snprintf(text + w, room - w, "</spine></package>");
	from = clock();
	b = bk_epub_from_parts("", text, w, NULL, 0, NULL, 0);
	*seconds = (double)(clock() - from) / CLOCKS_PER_SEC;
	free(text);
	return b;
}

/* The order of a package at the limits, and the work it takes: finding the
 * files must be a small part of reading the package, wherever in the list
 * they are. The two packages differ in nothing but that, and the time is
 * the processor's, so a busy computer does not change which is longer. */
static void case_limits(void)
{
	double first = 0, reversed = 0;
	bk_epub *a = full_package(1, &first), *b = full_package(0, &reversed);

	if (!a || !b || a->n_spine != LIMIT || b->n_items != LIMIT || b->n_spine != LIMIT) {
		fail("a package at the limits", "not all its files and places");
	} else {
		if (b->spine[0] != LIMIT - 1 || b->spine[LIMIT - 1] != 0
		    || strcmp(b->items[b->spine[0]].path, "19999.html") != 0
		    || strcmp(b->items[b->spine[LIMIT - 1]].path, "00000.html") != 0)
			fail("a package at the limits", "not in its order");
		for (int i = 0; i < LIMIT; i++)
			if (a->spine[i] != 0 || b->spine[i] != LIMIT - 1 - i) {
				fail("a package at the limits", "a place that is another file");
				break;
			}
		if (reversed > first * 5 + 0.05)
			fail("a package at the limits", "its order takes far longer than its list");
	}
	bk_epub_close(a);
	bk_epub_close(b);
}

/* Two files with one id: the first in the list is the one it names, in the
 * order, as the contents and as the cover. No id names no file. */
static void case_same_id(void)
{
	static const char text[] =
		"<package><metadata><meta name=\"cover\" content=\"pic\"/></metadata><manifest>"
		"<item href=\"none.html\" media-type=\"text/html\"/>"
		"<item id=\"z\" href=\"1.html\" media-type=\"text/html\"/>"
		"<item id=\"a\" href=\"2.html\" media-type=\"text/html\"/>"
		"<item id=\"z\" href=\"3.html\" media-type=\"text/html\"/>"
		"<item id=\"a\" href=\"4.html\" media-type=\"text/html\"/>"
		"<item id=\"a\" href=\"5.html\" media-type=\"text/html\"/>"
		"<item id=\"pic\" href=\"6.png\" media-type=\"image/png\"/>"
		"<item id=\"pic\" href=\"7.png\" media-type=\"image/png\"/>"
		"<item id=\"toc\" href=\"8.ncx\" media-type=\"text/xml\"/>"
		"<item id=\"toc\" href=\"9.ncx\" media-type=\"text/xml\"/>"
		"</manifest><spine toc=\"toc\"><itemref idref=\"a\"/><itemref/><itemref idref=\"\"/>"
		"<itemref idref=\"gone\"/><itemref idref=\"z\"/><itemref idref=\"a\"/></spine></package>";
	bk_epub *b = bk_epub_from_parts("", text, sizeof(text) - 1, NULL, 0, NULL, 0);

	if (!b || b->n_items != 10 || b->n_spine != 3 || b->spine[0] != 2 || b->spine[1] != 1 || b->spine[2] != 2)
		fail("two files with one id", "not the first of them in the order");
	else if (b->cover != 6 || b->ncx != 8)
		fail("two files with one id", "not the first of them as the cover or the contents");
	bk_epub_close(b);
}

int main(int argc, char **argv)
{
	char line[512], path[1024];
	char *cases, *at;
	int n_cases = 0;

	if (argc != 2) {
		fprintf(stderr, "usage: epub-check FIXTURES_DIR\n");
		return 2;
	}
	cases = slurp(argv[1], "cases.txt", NULL);
	if (!cases) {
		fprintf(stderr, "check-epub: no cases.txt in %s\n", argv[1]);
		return 2;
	}
	expect_path("OEBPS/", "text/chapter%201.xhtml#p2", "OEBPS/text/chapter 1.xhtml", "p2");
	expect_path("OEBPS/text/", "../images/a.jpg", "OEBPS/images/a.jpg", "");
	expect_path("OEBPS/", "../../../etc/passwd", "etc/passwd", "");
	expect_path("a/b/", "./c/./d/../e.html#", "a/b/c/e.html", "");
	expect_path("a/", "/top.html", "top.html", "");
	expect_path("", "x&amp;y%2Fz%00%zz.html#a%20b", "x&y/z%00%zz.html", "a%20b");
	expect_path("a/", "b\\c.html", "a/b/c.html", "");
	expect_path("a/", "", "a/", "");
	expect_path("a/", "..", "", "");
	/* The "#" of an entity is not the one a part comes after, and a
	 * part's entities are read once */
	expect_path("a/", "caf&#233;.xhtml", "a/caf\xC3\xA9.xhtml", "");
	expect_path("a/", "Don&#39;t.xhtml#a&#xE9;", "a/Don't.xhtml", "a\xC3\xA9");
	expect_path("a/", "caf&#xE9;.xhtml#part", "a/caf\xC3\xA9.xhtml", "part");
	expect_path("", "x.html#a&amp;lt;b", "x.html", "a&lt;b");
	expect_path("", "x.html#  a &#32; b ", "x.html", "a b");
	case_limits();
	case_same_id();
	/* A tag left open inside itself: the text right after it, and an end */
	{
		static const char *open_twice[] = {
			"<package><metadata><title><title>", "<metadata><title><title>A<title>B",
			"<metadata><creator><creator><creator></metadata><manifest><item id=a href=a.html media-type=text/html>",
		};
		static const char nav[] = "<nav><ol><li><a href=x><a href=y>Two<a href=z>", ncx[] = "<navMap><navPoint><navLabel><text><text>T<text><content src=a>";

		for (size_t i = 0; i < sizeof(open_twice) / sizeof(open_twice[0]); i++) {
			bk_epub *b = bk_epub_from_parts("", open_twice[i], strlen(open_twice[i]), nav, sizeof(nav) - 1, ncx, sizeof(ncx) - 1);

			if (!b || (i == 1 && strcmp(b->title, "A") != 0) || (i == 2 && b->n_spine != 1))
				fail(open_twice[i], "a tag open inside itself was not read to an end");
			bk_epub_close(b);
		}
	}
	for (at = cases; *at;) {
		char kind[32] = "", a[256] = "", b[256] = "";
		size_t len = strcspn(at, "\n");
		bk_err why = BK_OK;
		bk_epub *book;

		snprintf(line, sizeof(line), "%.*s", (int)len, at);
		at += len + (at[len] ? 1 : 0);
		if (sscanf(line, "%31s %255s %255s", kind, a, b) < 2)
			continue;
		n_cases++;
		if (strcmp(kind, "mutate") == 0) {
			case_mutate(argv[1], atoi(a), (unsigned)atoi(b));
			continue;
		}
		snprintf(path, sizeof(path), "%s/%s", argv[1], a);
		book = bk_epub_open(path, &why);
		if (strcmp(kind, "fail") == 0) {
			if (book)
				fail(a, "it opened");
			else if (strcmp(err_name(why), b) != 0)
				fail(a, err_name(why));
		} else if (!book) {
			fail(a, bk_err_text(why));
		} else if (strcmp(kind, "open") == 0) {
			char got[8192], name[300];
			char *want;

			describe(book, got, sizeof(got));
			snprintf(name, sizeof(name), "%s.want", a);
			want = slurp(argv[1], name, NULL);
			if (!want || strcmp(got, want) != 0) {
				fprintf(stderr, "check-epub: FAIL %s\n--- wanted\n%s--- got\n%s", a, want ? want : "(no file)\n", got);
				failures++;
			}
			free(want);
		} else if (book->n_spine != 2) {
			fail(a, "not its two pages");
		}
		bk_epub_close(book);
	}
	free(cases);
	if (failures) {
		fprintf(stderr, "check-epub: %d failed\n", failures);
		return 1;
	}
	printf("check-epub: PASS (%d cases, %d paths, %ld damaged packages)\n", n_cases + 2, paths, mutations);
	return 0;
}

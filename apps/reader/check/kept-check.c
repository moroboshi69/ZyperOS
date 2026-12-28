/* SPDX-License-Identifier: MIT */
/* check-kept: what the shelf knows of its books between starts
 * (src/kept.c), under the sanitizers, in a folder made for this run: a list
 * written and read back the same; which books are left out of it (a path
 * with a tab, one the shelf did not find, one that is known in this run
 * alone); every damage a file can have, which throws the whole list away; a
 * few thousand lists with bytes changed at random, each taken whole or not
 * at all; and the covers' files, their names, and the ones no book has. */
#include <dirent.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/err.h"
#include "../src/kept.h"

static int failures;
#define EXPECT(what) do { if (!(what)) { fprintf(stderr, "check-kept: FAIL %s (line %d)\n", #what, __LINE__); failures++; } } while (0)

static char folder[64], file[128], second[128], covers[128];

static void put_bytes(const char *to, const void *bytes, size_t n)
{
	FILE *f = fopen(to, "wb");

	EXPECT(f && fwrite(bytes, 1, n, f) == n);
	if (f)
		fclose(f);
}

/* A file's bytes, a 0 after them; the caller frees them. NULL for no file. */
static char *bytes_of(const char *from, size_t *n)
{
	FILE *f = fopen(from, "rb");
	char *out = malloc(KEPT_MOST + 2);

	*n = 0;
	if (f && out) {
		*n = fread(out, 1, KEPT_MOST + 1, f);
		out[*n] = 0;
	}
	if (f) {
		fclose(f);
		return out;
	}
	free(out);
	return NULL;
}

static bool there(const char *name)
{
	return access(name, F_OK) == 0;
}

static int files_in(const char *dir)
{
	struct dirent *e;
	DIR *d = opendir(dir);
	int n = 0;

	while (d && (e = readdir(d)) != NULL)
		n += e->d_name[0] != '.';
	if (d)
		closedir(d);
	return n;
}

/* Whether these bytes are read as a list. One that is not leaves nothing. */
static bool taken(const void *bytes, size_t n)
{
	kept_list list;
	bool ok;

	put_bytes(second, bytes, n);
	ok = kept_read(second, &list);
	if (!ok)
		EXPECT(list.n == 0 && list.books == NULL);
	kept_free(&list);
	return ok;
}

static bool text_taken(const char *text)
{
	return taken(text, strlen(text));
}

/* A list of `n` books with names of 1000 letters, as text from malloc */
static char *long_list(int n, size_t *size)
{
	char *out = malloc((size_t)n * 1100 + 100), name[1001];
	size_t at = 0;

	memset(name, 'x', 1000);
	name[1000] = 0;
	if (!out)
		return NULL;
	at += (size_t)snprintf(out, 100, "books-shelf 1\nby 0\n");
	for (int i = 0; i < n; i++)
		at += (size_t)snprintf(out + at, 1100, "10\t20\t0\t0\t%08d.epub\t%s\tA\n", i, name);
	at += (size_t)snprintf(out + at, 100, "end %d\n", n);
	*size = at;
	return out;
}

/* The version of Books that wrote a list. A book that one version could not
 * open is asked again by the next: its line leaves a list by another
 * version, and the books that opened stay. */
static void versions(const char *dir)
{
	char at[1100];
	kept_list list, back;
	kept_book *b;

	snprintf(at, sizeof(at), "%s/by", dir);
	memset(&list, 0, sizeof(list));
	EXPECT(kept_put(&list, "good.epub", 10, 20, "Good", "A", 0, KEPT_COVER) != NULL);
	EXPECT(kept_put(&list, "bad.epub", 11, 21, "bad.epub", "", (int)BK_DAMAGED, KEPT_NO_COVER) != NULL);
	/* A list no version named is this version's from now on, and has no book to lose by that */
	EXPECT(kept_by(&list, "1.0.0") && list.n == 2 && strcmp(list.by, "1.0.0") == 0);
	EXPECT(kept_write(at, &list) && kept_read(at, &back) && back.n == 2 && strcmp(back.by, "1.0.0") == 0);
	/* The same version again: nothing changes, and the mark is kept */
	EXPECT(!kept_by(&back, "1.0.0") && back.n == 2 && (b = kept_find(&back, "bad.epub")) != NULL && b->bad == (int)BK_DAMAGED);
	/* Another version: the book that did not open leaves the list, the other stays */
	EXPECT(kept_by(&back, "1.0.1") && back.n == 1 && !kept_find(&back, "bad.epub") && kept_find(&back, "good.epub") && strcmp(back.by, "1.0.1") == 0);
	kept_free(&back);
	/* A version with letters a list cannot hold, an empty one, one too long: each is a word a list can hold */
	EXPECT(kept_by(&list, "2.0 beta/3") && strcmp(list.by, "2.0-beta-3") == 0);
	EXPECT(kept_by(&list, "") && strcmp(list.by, "0") == 0);
	EXPECT(kept_by(&list, "1234567890123456789012345678901234567890") && strlen(list.by) == KEPT_BY - 1);
	for (int i = 0; i < list.n; i++)
		list.books[i].here = true;
	EXPECT(kept_write(at, &list) && kept_read(at, &back) && strcmp(back.by, list.by) == 0);
	kept_free(&back);
	kept_free(&list);
	remove(at);
}

int main(void)
{
	kept_list list = { 0 }, back;
	kept_book *b;
	char *good, name[KEPT_NAME], other[KEPT_NAME], path[256];
	size_t good_n, n;
	uint64_t rng = 17;
	int whole = 0;

	snprintf(folder, sizeof(folder), "/tmp/books-kept-XXXXXX");
	if (!mkdtemp(folder)) {
		fprintf(stderr, "check-kept: no folder to work in\n");
		return 1;
	}
	snprintf(file, sizeof(file), "%s/shelf", folder);
	snprintf(second, sizeof(second), "%s/second", folder);
	snprintf(covers, sizeof(covers), "%s/covers", folder);

	/* ---- Written and read back ---- */
	EXPECT(!kept_read(file, &back) && back.n == 0);
	EXPECT(kept_put(&list, "b/zz.fb2", 900000, 1700000000, "Zz", "", 0, KEPT_COVER_IN_BOOK));
	EXPECT(kept_put(&list, "/media/My Books/a.epub", 1, -5, "\xE5\x90\xBE\xE8\xBC\xA9", "Natsume", 0, KEPT_COVER));
	EXPECT(kept_put(&list, "broken.epub", 12, 34, "broken.epub", "", BK_DAMAGED, KEPT_NO_COVER));
	EXPECT(kept_put(&list, "large.epub", 5000000000ll, 34, "end 3", "By One", 0, KEPT_NO_COVER));
	EXPECT(kept_put(&list, " space.txt", 0, 0, "", "", 0, KEPT_NO_COVER));
	EXPECT(list.n == 5 && kept_write(file, &list));
	EXPECT(kept_read(file, &back) && back.n == 5);
	for (int i = 0; i < list.n; i++) {
		const kept_book *k = &list.books[i];

		b = kept_find(&back, k->path);
		EXPECT(b && !b->here && !b->loose && b->size == k->size && b->time == k->time && b->bad == k->bad && b->cover == k->cover);
		EXPECT(b && strcmp(b->title, k->title) == 0 && strcmp(b->author, k->author) == 0);
	}
	EXPECT(!kept_find(&back, "no such book") && !kept_find(&back, ""));
	/* What was read and found again is written as the same bytes, and nothing of the writing is left beside it */
	for (int i = 0; i < back.n; i++)
		back.books[i].here = true;
	EXPECT(kept_write(second, &back));
	kept_free(&back);
	good = bytes_of(file, &good_n);
	{
		char *again = bytes_of(second, &n);

		EXPECT(good && again && n == good_n && memcmp(good, again, n) == 0);
		free(again);
	}
	snprintf(path, sizeof(path), "%s.part", file);
	EXPECT(!there(path));
	if (!good)
		return 1;

	/* A book that changed takes the place of what was known of it, and one that is gone is gone */
	b = kept_put(&list, "b/zz.fb2", 900001, 1700000001, "Zz Two", "Two", 0, KEPT_NO_COVER);
	EXPECT(b && list.n == 5 && kept_find(&list, "b/zz.fb2") == b && b->size == 900001 && strcmp(b->title, "Zz Two") == 0);
	kept_drop(&list, "b/zz.fb2");
	kept_drop(&list, "no such book");
	EXPECT(list.n == 4 && !kept_find(&list, "b/zz.fb2") && kept_find(&list, "large.epub") && kept_find(&list, " space.txt"));
	kept_free(&list);

	/* ---- What is left out, and what is written in another way ---- */
	EXPECT(kept_put(&list, "a\tb.epub", 1, 1, "Tab", "", 0, 0) && kept_put(&list, "a\nb.epub", 1, 1, "Line", "", 0, 0));
	EXPECT(kept_put(&list, "names.epub", 1, 1, "One\tTwo\nThree\rFour", "By\tOne", 0, 0));
	EXPECT((b = kept_put(&list, "gone.epub", 1, 1, "Gone", "", 0, 0)) != NULL);
	if (b)
		b->here = false;
	EXPECT((b = kept_put(&list, "loose.epub", 1, 1, "Loose", "", 0, 0)) != NULL);
	if (b)
		b->loose = true;
	{
		static char longest[KEPT_LINE_MOST + 1];

		memset(longest, 'n', sizeof(longest) - 1);
		EXPECT(kept_put(&list, "long.epub", 1, 1, longest, "", 0, 0));
	}
	/* (each is known in this run, whatever is written of it) */
	EXPECT(list.n == 6 && kept_find(&list, "a\tb.epub") && kept_find(&list, "loose.epub"));
	EXPECT(kept_write(second, &list) && kept_read(second, &back) && back.n == 1);
	b = kept_find(&back, "names.epub");
	EXPECT(b && strcmp(b->title, "One Two Three Four") == 0 && strcmp(b->author, "By One") == 0);
	kept_free(&back);
	kept_free(&list);
	/* A list of no books is a list */
	EXPECT(kept_write(second, &list) && kept_read(second, &back) && back.n == 0);
	kept_free(&back);

	/* ---- Damage: the whole list is thrown away ---- */
	/* A file cut at every length but its own */
	for (size_t cut = 0; cut < good_n; cut++)
		EXPECT(!taken(good, cut));
	EXPECT(taken(good, good_n));
#define TOP "books-shelf 1\nby 1.0.0\n"
#define A_BOOK "10\t20\t0\t1\ta.epub\tA\tBy A\n"
#define B_BOOK "10\t20\t0\t1\tb.epub\tB\tBy B\n"
	EXPECT(text_taken(TOP A_BOOK B_BOOK "end 2\n"));
	/* Its first line */
	EXPECT(!text_taken("books-shelf 2\nby 1.0.0\n" A_BOOK B_BOOK "end 2\n") && !text_taken("Books-shelf 1\nby 1.0.0\n" A_BOOK B_BOOK "end 2\n"));
	/* The version that wrote it: none, an empty one, one with a letter that is none of a version's, one too long */
	EXPECT(!text_taken("books-shelf 1\n" A_BOOK B_BOOK "end 2\n") && !text_taken("books-shelf 1\nby \n" A_BOOK B_BOOK "end 2\n"));
	EXPECT(!text_taken("books-shelf 1\nby 1.0 0\n" A_BOOK B_BOOK "end 2\n") && !text_taken("books-shelf 1\nBy 1.0.0\n" A_BOOK B_BOOK "end 2\n"));
	EXPECT(!text_taken("books-shelf 1\nby 1.0.0/x\n" A_BOOK B_BOOK "end 2\n") && !text_taken("books-shelf 1\nby 1.0.0\tx\n" A_BOOK B_BOOK "end 2\n"));
	EXPECT(text_taken("books-shelf 1\nby 1234567890123456789012345678901\n" A_BOOK B_BOOK "end 2\n")
	       && !text_taken("books-shelf 1\nby 12345678901234567890123456789012\n" A_BOOK B_BOOK "end 2\n"));
	EXPECT(!text_taken(A_BOOK B_BOOK "end 2\n") && !text_taken("\n" TOP A_BOOK B_BOOK "end 2\n"));
	/* Its last: none, another number, no number, something after it */
	EXPECT(!text_taken(TOP A_BOOK B_BOOK) && !text_taken(TOP A_BOOK B_BOOK "end 2"));
	EXPECT(!text_taken(TOP A_BOOK B_BOOK "end 1\n") && !text_taken(TOP A_BOOK B_BOOK "end 3\n") && !text_taken(TOP A_BOOK "end 2\n"));
	EXPECT(!text_taken(TOP A_BOOK B_BOOK "end \n") && !text_taken(TOP A_BOOK B_BOOK "end two\n") && !text_taken(TOP A_BOOK B_BOOK "end 99999999999999999999\n"));
	EXPECT(!text_taken(TOP A_BOOK B_BOOK "end 2\n\n") && !text_taken(TOP A_BOOK B_BOOK "end 2\nend 2\n") && !text_taken(TOP A_BOOK "end 1\n" B_BOOK "end 2\n"));
	/* A field too few or too many, an empty path, an empty line */
	EXPECT(!text_taken(TOP "10\t20\t0\t1\ta.epub\tA\nend 1\n") && !text_taken(TOP "10\t20\t0\ta.epub\tA\tBy A\nend 1\n"));
	EXPECT(!text_taken(TOP "10\t20\t0\t1\ta.epub\tA\tBy A\tmore\nend 1\n") && !text_taken(TOP "10\t20\t0\t1\t\tA\tBy A\nend 1\n"));
	EXPECT(!text_taken(TOP "\nend 0\n") && !text_taken(TOP "\nend 1\n"));
	/* A number that is not one, or is past its bounds */
	EXPECT(!text_taken(TOP "x\t20\t0\t1\ta.epub\tA\tBy A\nend 1\n") && !text_taken(TOP "\t20\t0\t1\ta.epub\tA\tBy A\nend 1\n"));
	EXPECT(!text_taken(TOP "10\t2x\t0\t1\ta.epub\tA\tBy A\nend 1\n") && !text_taken(TOP "-1\t20\t0\t1\ta.epub\tA\tBy A\nend 1\n"));
	EXPECT(!text_taken(TOP "10\t-\t0\t1\ta.epub\tA\tBy A\nend 1\n") && !text_taken(TOP " 10\t20\t0\t1\ta.epub\tA\tBy A\nend 1\n"));
	EXPECT(!text_taken(TOP "9223372036854775808\t20\t0\t1\ta.epub\tA\tBy A\nend 1\n") && text_taken(TOP "9223372036854775807\t20\t0\t1\ta.epub\tA\tBy A\nend 1\n"));
	EXPECT(!text_taken(TOP "10\t20\t99\t1\ta.epub\tA\tBy A\nend 1\n") && !text_taken(TOP "10\t20\t0\t3\ta.epub\tA\tBy A\nend 1\n"));
	/* The same book twice, and books in another order than theirs */
	EXPECT(!text_taken(TOP A_BOOK A_BOOK "end 2\n") && !text_taken(TOP B_BOOK A_BOOK "end 2\n"));
	/* A 0 byte in it */
	EXPECT(!taken(TOP "10\t20\t0\t1\ta.epub\tA\0\tBy A\nend 1\n", sizeof(TOP "10\t20\t0\t1\ta.epub\tA\0\tBy A\nend 1\n") - 1));

	/* A list over the bound is no list, where a shorter one of the same kind is */
	{
		char *text = long_list(100, &n);

		EXPECT(text && n < KEPT_MOST && taken(text, n));
		free(text);
		text = long_list(4200, &n);
		EXPECT(text && n > KEPT_MOST && !taken(text, n));
		free(text);
		/* And none is written that would not be read: the file is the one it was */
		{
			char title[1001];

			memset(title, 'x', 1000);
			title[1000] = 0;
			for (int i = 0; i < 4200; i++) {
				snprintf(path, sizeof(path), "%08d.epub", i);
				kept_put(&list, path, 10, 20, title, "A", 0, 0);
			}
			EXPECT(list.n == 4200 && !kept_write(file, &list));
			kept_free(&list);
			text = bytes_of(file, &n);
			EXPECT(text && n == good_n && memcmp(text, good, n) == 0);
			free(text);
		}
	}
	/* Nor is one written where there is no folder */
	snprintf(path, sizeof(path), "%s/none/shelf", folder);
	EXPECT(!kept_write(path, &list));

	/* ---- Bytes changed at random ----
	 * Each is read with no fault. One that is taken is a whole list: its
	 * books, written, are the very bytes that were read. */
	for (int k = 0; k < 6000 && !failures; k++) {
		static const char bits[] = "\n\t 0123456789-e/%s.\r\0\xFF";
		char *bad = malloc(good_n + 1), *again;
		size_t bad_n = good_n;

		if (!bad)
			break;
		memcpy(bad, good, good_n);
		if (k % 5 == 0) {
			rng = rng * 6364136223846793005ull + 1;
			bad_n = (size_t)(rng >> 33) % good_n;
		}
		for (int hits = 0; hits < 1 + k % 5 && bad_n; hits++) {
			rng = rng * 6364136223846793005ull + 1442695040888963407ull;
			bad[(rng >> 33) % bad_n] = (rng >> 20) % 3 ? bits[(rng >> 12) % (sizeof(bits) - 1)] : (char)(rng >> 8);
		}
		put_bytes(second, bad, bad_n);
		if (kept_read(second, &back)) {
			whole++;
			for (int i = 0; i < back.n; i++)
				back.books[i].here = true;
			EXPECT(kept_write(second, &back));
			again = bytes_of(second, &n);
			EXPECT(again && n == bad_n && memcmp(again, bad, n) == 0);
			free(again);
		} else {
			EXPECT(back.n == 0 && back.books == NULL);
		}
		kept_free(&back);
		free(bad);
	}
	/* (some change a letter of a title alone, and are lists still) */
	EXPECT(failures || (whole > 0 && whole < 6000));

	/* ---- The covers ---- */
	kept_cover_name("a.epub", 10, 20, name);
	EXPECT(strcmp(name + 16, "-10-20") == 0 && strspn(name, "0123456789abcdef") == 16);
	/* (FNV-1a of "a", as its authors list it) */
	kept_cover_name("a", 1, 2, other);
	EXPECT(strcmp(other, "af63dc4c8601ec8c-1-2") == 0);
	kept_cover_name("a.epub", 11, 20, other);
	EXPECT(strcmp(name, other) != 0);
	kept_cover_name("a.epub", 10, 21, other);
	EXPECT(strcmp(name, other) != 0);
	kept_cover_name("b.epub", 10, 20, other);
	EXPECT(strcmp(name, other) != 0);
	kept_cover_name("a.epub", LLONG_MAX, -LLONG_MAX, other);
	EXPECT(strlen(other) < KEPT_NAME && strstr(other, "-9223372036854775807--9223372036854775807"));
	/* A cover of a book in the list stays. One of a book that changed, that
	 * is gone, or that has no kept cover goes, and so does half a file. */
	EXPECT(mkdir(covers, 0755) == 0);
	kept_put(&list, "a.epub", 10, 20, "A", "", 0, KEPT_COVER);
	kept_put(&list, "b.epub", 10, 20, "B", "", 0, KEPT_COVER_IN_BOOK);
	if ((b = kept_put(&list, "c.epub", 10, 20, "C", "", 0, KEPT_COVER)) != NULL)
		b->here = false;
	for (int i = 0; i < 4; i++) {
		static const char *const paths[4] = { "a.epub", "a.epub", "b.epub", "c.epub" };

		kept_cover_name(paths[i], i == 1 ? 9 : 10, 20, other);
		snprintf(path, sizeof(path), "%s/%s", covers, other);
		EXPECT(kept_write_file(path, "cover", 5));
	}
	snprintf(path, sizeof(path), "%s/%s.part", covers, name);
	put_bytes(path, "co", 2);
	EXPECT(files_in(covers) == 5);
	kept_sweep(covers, &list);
	snprintf(path, sizeof(path), "%s/%s", covers, name);
	EXPECT(files_in(covers) == 1 && there(path));
	kept_free(&list);
	kept_sweep(covers, &list);
	EXPECT(files_in(covers) == 0);
	/* (a folder that is not there is no fault) */
	EXPECT(rmdir(covers) == 0);
	kept_sweep(covers, &list);

	kept_free(&list);
	versions(folder);
	free(good);
	remove(file);
	remove(second);
	EXPECT(rmdir(folder) == 0);
	if (failures) {
		fprintf(stderr, "check-kept: %d failed\n", failures);
		return 1;
	}
	printf("check-kept: PASS (a round trip, books left out, a file cut at every length, each damage of a line, a list too large, the version that wrote a list, 6000 damaged lists, %d of them whole; the covers' names and files)\n",
	       whole);
	return 0;
}

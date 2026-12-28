/* SPDX-License-Identifier: MIT */
/* check-store: what the reader keeps between starts (src/store.c), with the
 * SDK's two calls for a save stood in by a buffer here, so that it runs
 * under the sanitizers with no screen: settings, places and bookmarks
 * written and read back the same; a book's state staying where it is while
 * a thousand other books get theirs (the open book holds on to its own);
 * values out of their bounds held to them; saves with bytes changed at
 * random, read without a fault; and a card that does not give the file: a
 * read that fails once, a card that is bad for a whole run and comes back,
 * and one that gives neither file. A file that did not read is never
 * written over, and no book loses its place but the one that changed. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/app.h"

/* The app's own folder: two files in memory, "state" and the copy kept
 * beside it, "state.old". That a file is there is told as the reader asks
 * it, by a file of that name in a folder made for this run. */
static char saved[600 * 1024], old[600 * 1024];
static size_t saved_n, old_n;
static bool have, have_old;
static int writes, old_writes;
/* How many reads of each fail from now on, as a card's error does */
static int fail_reads, fail_old_reads;
static char folder[64];

static void mark(const char *name, bool there)
{
	char path[128];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", folder, name);
	if (!there)
		remove(path);
	else if ((f = fopen(path, "w")) != NULL)
		fclose(f);
}

const char *zy_dir(zy_app *app, zy_dir_id dir)
{
	(void)app;
	return dir == ZY_DIR_DATA ? folder : NULL;
}

bool zy_save(zy_app *app, const char *name, const void *bytes, size_t n)
{
	const bool beside = strcmp(name, "state.old") == 0;

	(void)app;
	if (n > sizeof(saved))
		return false;
	memcpy(beside ? old : saved, bytes, n);
	/* (a 0 after it, for the check's own searches in it) */
	if (n < sizeof(saved))
		(beside ? old : saved)[n] = 0;
	*(beside ? &old_n : &saved_n) = n;
	*(beside ? &have_old : &have) = true;
	(*(beside ? &old_writes : &writes))++;
	mark(name, true);
	return true;
}

bool zy_load(zy_app *app, const char *name, void *bytes, size_t room, size_t *n)
{
	const bool beside = strcmp(name, "state.old") == 0;
	const bool there = beside ? have_old : have;
	const size_t size = beside ? old_n : saved_n;
	int *fails = beside ? &fail_old_reads : &fail_reads;

	(void)app;
	if (n)
		*n = 0;
	if (!there)
		return false;
	/* (a read the card refused says what no file says: zy_load has one answer for both) */
	if (*fails > 0) {
		(*fails)--;
		return false;
	}
	if (size > room) {
		if (n)
			*n = size;
		return false;
	}
	memcpy(bytes, beside ? old : saved, size);
	if (n)
		*n = size;
	return true;
}

/* Nothing in the folder, and a card that reads */
static void empty(void)
{
	have = have_old = false;
	saved_n = old_n = 0;
	fail_reads = fail_old_reads = 0;
	mark("state", false);
	mark("state.old", false);
}

static int failures;
#define EXPECT(what) do { if (!(what)) { fprintf(stderr, "check-store: FAIL %s (line %d)\n", #what, __LINE__); failures++; } } while (0)

int main(void)
{
	store s, t;
	book_state *alice, *other;
	uint64_t rng = 17;
	char name[64];

	snprintf(folder, sizeof(folder), "/tmp/books-store-XXXXXX");
	if (!mkdtemp(folder)) {
		fprintf(stderr, "check-store: no folder to work in\n");
		return 1;
	}

	/* Nothing saved yet: the settings as they ship, the size not chosen */
	store_load(NULL, &s);
	EXPECT(s.set.size == -1 && s.set.lead == 1 && s.set.margins == 1 && s.n_books == 0 && !s.open);
	s.set = (settings){ .size = 5, .face = 1, .lead = 2, .margins = 0, .edges = 1, .paper = 2, .foot = 3, .view = 2, .sort = 1 };
	alice = store_book(&s, "Carroll/alice in wonderland.epub");
	EXPECT(alice && store_find(&s, "Carroll/alice in wonderland.epub") == alice && !store_find(&s, "no such book"));
	alice->where = (place){ 3, 41, 977 };
	alice->permille = 512;
	alice->last = 9;
	alice->marks = malloc(2 * sizeof(place));
	alice->marks[0] = (place){ 1, 2, 3 };
	alice->marks[1] = (place){ 4, 5, 6 };
	alice->n_marks = 2;
	s.clock = 9;
	s.open = malloc(40);
	strcpy(s.open, "Carroll/alice in wonderland.epub");
	/* The open book holds on to its state while every other book gets one */
	for (int i = 0; i < 1000; i++) {
		snprintf(name, sizeof(name), "shelf/book %d.epub", i);
		other = store_book(&s, name);
		EXPECT(other && other != alice);
		if (other && i % 7 == 0)
			other->last = 1;
	}
	EXPECT(store_find(&s, "Carroll/alice in wonderland.epub") == alice && alice->permille == 512 && alice->marks[1].at == 6);
	/* A name that starts with a space is that name */
	if ((other = store_book(&s, " a space first.epub")) != NULL && (other->marks = malloc(sizeof(place))) != NULL) {
		other->last = 2;
		other->marks[0] = (place){ 1, 1, 1 };
		other->n_marks = 1;
	}
	EXPECT(store_save(NULL, &s, true));
	store_load(NULL, &t);
	other = store_find(&t, " a space first.epub");
	EXPECT(other && other->last == 2 && other->n_marks == 1 && !store_find(&t, "a space first.epub"));
	other = store_find(&t, "Carroll/alice in wonderland.epub");
	EXPECT(memcmp(&t.set, &s.set, sizeof(settings)) == 0 && t.open && strcmp(t.open, s.open) == 0 && t.clock == 9);
	EXPECT(other && other->where.file == 3 && other->where.block == 41 && other->where.at == 977 && other->permille == 512 && other->last == 9);
	EXPECT(other && other->n_marks == 2 && other->marks[0].block == 2 && other->marks[1].file == 4);
	/* A book never opened keeps no line; one opened does */
	EXPECT(!store_find(&t, "shelf/book 1.epub") && store_find(&t, "shelf/book 7.epub"));
	store_free(&t);
	/* What the card has already is not written again; a change is; and a
	 * reader that is not in a book names none to start in */
	writes = 0;
	EXPECT(store_save(NULL, &s, true) && writes == 0);
	alice->permille = 513;
	EXPECT(store_save(NULL, &s, true) && writes == 1);
	EXPECT(store_save(NULL, &s, true) && writes == 1);
	EXPECT(store_save(NULL, &s, false) && writes == 2);
	store_load(NULL, &t);
	other = store_find(&t, "Carroll/alice in wonderland.epub");
	EXPECT(!t.open && other && other->permille == 513 && other->n_marks == 2);
	store_free(&t);
	store_free(&s);

	/* Values a newer or a damaged save may hold are brought into bounds */
	strcpy(saved, "books-state 1\nset 99 -4 7 7 7 7 99 99 99\nplace -1 5 5 5 5 a.epub\nplace 2 3 4 5000 -8 b.epub\nmark 1 -2 3 b.epub\nopen \nnonsense line\n");
	saved_n = strlen(saved);
	store_load(NULL, &t);
	EXPECT(t.set.size == SIZES - 1 && t.set.face == 0 && t.set.lead == 2 && t.set.foot == FOOTS - 1 && t.set.view == VIEWS - 1 && t.set.sort == SORTS - 1);
	other = store_find(&t, "b.epub");
	EXPECT(other && other->permille == 1000 && other->last == 0 && other->n_marks == 0 && !t.open);
	store_free(&t);

	/* ---- A card that does not give the file ---- */
	{
		static char before[sizeof(saved)];
		size_t before_n;
		book_state *a, *b;
		int was;

		/* A book read to a place, with a bookmark: on the card */
		empty();
		store_load(NULL, &s);
		EXPECT(s.n_books == 0);
		if ((a = store_book(&s, "a.epub")) != NULL && (a->marks = malloc(sizeof(place))) != NULL) {
			a->last = ++s.clock;
			a->where = (place){ 1, 2, 3 };
			a->permille = 300;
			a->marks[0] = (place){ 0, 7, 9 };
			a->n_marks = 1;
		}
		EXPECT(store_save(NULL, &s, false) && have && strstr(saved, "a.epub"));
		store_free(&s);

		/* The read fails once. The reader starts with nothing, reads a
		 * second book, and saves: the file reads now, so what it holds
		 * is kept and the second book joins it. Before, the nearly empty
		 * state went over the file, and every place was gone. */
		fail_reads = 1;
		store_load(NULL, &s);
		EXPECT(s.n_books == 0);
		if ((b = store_book(&s, "b.epub")) != NULL) {
			b->last = ++s.clock;
			b->permille = 10;
		}
		EXPECT(store_save(NULL, &s, false));
		store_free(&s);
		store_load(NULL, &s);
		a = store_find(&s, "a.epub");
		b = store_find(&s, "b.epub");
		EXPECT(a && a->permille == 300 && a->where.block == 2 && a->n_marks == 1 && a->marks[0].at == 9);
		EXPECT(b && b->permille == 10);
		/* (and the file as it was read stays beside the new one) */
		EXPECT(have_old && strstr(old, "a.epub"));
		store_free(&s);

		/* The card gives no read of the file for a whole run. The file is
		 * not written over: what the run changes goes beside it. */
		fail_reads = 1000;
		store_load(NULL, &s);
		a = store_find(&s, "a.epub");
		EXPECT(a && a->permille == 300);
		if ((b = store_book(&s, "b.epub")) != NULL) {
			b->last = ++s.clock;
			b->permille = 500;
		}
		before_n = saved_n;
		memcpy(before, saved, saved_n);
		was = writes;
		EXPECT(store_save(NULL, &s, false));
		EXPECT(writes == was && saved_n == before_n && memcmp(before, saved, saved_n) == 0);
		store_free(&s);
		/* The card is back at the next start: every book has its newest place */
		fail_reads = 0;
		store_load(NULL, &s);
		a = store_find(&s, "a.epub");
		b = store_find(&s, "b.epub");
		EXPECT(a && a->permille == 300 && a->n_marks == 1);
		EXPECT(b && b->permille == 500);
		/* (and a save now is the file again, with both) */
		if (b)
			b->permille = 501;
		EXPECT(store_save(NULL, &s, false) && strstr(saved, "a.epub") && strstr(saved, " 501 "));
		store_free(&s);

		/* Neither file reads: nothing is written anywhere, and the save says that it failed */
		fail_reads = fail_old_reads = 1000;
		store_load(NULL, &s);
		EXPECT(s.n_books == 0);
		if ((b = store_book(&s, "c.epub")) != NULL)
			b->last = ++s.clock;
		before_n = saved_n;
		memcpy(before, saved, saved_n);
		was = writes + old_writes;
		EXPECT(!store_save(NULL, &s, false));
		EXPECT(writes + old_writes == was && saved_n == before_n && memcmp(before, saved, saved_n) == 0 && !strstr(old, "c.epub"));
		store_free(&s);

		/* No file at all is a first start, not a failed read: it saves as ever */
		empty();
		store_load(NULL, &s);
		if ((b = store_book(&s, "d.epub")) != NULL)
			b->last = ++s.clock;
		EXPECT(store_save(NULL, &s, false) && have && strstr(saved, "d.epub") && !have_old);
		store_free(&s);
		empty();
		strcpy(saved, "books-state 1\n");
		saved_n = strlen(saved);
		have = true;
		mark("state", true);
	}

	/* A save with bytes changed: read with no fault, written again */
	store_load(NULL, &s);
	for (int i = 0; i < 40; i++) {
		snprintf(name, sizeof(name), "b%d.epub", i);
		if ((other = store_book(&s, name)) != NULL) {
			other->last = i + 1;
			other->where = (place){ i, i * 3, (unsigned)i * 17 };
		}
	}
	store_save(NULL, &s, true);
	store_free(&s);
	{
		static char good[sizeof(saved)];
		size_t good_n = saved_n;

		memcpy(good, saved, good_n);
		for (int k = 0; k < 4000; k++) {
			static const char bits[] = "\n 0123456789-+%s.\0\xFF";

			memcpy(saved, good, good_n);
			saved_n = k % 5 ? good_n : (size_t)((rng = rng * 6364136223846793005ull + 1) >> 33) % good_n;
			for (int hits = 0; hits < 5 && saved_n; hits++) {
				rng = rng * 6364136223846793005ull + 1442695040888963407ull;
				saved[(rng >> 33) % saved_n] = (rng >> 20) % 3 ? bits[(rng >> 12) % (sizeof(bits) - 1)] : (char)(rng >> 8);
			}
			store_load(NULL, &t);
			EXPECT(t.set.size >= -1 && t.set.size < SIZES && t.set.foot >= 0 && t.set.foot < FOOTS);
			for (int i = 0; i < t.n_books; i++)
				EXPECT(t.books[i]->permille >= 0 && t.books[i]->permille <= 1000 && t.books[i]->where.file >= 0);
			store_save(NULL, &t, true);
			store_free(&t);
			if (failures)
				break;
		}
	}
	empty();
	rmdir(folder);
	if (failures) {
		fprintf(stderr, "check-store: %d failed\n", failures);
		return 1;
	}
	printf("check-store: PASS (a round trip, 1000 books beside an open one, bounds, a read that fails once, a card bad for a run and back, neither file, 4000 damaged saves)\n");
	return 0;
}

/* SPDX-License-Identifier: MIT */
/* store.c: what the reader keeps between starts, in one small file of its
 * own folder: the settings, and for each book its place, how far it is
 * read, when it was last open and its bookmarks. Text, a line a fact, so a
 * line a newer reader adds is read past by an older one. Written whole or
 * not at all (zy_save).
 *
 * A card can give an error for one read, or for a whole evening. So a
 * file that is there and did not read is never written over: it may be
 * whole. And the file as it was read at a start stays beside the first save
 * over it, as "state.old". Where "state" does not read, the reader goes on
 * from that copy and saves into it, and tries "state" again at each save;
 * once it reads, the two are joined, each book by its newer place. A book
 * loses a place only where the one file that had it is gone for good. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "app.h"

const int bk_sizes[SIZES] = { 37, 40, 44, 49, 55, 62, 70 };

#define STORE_MOST (512 * 1024)
/* A run that could not read "state" counts its books' turns from this much
 * higher, so that what it changes is the newer place when the file is read
 * again, however many books the file's own run had opened */
#define CLOCK_JUMP 1000000L

static char *dup(const char *s)
{
	char *out = malloc(strlen(s) + 1);

	if (out)
		strcpy(out, s);
	return out;
}

book_state *store_find(const store *s, const char *path)
{
	for (int i = 0; i < s->n_books; i++)
		if (strcmp(s->books[i]->path, path) == 0)
			return s->books[i];
	return NULL;
}

book_state *store_book(store *s, const char *path)
{
	book_state *made = store_find(s, path), **more;

	if (made)
		return made;
	more = realloc(s->books, (size_t)(s->n_books + 1) * sizeof(*more));
	if (!more)
		return NULL;
	s->books = more;
	made = calloc(1, sizeof(*made));
	if (!made || !(made->path = dup(path))) {
		free(made);
		return NULL;
	}
	s->books[s->n_books++] = made;
	return made;
}

static int held(int v, int most)
{
	return v < 0 ? 0 : v >= most ? most - 1 : v;
}

/* Whether a file of the app's own folder is there. zy_load says "false"
 * for no file and for a read the card refused alike, and the two are not
 * alike: the first is a first start, the second a file to leave alone. */
static bool there(zy_app *app, const char *name)
{
	const char *dir = zy_dir(app, ZY_DIR_DATA);
	char path[1200];
	struct stat st;

	if (!dir || snprintf(path, sizeof(path), "%s/%s", dir, name) >= (int)sizeof(path))
		return false;
	return stat(path, &st) == 0 || errno != ENOENT;
}

/* The file `name` whole, from malloc with a 0 after it and its length in
 * *n. NULL with *unread set where it is there and did not read (or there
 * was no memory to read it into, which is not known to be different), and
 * NULL with *unread clear where there is no such file. */
static char *file_of(zy_app *app, const char *name, size_t *n, bool *unread)
{
	char *text = malloc(STORE_MOST + 1);

	*n = 0;
	*unread = false;
	if (text && zy_load(app, name, text, STORE_MOST, n)) {
		text[*n] = 0;
		return text;
	}
	*unread = !text || there(app, name);
	free(text);
	return NULL;
}

static void fresh(store *s)
{
	memset(s, 0, sizeof(*s));
	s->set.size = -1;
	s->set.lead = 1;
	s->set.margins = 1;
}

/* A file's lines into `s`. The text is changed as it is read. */
static void take(store *s, char *text)
{
	for (char *line = text, *next; line && *line; line = next) {
		settings *t = &s->set;
		int a, b, c, d, e, f, g, h, i, used = 0;
		unsigned at;
		long last;

		if ((next = strchr(line, '\n')) != NULL)
			*next++ = 0;
		if (sscanf(line, "set %d %d %d %d %d %d %d %d %d", &a, &b, &c, &d, &e, &f, &g, &h, &i) == 9) {
			t->size = a < 0 ? -1 : held(a, SIZES);
			t->face = held(b, 2);
			t->lead = held(c, 3);
			t->margins = held(d, 3);
			t->edges = held(e, 2);
			t->paper = held(f, 3);
			t->foot = held(g, FOOTS);
			t->view = held(h, VIEWS);
			t->sort = held(i, SORTS);
		} else if (strncmp(line, "open ", 5) == 0 && line[5]) {
			free(s->open);
			s->open = dup(line + 5);
		} else if (sscanf(line, "place %d %d %u %d %ld%n", &a, &b, &at, &c, &last, &used) == 5 && used && line[used] == ' ' && line[used + 1]) {
			/* (the name is all that follows the one space: a name may start with a space) */
			book_state *k = store_book(s, line + used + 1);

			if (k && a >= 0 && b >= 0) {
				k->where = (place){ a, b, at };
				k->permille = c < 0 ? 0 : c > 1000 ? 1000 : c;
				k->last = last < 0 ? 0 : last;
				if (k->last > s->clock)
					s->clock = k->last;
			}
		} else if (sscanf(line, "mark %d %d %u%n", &a, &b, &at, &used) == 3 && used && line[used] == ' ' && line[used + 1]) {
			book_state *k = store_book(s, line + used + 1);
			place *more = k && a >= 0 && b >= 0 && k->n_marks < MARKS_MOST ? realloc(k->marks, (size_t)(k->n_marks + 1) * sizeof(*more)) : NULL;

			if (more) {
				k->marks = more;
				k->marks[k->n_marks++] = (place){ a, b, at };
			}
		}
	}
}

/* What `t` holds joins `s`: a book that `s` does not know, and a book whose
 * place in `t` is the newer one, with its bookmarks. A state stays where it
 * is in `s` (the open book holds on to its own). `t` is emptied of what was
 * taken. */
static void join(store *s, store *t)
{
	for (int i = 0; i < t->n_books; i++) {
		book_state *k = t->books[i], *mine = store_book(s, k->path);

		if (!mine || (k->last <= mine->last && (mine->last || mine->permille || mine->n_marks)))
			continue;
		mine->where = k->where;
		mine->permille = k->permille;
		mine->last = k->last;
		free(mine->marks);
		mine->marks = k->marks;
		mine->n_marks = k->n_marks;
		k->marks = NULL;
		k->n_marks = 0;
	}
	if (t->clock > s->clock)
		s->clock = t->clock;
}

/* `text` (n bytes, from malloc) is what the card has: kept, to tell a save
 * that changes nothing. The store's own from here on. */
static void has(store *s, char *text, size_t n)
{
	char *less = realloc(text, n ? n : 1);

	free(s->written);
	s->written = less ? less : text;
	s->written_n = n;
}

void store_load(zy_app *app, store *s)
{
	size_t n = 0, old_n = 0;
	char *text, *old, *copy;

	fresh(s);
	text = file_of(app, "state", &n, &s->unread);
	if (text) {
		/* (as it is on the card, before its lines are cut apart) */
		if ((copy = malloc(n + 1)) != NULL) {
			memcpy(copy, text, n + 1);
			has(s, copy, n);
			s->beside_due = true;
		}
		take(s, text);
		free(text);
	}
	/* The copy beside it. It is the file of a start before, and has a
	 * newer place only where a run could not read "state" and saved here. */
	old = file_of(app, "state.old", &old_n, &s->old_unread);
	if (old) {
		store t;

		fresh(&t);
		take(&t, old);
		/* (with no "state" read, its settings are the ones there are) */
		if (!text) {
			s->set = t.set;
			s->open = t.open;
			t.open = NULL;
		}
		join(s, &t);
		store_free(&t);
		free(old);
	}
	if (s->unread)
		s->clock += CLOCK_JUMP;
}

/* The store as the file's text, from malloc, its length in *n; NULL with no memory */
static char *text_of(const store *s, bool in_book, size_t *n)
{
	char *text = malloc(STORE_MOST);
	size_t w = 0;

	*n = 0;
	if (!text)
		return NULL;
#define ADD(...) do { int put_ = snprintf(text + w, STORE_MOST - w, __VA_ARGS__); if (put_ > 0 && (size_t)put_ < STORE_MOST - w) w += (size_t)put_; } while (0)
	ADD("books-state 1\nset %d %d %d %d %d %d %d %d %d\n", s->set.size, s->set.face, s->set.lead, s->set.margins,
	    s->set.edges, s->set.paper, s->set.foot, s->set.view, s->set.sort);
	if (s->open && in_book)
		ADD("open %s\n", s->open);
	for (int i = 0; i < s->n_books; i++) {
		const book_state *k = s->books[i];

		/* A name with a line end in it would break the file: such a book
		 * keeps no place */
		if (strchr(k->path, '\n') || w > STORE_MOST - 4096)
			continue;
		if (k->last || k->permille)
			ADD("place %d %d %u %d %ld %s\n", k->where.file, k->where.block, k->where.at, k->permille, k->last, k->path);
		for (int m = 0; m < k->n_marks; m++)
			ADD("mark %d %d %u %s\n", k->marks[m].file, k->marks[m].block, k->marks[m].at, k->path);
	}
#undef ADD
	*n = w;
	return text;
}

bool store_save(zy_app *app, store *s, bool in_book)
{
	const char *name = "state";
	char *text, *now;
	size_t w = 0, n = 0;
	bool still = false;

	if (s->unread) {
		/* "state" did not read at the start. Now? */
		if ((now = file_of(app, "state", &n, &still)) != NULL) {
			store t;
			char *copy = malloc(n + 1);

			/* It reads: it is what the card has, and what it holds is
			 * joined with what this run has, each book by its newer place */
			if (copy) {
				memcpy(copy, now, n + 1);
				has(s, copy, n);
				s->beside_due = true;
			}
			fresh(&t);
			take(&t, now);
			join(s, &t);
			store_free(&t);
			free(now);
			s->unread = false;
		} else if (!still) {
			/* (no such file any more: nothing to leave alone) */
			s->unread = false;
		} else if (s->old_unread) {
			/* Neither file reads: there is no place to save to that
			 * might not be a whole file */
			return false;
		} else {
			/* Still not: it is left as it is, and the copy beside it,
			 * which this run started from, takes what the run changes */
			name = "state.old";
		}
	}
	if (!(text = text_of(s, in_book, &w)))
		return false;
	/* What the card has already is not written again: a page that stands
	 * open costs the card nothing */
	if (s->written && s->written_n == w && memcmp(s->written, text, w) == 0) {
		free(text);
		return true;
	}
	/* The file as it was read stays beside the first save over it, where
	 * the copy that is there is not one that did not read itself */
	if (s->beside_due && name[5] == 0 && !s->old_unread) {
		if (!zy_save(app, "state.old", s->written, s->written_n)) {
			free(text);
			return false;
		}
		s->beside_due = false;
	}
	if (!zy_save(app, name, text, w)) {
		free(text);
		return false;
	}
	has(s, text, w);
	return true;
}

void store_free(store *s)
{
	for (int i = 0; i < s->n_books; i++) {
		free(s->books[i]->path);
		free(s->books[i]->marks);
		free(s->books[i]);
	}
	free(s->books);
	free(s->open);
	free(s->written);
	memset(s, 0, sizeof(*s));
}

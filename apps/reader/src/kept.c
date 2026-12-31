/* SPDX-License-Identifier: MIT */
/* kept.c: the shelf's list of books and their covers, kept (kept.h). */
#include "kept.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "err.h"

static const char FIRST[] = "books-shelf 1\n";
#define BY_LETTERS "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-"

/* ---- The list in memory ---- */

/* Where a path is in the list, or where it goes */
static int place_of(const kept_list *list, const char *path, bool *there)
{
	int lo = 0, hi = list->n;

	*there = false;
	while (lo < hi) {
		int mid = lo + (hi - lo) / 2, way = strcmp(list->books[mid].path, path);

		if (way == 0) {
			*there = true;
			return mid;
		}
		if (way < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

kept_book *kept_find(const kept_list *list, const char *path)
{
	bool there;
	int at = place_of(list, path, &there);

	return there ? &list->books[at] : NULL;
}

static void book_free(kept_book *b)
{
	free(b->path);
	free(b->title);
	free(b->author);
}

/* A new book at `at`, the ones from there on one further. It has its own
 * copies of the three texts. */
static kept_book *insert(kept_list *list, int at, const char *path, const char *title, const char *author)
{
	kept_book b = { 0 }, *more;

	if (list->n == list->room) {
		int room = list->room ? list->room * 2 : 64;

		if (!(more = realloc(list->books, (size_t)room * sizeof(*more))))
			return NULL;
		list->books = more;
		list->room = room;
	}
	b.path = strdup(path);
	b.title = strdup(title);
	b.author = strdup(author);
	if (!b.path || !b.title || !b.author) {
		book_free(&b);
		return NULL;
	}
	memmove(&list->books[at + 1], &list->books[at], (size_t)(list->n - at) * sizeof(b));
	list->books[at] = b;
	list->n++;
	return &list->books[at];
}

kept_book *kept_put(kept_list *list, const char *path, long long size, long long time, const char *title, const char *author, int bad, int cover)
{
	bool there;
	int at = place_of(list, path, &there);
	kept_book *b = insert(list, at, path, title, author);

	if (!b)
		return NULL;
	/* (the new one is before the one it replaces) */
	if (there) {
		book_free(&list->books[at + 1]);
		memmove(&list->books[at + 1], &list->books[at + 2], (size_t)(list->n - at - 2) * sizeof(*b));
		list->n--;
	}
	b->size = size;
	b->time = time;
	b->bad = bad;
	b->cover = cover;
	b->here = true;
	return b;
}

void kept_drop(kept_list *list, const char *path)
{
	bool there;
	int at = place_of(list, path, &there);

	if (!there)
		return;
	book_free(&list->books[at]);
	memmove(&list->books[at], &list->books[at + 1], (size_t)(list->n - at - 1) * sizeof(*list->books));
	list->n--;
}

void kept_free(kept_list *list)
{
	for (int i = 0; i < list->n; i++)
		book_free(&list->books[i]);
	free(list->books);
	memset(list, 0, sizeof(*list));
}

/* ---- The list read ---- */

/* A number as it is written, with `stop` right after it: no sign but a "-",
 * no 0 in front, nothing past its bounds */
static bool number(char **at, char stop, long long least, long long most, long long *out)
{
	char *p = *at;
	bool below = *p == '-';
	long long v = 0;

	p += below;
	if (*p < '0' || *p > '9' || (*p == '0' && (below || (p[1] >= '0' && p[1] <= '9'))))
		return false;
	for (; *p >= '0' && *p <= '9'; p++) {
		if (v > (LLONG_MAX - (*p - '0')) / 10)
			return false;
		v = v * 10 + (*p - '0');
	}
	if (below)
		v = -v;
	if (*p != stop || v < least || v > most)
		return false;
	*out = v;
	*at = p + 1;
	return true;
}

/* A book's line, a 0 at its end, as the list's next book */
static bool book_line(char *at, kept_list *list)
{
	long long size = 0, time = 0, bad = 0, cover = 0;
	char *path, *title, *author;
	kept_book *b;

	if (!number(&at, '\t', 0, LLONG_MAX, &size) || !number(&at, '\t', -LLONG_MAX, LLONG_MAX, &time)
	    || !number(&at, '\t', BK_OK, BK_NO_MEMORY, &bad) || !number(&at, '\t', KEPT_NO_COVER, KEPT_COVER_IN_BOOK, &cover))
		return false;
	path = at;
	if (!(title = strchr(path, '\t')) || title == path)
		return false;
	*title++ = 0;
	if (!(author = strchr(title, '\t')))
		return false;
	*author++ = 0;
	if (strchr(author, '\t'))
		return false;
	/* (by their paths: a list in another order, or with a book twice, is not one written here) */
	if (list->n && strcmp(list->books[list->n - 1].path, path) >= 0)
		return false;
	if (!(b = insert(list, list->n, path, title, author)))
		return false;
	b->size = size;
	b->time = time;
	b->bad = (int)bad;
	b->cover = (int)cover;
	return true;
}

/* The list's `n` bytes, with room for a 0 after them */
static bool whole_list(char *text, size_t n, kept_list *list)
{
	const size_t first = sizeof(FIRST) - 1;
	char *at = text + first, *end = text + n;
	size_t by;

	text[n] = 0;
	if (n < first || memcmp(text, FIRST, first) != 0 || end[-1] != '\n' || memchr(text, 0, n) || memchr(text, '\r', n))
		return false;
	/* The version that wrote it: a short word of letters, digits, points and dashes */
	if (strncmp(at, "by ", 3) != 0)
		return false;
	at += 3;
	by = strspn(at, BY_LETTERS);
	if (!by || by >= KEPT_BY || at[by] != '\n')
		return false;
	memcpy(list->by, at, by);
	list->by[by] = 0;
	at += by + 1;
	while (at < end) {
		char *stop = memchr(at, '\n', (size_t)(end - at));
		long long count = 0;

		if (strncmp(at, "end ", 4) == 0) {
			at += 4;
			return number(&at, '\n', 0, INT_MAX, &count) && count == list->n && at == end;
		}
		if (stop - at >= KEPT_LINE_MOST)
			return false;
		*stop = 0;
		if (!book_line(at, list))
			return false;
		at = stop + 1;
	}
	return false;
}

bool kept_read(const char *file, kept_list *list)
{
	FILE *f = fopen(file, "rb");
	struct stat st;
	char *text = NULL;
	bool ok = false;

	memset(list, 0, sizeof(*list));
	if (!f)
		return false;
	if (fstat(fileno(f), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= (off_t)KEPT_MOST
	    && (text = malloc((size_t)st.st_size + 1)) != NULL)
		/* (one byte more is asked for: a file that has it is not the one that was measured) */
		ok = fread(text, 1, (size_t)st.st_size + 1, f) == (size_t)st.st_size && !ferror(f) && whole_list(text, (size_t)st.st_size, list);
	fclose(f);
	free(text);
	if (!ok)
		kept_free(list);
	return ok;
}

/* ---- The list written ---- */

/* The length of a book's line, and the line itself at `out` where that is
 * not NULL; 0 for a book that is not kept */
static size_t line_of(const kept_book *b, char *out)
{
	char head[96];
	const char *texts[3] = { b->path, b->title, b->author };
	size_t n, all;

	if (!b->here || b->loose || !b->path[0] || strpbrk(b->path, "\t\n\r"))
		return 0;
	n = (size_t)snprintf(head, sizeof(head), "%lld\t%lld\t%d\t%d\t", b->size, b->time, b->bad, b->cover);
	all = n;
	for (int i = 0; i < 3; i++)
		all += strlen(texts[i]) + 1;
	if (all > KEPT_LINE_MOST)
		return 0;
	if (!out)
		return all;
	memcpy(out, head, n);
	out += n;
	for (int i = 0; i < 3; i++) {
		for (const char *p = texts[i]; *p; p++)
			*out++ = *p == '\t' || *p == '\n' || *p == '\r' ? ' ' : *p;
		*out++ = i < 2 ? '\t' : '\n';
	}
	return all;
}

bool kept_write(const char *file, const kept_list *list)
{
	const size_t first = sizeof(FIRST) - 1;
	char last[32], by[KEPT_BY + 8], *text;
	size_t n = first, last_n, one, by_n;
	int count = 0;
	bool ok;

	/* (a list that no version has named yet is written as version 0's) */
	by_n = (size_t)snprintf(by, sizeof(by), "by %s\n", list->by[0] ? list->by : "0");
	n += by_n;

	for (int i = 0; i < list->n; i++)
		if ((one = line_of(&list->books[i], NULL)) > 0) {
			n += one;
			count++;
		}
	last_n = (size_t)snprintf(last, sizeof(last), "end %d\n", count);
	n += last_n;
	/* (one that is too large would not be read) */
	if (n > KEPT_MOST || !(text = malloc(n)))
		return false;
	memcpy(text, FIRST, first);
	memcpy(text + first, by, by_n);
	n = first + by_n;
	for (int i = 0; i < list->n; i++)
		n += line_of(&list->books[i], text + n);
	memcpy(text + n, last, last_n);
	ok = kept_write_file(file, text, n + last_n);
	free(text);
	return ok;
}

bool kept_by(kept_list *list, const char *version)
{
	char by[KEPT_BY];
	size_t n = 0;

	/* (as a list holds one: what is no letter of a version is a dash, and an empty one is 0) */
	for (; version[n] && n < sizeof(by) - 1; n++)
		by[n] = strchr(BY_LETTERS, version[n]) ? version[n] : '-';
	if (!n)
		by[n++] = '0';
	by[n] = 0;
	if (strcmp(by, list->by) == 0)
		return false;
	/* (a list no version wrote has only what this run found) */
	for (int i = list->n - 1; i >= 0 && list->by[0]; i--)
		if (list->books[i].bad) {
			book_free(&list->books[i]);
			memmove(&list->books[i], &list->books[i + 1], (size_t)(list->n - i - 1) * sizeof(list->books[0]));
			list->n--;
		}
	memcpy(list->by, by, n + 1);
	return true;
}

bool kept_write_file(const char *to, const void *bytes, size_t n)
{
	char part[1200];
	const char *slash = strrchr(to, '/'), *from = bytes;
	int f, dir;
	bool ok = true;

	if (snprintf(part, sizeof(part), "%s.part", to) >= (int)sizeof(part))
		return false;
	if ((f = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0)
		return false;
	while (ok && n) {
		ssize_t took = write(f, from, n);

		ok = took > 0;
		if (ok) {
			from += took;
			n -= (size_t)took;
		}
	}
	/* On the card before it has its name, once more under its name, then the
	 * folder that has the name: a FAT card has a renamed file's size and
	 * place only with the file itself (starter.c has the same order) */
	ok = ok && fsync(f) == 0;
	if (!ok || rename(part, to) != 0) {
		close(f);
		unlink(part);
		return false;
	}
	ok = fsync(f) == 0;
	ok = close(f) == 0 && ok;
	snprintf(part, sizeof(part), "%.*s", slash ? (int)(slash - to) : 1, slash ? to : ".");
	dir = open(part[0] ? part : "/", O_RDONLY);
	ok = dir >= 0 && fsync(dir) == 0 && ok;
	if (dir >= 0)
		close(dir);
	return ok;
}

/* ---- The covers ---- */

void kept_cover_name(const char *path, long long size, long long time, char out[KEPT_NAME])
{
	uint64_t hash = 14695981039346656037ull;        /* FNV-1a, 64 bits */

	for (const unsigned char *p = (const unsigned char *)path; *p; p++)
		hash = (hash ^ *p) * 1099511628211ull;
	snprintf(out, KEPT_NAME, "%016llx-%lld-%lld", (unsigned long long)hash, size, time);
}

static int by_name(const void *x, const void *y)
{
	return strcmp(x, y);
}

void kept_sweep(const char *dir, const kept_list *list)
{
	char (*names)[KEPT_NAME] = malloc((size_t)(list->n + 1) * sizeof(*names));
	struct dirent *e;
	size_t n = 0;
	DIR *d;

	/* (with no memory nothing is removed: the next list written does it) */
	if (!names)
		return;
	for (int i = 0; i < list->n; i++) {
		const kept_book *b = &list->books[i];

		if (b->cover == KEPT_COVER && line_of(b, NULL))
			kept_cover_name(b->path, b->size, b->time, names[n++]);
	}
	qsort(names, n, sizeof(*names), by_name);
	if ((d = opendir(dir)) != NULL) {
		while ((e = readdir(d)) != NULL) {
			char path[1200];

			if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0 || bsearch(e->d_name, names, n, sizeof(*names), by_name))
				continue;
			if (snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) < (int)sizeof(path))
				unlink(path);
		}
		closedir(d);
	}
	free(names);
}

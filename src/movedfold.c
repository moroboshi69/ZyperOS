/* SPDX-License-Identifier: GPL-3.0-only */
#include "movedfold.h"

#include <stdlib.h>
#include <string.h>

void movedfold_init(struct movedfold *f)
{
	memset(f, 0, sizeof *f);
}

static void pair_free(struct movedfold_pair *p)
{
	free(p->from);
	free(p->to);
}

void movedfold_free(struct movedfold *f)
{
	int i;

	for (i = 0; i < f->n; i++) pair_free(&f->p[i]);
	free(f->p);
	movedfold_init(f);
}

/* `b` is `a`, or in it; what of `b` is after `a` into *rest */
static bool holds(const char *a, const char *b, const char **rest)
{
	const size_t n = strlen(a);

	if (strncmp(a, b, n) != 0 || (b[n] && b[n] != '/')) return false;
	if (rest) *rest = b + n;
	return true;
}

static char *joined(const char *head, const char *rest)
{
	const size_t h = strlen(head), r = strlen(rest);
	char *s = malloc(h + r + 1);

	if (!s) return NULL;
	memcpy(s, head, h);
	memcpy(s + h, rest, r + 1);
	return s;
}

/* A whole path from /, with no slash at its end and no empty part */
static bool whole(const char *p)
{
	return p && p[0] == '/' && p[1] && p[strlen(p) - 1] != '/' && !strstr(p, "//");
}

static void drop(struct movedfold *f, int i)
{
	pair_free(&f->p[i]);
	memmove(&f->p[i], &f->p[i + 1], (size_t)(f->n - i - 1) * sizeof *f->p);
	f->n--;
}

bool movedfold_add(struct movedfold *f, const char *from, const char *to, bool dir)
{
	struct movedfold_pair *best = NULL, *p;
	const char *rest, *best_rest = "";
	char *first = NULL, *to_now;
	bool exact = false, taken = false;
	int i;

	if (f->said >= MOVEDFOLD_MAX) return false;
	if (!whole(from) || !whole(to) || holds(from, to, NULL) || holds(to, from, NULL)) {
		f->skipped++;
		return true;
	}
	f->said++;
	/* What this one is moved onto is gone from the card */
	for (i = 0; i < f->n; i++)
		if (!strcmp(f->p[i].to, to)) {
			drop(f, i);
			break;
		}
	/* What is at `from` now, by where it was at the start: the pair of the
	 * nearest place that holds it */
	for (i = 0; i < f->n; i++)
		if (holds(f->p[i].to, from, &rest) && (!best || strlen(f->p[i].to) > strlen(best->to))) {
			best = &f->p[i];
			best_rest = rest;
		}
	exact = best && !best_rest[0];
	if (!exact) {
		/* A thing with no pair of its own yet. Where it was at the start
		 * is its place under the pair that holds it, or its own. But if
		 * what had THAT place at the start has moved away by a pair of
		 * its own, this thing came later: it is followed, with no first
		 * place. */
		const size_t deep = best && best->from ? strlen(best->from) : 0;

		if (best && !best->from) taken = true;
		else if (!(first = best ? joined(best->from, best_rest) : joined(from, ""))) return false;
		for (i = 0; !taken && i < f->n; i++)
			taken = &f->p[i] != best && f->p[i].from && holds(f->p[i].from, first, NULL) &&
			        (!best || strlen(f->p[i].from) > deep);
		if (taken) {
			free(first);
			first = NULL;
		}
	}
	/* Everything at `from` or in it is at `to` or in it now */
	for (i = 0; i < f->n; i++) {
		if (!holds(f->p[i].to, from, NULL) && holds(from, f->p[i].to, &rest)) {
			if (!(to_now = joined(to, rest))) {
				free(first);
				return false;
			}
			free(f->p[i].to);
			f->p[i].to = to_now;
		} else if (!strcmp(f->p[i].to, from)) {
			if (!(to_now = joined(to, ""))) {
				free(first);
				return false;
			}
			free(f->p[i].to);
			f->p[i].to = to_now;
		}
	}
	if (exact) return true;
	if (f->n == f->cap) {
		const int cap = f->cap ? f->cap * 2 : 64;

		if (!(p = realloc(f->p, (size_t)cap * sizeof *p))) {
			free(first);
			return false;
		}
		f->p = p;
		f->cap = cap;
	}
	p = &f->p[f->n];
	p->from = first;
	p->dir = dir;
	p->said = f->said;
	p->group = 0;
	if (!(p->to = joined(to, ""))) {
		free(first);
		return false;
	}
	f->n++;
	return true;
}

/* ---- the go --------------------------------------------------------------- */

/* Paths in an order where a folder's own things follow it at once: as the
 * bytes are, but for the slash, which is before every other byte */
static int path_order(const char *a, const char *b)
{
	for (;; a++, b++) {
		const unsigned char x = (unsigned char)*a, y = (unsigned char)*b;

		if (x == y) {
			if (!x) return 0;
			continue;
		}
		if (!x) return -1;
		if (!y) return 1;
		if (x == '/') return -1;
		if (y == '/') return 1;
		return x < y ? -1 : 1;
	}
}

struct end { const char *path; int pair; };

static int end_order(const void *a, const void *b)
{
	return path_order(((const struct end *)a)->path, ((const struct end *)b)->path);
}

static int root_of(int *up, int i)
{
	while (up[i] != i) {
		up[i] = up[up[i]];
		i = up[i];
	}
	return i;
}

/* Groups in the order their first move was said; in a group, the longer
 * first place first (a path with its own pair before the folder that held
 * it), then as said */
static int go_order(const void *a, const void *b)
{
	const struct movedfold_pair *x = a, *y = b;
	const size_t lx = strlen(x->from), ly = strlen(y->from);

	if (x->group != y->group) return x->group < y->group ? -1 : 1;
	if (lx != ly) return lx > ly ? -1 : 1;
	return x->said < y->said ? -1 : x->said > y->said;
}

int movedfold_end(struct movedfold *f)
{
	struct end *e, **open;
	int *up, i, n, deep = 0;

	/* What came during the run */
	for (i = 0; i < f->n;) {
		if (!f->p[i].from) drop(f, i);
		else i++;
	}
	/* And a pair that says no more than the pair of the folder that held
	 * it: a file that is in its folder's new place under its old name. A
	 * thing that is where it was has no pair either, UNLESS a folder that
	 * held it has one: then it stays, its two places the same, as a shield.
	 * It comes before the folder's pair, so the first pair that holds its
	 * path says "here", and the folder's pair does not carry to the
	 * folder's new place what came home (or never left with it). */
	for (i = 0; i < f->n;) {
		const struct movedfold_pair *near = NULL;
		const char *rest, *near_rest = "";
		int j;

		for (j = 0; j < f->n; j++)
			if (j != i && holds(f->p[j].from, f->p[i].from, &rest) && rest[0] &&
			    (!near || strlen(f->p[j].from) > strlen(near->from))) {
				near = &f->p[j];
				near_rest = rest;
			}
		if (near ? holds(near->to, f->p[i].to, &rest) && !strcmp(rest, near_rest) : !strcmp(f->p[i].from, f->p[i].to)) drop(f, i);
		else i++;
	}
	n = f->n;
	if (n < 2) {
		if (n) f->p[0].group = f->p[0].said;
		return n;
	}
	e = malloc((size_t)n * 2 * sizeof *e);
	open = malloc((size_t)n * 2 * sizeof *open);
	up = malloc((size_t)n * sizeof *up);
	if (!e || !open || !up) {
		/* No memory to find what belongs together: one group, said whole */
		for (i = 0; i < n; i++) f->p[i].group = 0;
		free(e);
		free(open);
		free(up);
		return n;
	}
	for (i = 0; i < n; i++) {
		e[i * 2] = (struct end){ f->p[i].from, i };
		e[i * 2 + 1] = (struct end){ f->p[i].to, i };
		up[i] = i;
	}
	qsort(e, (size_t)n * 2, sizeof *e, end_order);
	/* Each path with the nearest one before it that holds it: the pairs of
	 * the two are one group */
	for (i = 0; i < n * 2; i++) {
		while (deep && !holds(open[deep - 1]->path, e[i].path, NULL)) deep--;
		if (deep) {
			const int a = root_of(up, e[i].pair), b = root_of(up, open[deep - 1]->pair);

			if (a != b) up[a] = b;
		}
		open[deep++] = &e[i];
	}
	/* A group's number: the first move said of it */
	for (i = 0; i < n; i++) f->p[i].group = -1;
	for (i = 0; i < n; i++) {
		struct movedfold_pair *r = &f->p[root_of(up, i)];

		if (r->group < 0 || f->p[i].said < r->group) r->group = f->p[i].said;
	}
	for (i = 0; i < n; i++) {
		const int r = root_of(up, i);

		if (r != i) f->p[i].group = f->p[r].group;
	}
	free(e);
	free(open);
	free(up);
	qsort(f->p, (size_t)n, sizeof *f->p, go_order);
	return n;
}

bool movedfold_fills_path(const struct movedfold *f, int j, const char *path)
{
	if (!path || j < 0 || j >= f->n) return false;
	return holds(path, f->p[j].to, NULL) || holds(f->p[j].to, path, NULL);
}

bool movedfold_fills(const struct movedfold *f, int j, int i)
{
	return i >= 0 && i < f->n && movedfold_fills_path(f, j, f->p[i].from);
}

bool movedfold_filled(const struct movedfold *f, int i)
{
	int j;

	for (j = 0; j < f->n; j++)
		if (movedfold_fills(f, j, i)) return true;
	return false;
}

bool movedfold_carries(const struct movedfold *f, int k, int i)
{
	const char *rest;

	return i >= 0 && i < f->n && k >= 0 && k < f->n && k != i && holds(f->p[k].from, f->p[i].from, &rest) && rest[0];
}

bool movedfold_shield(struct movedfold *f, int i)
{
	char *here;

	if (i < 0 || i >= f->n || !(here = joined(f->p[i].from, ""))) return false;
	free(f->p[i].to);
	f->p[i].to = here;
	return true;
}

void movedfold_drop(struct movedfold *f, int i)
{
	if (i >= 0 && i < f->n) drop(f, i);
}

int movedfold_part(const struct movedfold *f, int at)
{
	int n = 0, g;

	while (at + n < f->n) {
		for (g = 1; at + n + g < f->n && f->p[at + n + g].group == f->p[at + n].group; g++) {}
		if (n && n + g > MOVEDFOLD_PART) break;
		n += g;
		if (n >= MOVEDFOLD_PART) break;
	}
	return n;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* See pathrows.h. */
#include "pathrows.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mp4moved.h"

const char *const PATHROWS_PLACES[] = {
	"book.", "bookspeed.", "bookwhen.", VIDKEY_PLACE, VIDKEY_SEEN, VIDKEY_DELAY, "videospeed.", NULL,
};

typedef struct { char *key, *val, *to; } row_was;
typedef struct { row_was *row; int n, cap; bool ok; } rows_was;

static bool row_keep(const char *key, const char *value, void *ctx)
{
	rows_was *w = ctx;

	if (w->n == w->cap) {
		const int cap = w->cap ? w->cap * 2 : 64;
		row_was *more = realloc(w->row, (size_t)cap * sizeof *more);

		if (!more) { w->ok = false; return false; }
		w->row = more;
		w->cap = cap;
	}
	w->row[w->n] = (row_was){ strdup(key), strdup(value ? value : ""), NULL };
	if (!w->row[w->n].key || !w->row[w->n].val) { free(w->row[w->n].key); free(w->row[w->n].val); w->ok = false; return false; }
	w->n++;
	return true;
}

bool pathrows_moved(db *d, const char *card, const char *kind, const pm_pair *p, int n)
{
	char now[PM_PATH], key[PM_PATH + 32];
	const size_t kl = strlen(kind);
	rows_was w = { .ok = true };
	bool again, any = false;
	int i, k;

	db_each_prefix(d, kind, row_keep, &w);
	for (i = 0; i < w.n && w.ok; i++)
		if (mp4moved_rel(card, p, n, w.row[i].key + kl, now, sizeof now) == 1 &&
		    snprintf(key, sizeof key, "%s%s", kind, now) < (int)sizeof key && !(w.row[i].to = strdup(key)))
			w.ok = false;
	/* A row that stays where another is to go keeps its key, and so does
	 * the one that was to go there; that one stays then too, for the next */
	do {
		again = false;
		for (i = 0; i < w.n; i++) {
			if (!w.row[i].to) continue;
			for (k = 0; k < w.n; k++)
				if (k != i && !strcmp(w.row[k].to ? w.row[k].to : w.row[k].key, w.row[i].to) && (!w.row[k].to || k < i)) break;
			if (k < w.n) { free(w.row[i].to); w.row[i].to = NULL; again = true; }
		}
	} while (again);
	for (i = 0; i < w.n; i++) any = any || w.row[i].to;
	if (w.ok && any) {
		/* Every new key first, and an old key only once they are all in:
		 * a write that fails leaves each row at one key at the least, and
		 * the go is said again. An old key that is another row's new key
		 * (a swap, a chain) has that row's value by then, and stays. */
		const bool one = db_begin(d);

		for (i = 0; i < w.n && w.ok; i++)
			if (w.row[i].to) w.ok = db_set_str(d, w.row[i].to, w.row[i].val);
		for (i = 0; i < w.n && w.ok; i++) {
			if (!w.row[i].to) continue;
			for (k = 0; k < w.n; k++)
				if (w.row[k].to && !strcmp(w.row[k].to, w.row[i].key)) break;
			if (k == w.n) w.ok = db_del(d, w.row[i].key);
		}
		if (one && !db_commit(d)) w.ok = false;
	}
	for (i = 0; i < w.n; i++) { free(w.row[i].key); free(w.row[i].val); free(w.row[i].to); }
	free(w.row);
	return w.ok;
}

bool pathrows_removed(db *d, const char *card, const char *kind, const char *const *gone, int n)
{
	char abs[PM_PATH];
	const size_t kl = strlen(kind);
	rows_was w = { .ok = true };
	int i;

	db_each_prefix(d, kind, row_keep, &w);
	for (i = 0; i < w.n; i++) {
		if (snprintf(abs, sizeof abs, "%s/%s", card, w.row[i].key + kl) < (int)sizeof abs && pm_in(gone, n, abs) &&
		    !db_del(d, w.row[i].key))
			w.ok = false;
		free(w.row[i].key);
		free(w.row[i].val);
	}
	free(w.row);
	return w.ok;
}

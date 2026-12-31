/* SPDX-License-Identifier: MIT */
/* dir.c: a folder read into a list and sorted, the search under a folder,
 * and the count of what a folder holds.
 *
 * A link is listed by what it is, a link, and never gone through: the
 * engine leaves one where it is, and so does the list. */
#include "files.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

void entries_free(entries *l)
{
	for (int i = 0; i < l->n; i++) free(l->e[i].where);
	free(l->e);
	l->e = NULL;
	l->n = 0;
}

void place_dir(files *f, const place *p, char *out, size_t room)
{
	const int n = p->zip >= 0 ? p->zip : p->n;
	const char *card = cards_path(f->app, p->card);
	/* A card that is gone has no folder: a path nothing is at */
	size_t at = (size_t)snprintf(out, room, "%s", card ? card : "/.no-card");

	for (int i = 0; i < n && at < room; i++) at += (size_t)snprintf(out + at, room - at, "/%s", p->part[i]);
}

bool place_zip(files *f, const place *p, char *out, size_t room)
{
	size_t at;

	if (p->zip < 0) return false;
	place_dir(f, p, out, room);
	at = strlen(out);
	if (at < room) snprintf(out + at, room - at, "/%s", p->part[p->zip]);
	return true;
}

void place_inner(const place *p, char *out, size_t room)
{
	size_t at = 0;

	if (room) out[0] = '\0';
	for (int i = p->zip + 1; p->zip >= 0 && i < p->n && at < room; i++)
		at += (size_t)snprintf(out + at, room - at, "%s%s", at ? "/" : "", p->part[i]);
}

static bool grow(entries *l, int *room)
{
	entry *more;

	if (l->n < *room) return true;
	*room = *room ? *room * 2 : 64;
	if (!(more = realloc(l->e, (size_t)*room * sizeof *more))) return false;
	l->e = more;
	return true;
}

/* One entry of the folder `dir`, as the list has it; false where it is
 * not shown */
static bool entry_of(zy_app *app, const char *dir, const char *name, const place *p, bool hidden, bool pinned, entry *e)
{
	char path[PATH_ROOM];
	struct stat st;

	if (strlen(name) >= NAME_ROOM || snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path) return false;
	if (lstat(path, &st)) return false;
	if (cards_never(app, p->n == 0, name, S_ISDIR(st.st_mode))) return false;
	if (!hidden && cards_hidden(app, p->n == 0, name)) return false;
	memset(e, 0, sizeof *e);
	snprintf(e->name, sizeof e->name, "%s", name);
	e->folder = S_ISDIR(st.st_mode);
	e->bytes = e->folder ? 0 : st.st_size;
	e->when = st.st_mtime;
	e->what = kind_of(name);
	if (e->folder) {
		e->what.k = K_FOLDER;
		/* Kept: one the system does not let be written into, one in a
		 * folder the system keeps (it cannot be renamed or removed
		 * there; but a card's top, where the system does that for an
		 * app), or one of ZyperOS's by its name */
		e->kept = (pinned && p->n) || cards_locked(path) || (!p->n && cards_own(app, name)) ? KEPT_SYSTEM : KEPT_NO;
	}
	art_wear(app, e, p->card, path);
	return true;
}

/* The next entry of `d`, which is the folder `dir`. NULL at its end with
 * errno 0, and with errno where the card stopped before the end. */
static struct dirent *next_entry(DIR *d, const char *dir)
{
	errno = 0;
	if (files_hooks && files_hooks->read && files_hooks->read(files_hooks->ctx, dir)) return NULL;
	return readdir(d);
}

bool dir_read(files *f, const char *dir, const place *p, bool hidden, entries *out)
{
	DIR *d = opendir(dir);
	const bool pinned = cards_locked(dir);
	struct dirent *de;
	int room = 0, sys;

	out->e = NULL;
	out->n = 0;
	if (!d) return false;
	while ((de = next_entry(d, dir))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
		if (!grow(out, &room)) {
			errno = ENOMEM;
			break;
		}
		if (entry_of(f ? f->app : NULL, dir, de->d_name, p, hidden, pinned, &out->e[out->n])) out->n++;
	}
	/* The loop ended at the folder's end, or before it */
	sys = errno;
	closedir(d);
	errno = sys;
	return !sys;
}

char **dir_paths(const char *dir, int *n, bool *unread)
{
	char **paths = NULL, **more, path[PATH_ROOM];
	DIR *d = opendir(dir);
	struct dirent *e;

	*n = 0;
	*unread = !d;
	if (!d) return NULL;
	while ((e = next_entry(d, dir))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (!strncmp(e->d_name, FOP_PART_PREFIX, strlen(FOP_PART_PREFIX))) continue;
		*unread = true;
		if (snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path) break;
		if (!(more = realloc(paths, (size_t)(*n + 1) * sizeof *paths))) break;
		paths = more;
		if (!(paths[*n] = strdup(path))) break;
		++*n;
		*unread = false;
	}
	if (!e && errno) *unread = true;
	closedir(d);
	return paths;
}

/* ---- The order ---- */

static files *sorting;
static int    sort_by;

static int by_order(const void *a, const void *b)
{
	const entry *x = a, *y = b;
	char lx[96], ly[96];
	int c = 0;

	/* Folders first, whatever the order */
	if (x->folder != y->folder) return x->folder ? -1 : 1;
	switch (sort_by) {
	case SORT_SIZE:
		/* The largest first; a folder's size is not known until it is counted */
		if (x->bytes != y->bytes) return x->bytes > y->bytes ? -1 : 1;
		break;
	case SORT_DATE:
		/* The newest first */
		if (x->when != y->when) return x->when > y->when ? -1 : 1;
		break;
	case SORT_KIND:
		kind_label(sorting, x->name, x->folder, x->kept, lx, sizeof lx);
		kind_label(sorting, y->name, y->folder, y->kept, ly, sizeof ly);
		c = strcmp(lx, ly);
		break;
	default:
		break;
	}
	return c ? c : name_cmp(x->name, y->name);
}

void entries_sort(files *f, entries *l, int sort)
{
	sorting = f;
	sort_by = sort;
	if (l->n > 1) qsort(l->e, (size_t)l->n, sizeof *l->e, by_order);
}

/* ---- The search ---- */

struct search {
	files      *f;
	const char *words;
	bool        hidden;
	int         most, room;
	entries    *out;
};

/* `p` is the place of `dir`; `rel` is that folder under the card's top */
static void search_in(struct search *s, const char *dir, place *p, const char *rel)
{
	entries here;

	if (s->out->n >= s->most) return;
	/* What a folder gives before the card stops in it is looked at too */
	dir_read(s->f, dir, p, s->hidden, &here);
	entries_sort(s->f, &here, SORT_NAME);
	for (int i = 0; i < here.n && s->out->n < s->most; i++) {
		entry *e = &here.e[i];

		if (has_words(e->name, s->words) && grow(s->out, &s->room)) {
			entry *hit = &s->out->e[s->out->n];

			*hit = *e;
			if ((hit->where = strdup(rel))) s->out->n++;
		}
		if (e->folder && p->n < DEPTH) {
			char sub[PATH_ROOM], subrel[PATH_ROOM];

			if (snprintf(sub, sizeof sub, "%s/%s", dir, e->name) >= (int)sizeof sub) continue;
			if (snprintf(subrel, sizeof subrel, "%s%s%s", rel, *rel ? "/" : "", e->name) >= (int)sizeof subrel) continue;
			snprintf(p->part[p->n], sizeof p->part[p->n], "%s", e->name);
			p->n++;
			search_in(s, sub, p, subrel);
			p->n--;
		}
	}
	entries_free(&here);
}

bool dir_search(files *f, const char *dir, const place *p, bool hidden, const char *words, int most, entries *out)
{
	struct search s = { f, words, hidden, most, 0, out };
	char rel[PATH_ROOM] = "";
	size_t at = 0;
	place *walk = malloc(sizeof *walk);

	out->e = NULL;
	out->n = 0;
	if (!walk) return false;
	*walk = *p;
	for (int i = 0; i < p->n && at < sizeof rel; i++)
		at += (size_t)snprintf(rel + at, sizeof rel - at, "%s%s", at ? "/" : "", p->part[i]);
	search_in(&s, dir, walk, rel);
	free(walk);
	return true;
}

/* ---- The count ---- */

bool dir_count(const char *path, long *count, long long *bytes, atomic_bool *stop, long most)
{
	struct dirent *de;
	struct stat st;
	bool ok = true;
	DIR *d;

	if (stop && atomic_load(stop)) return false;
	if (lstat(path, &st)) return true;
	if (S_ISREG(st.st_mode)) *bytes += st.st_size;
	if (!S_ISDIR(st.st_mode)) return true;
	if (!(d = opendir(path))) return true;
	while (ok && (de = readdir(d))) {
		char child[PATH_ROOM];

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
		/* What a dead job left is no entry of the folder */
		if (!strncmp(de->d_name, FOP_PART_PREFIX, strlen(FOP_PART_PREFIX)) || fop_kept(de->d_name)) continue;
		if (snprintf(child, sizeof child, "%s/%s", path, de->d_name) >= (int)sizeof child) continue;
		++*count;
		if (most && *count > most) ok = false;
		else ok = dir_count(child, count, bytes, stop, most);
	}
	closedir(d);
	return ok;
}

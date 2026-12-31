/* SPDX-License-Identifier: GPL-3.0-only */
/* The files a game's core keeps itself, on Two Saves (src/coresave.h) */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "coresave.h"
#include "syncfolders.h"

/* The core each system's games run on (config/systems.cfg) and its folder;
 * `whole`: it names its files after the game's file with its ending on */
static const struct { const char *tag, *core; bool whole; } SYSTEMS[] = {
	{ "ARCADE", "fbneo", false },       { "NEOGEO", "fbneo", false }, { "MAME", "mame2003-plus", false },
	{ "NAOMI", "reicast", true },       { "AW", "reicast", true },    { "OPENBOR", "openbor", false },
};

/* A pick ended by Sync's thread as it starts, and one made at a game's start */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

static bool save_of(const char *tag, const char *file, const char *stem, saveone *s)
{
	const char *slash = file ? strrchr(file, '/') : NULL;
	size_t i;

	for (i = 0; tag && i < sizeof SYSTEMS / sizeof SYSTEMS[0]; i++)
		if (!strcmp(tag, SYSTEMS[i].tag))
			return saveone_named(SYSTEMS[i].core, SYSTEMS[i].whole ? (slash ? slash + 1 : file) : stem, s);
	return false;
}

static bool root_of(const char *saves, const saveone *s, char *out, size_t n)
{
	return snprintf(out, n, "%s/%s", saves, saveone_core(s)) < (int)n;
}

static syncconfl_mark mark_of(const char *root, const char *rel)
{
	char p[1800];
	struct stat st;

	if (!*rel || snprintf(p, sizeof p, "%s/%s", root, rel) >= (int)sizeof p || stat(p, &st)) return (syncconfl_mark){ -1, 0 };
	return (syncconfl_mark){ (long long)st.st_size, st.st_mtime };
}

static bool version_of(const char *root, const saveone *s, const saveone_files *f, int v, coresave_version *out)
{
	int i;

	memset(out, 0, sizeof *out);
	if (f->n > CORESAVE_FILES) return false;
	out->files.save = *s;
	snprintf(out->by, sizeof out->by, "%s", f->side[v]);
	for (i = 0; i < f->n; i++) {
		syncconfl_mark a = mark_of(root, f->f[i].rel), b = mark_of(root, f->f[i].copy);

		snprintf(out->files.f[i].rel, sizeof out->files.f[i].rel, "%s", f->f[i].rel);
		snprintf(out->files.f[i].keep, sizeof out->files.f[i].keep, "%s", saveone_in(f, i, v));
		out->files.f[i].is = mark_of(root, out->files.f[i].keep);
		if (f->f[i].copy[0] && out->files.f[i].is.mtime > out->when) out->when = out->files.f[i].is.mtime;
		out->files.bytes += (a.size > 0 ? a.size : 0) + (b.size > 0 ? b.size : 0);
	}
	out->files.n = f->n;
	out->asks = saveone_asks(f);
	return true;
}

int coresave_find(const char *saves, const char *tag, const char *file, const char *stem,
                  const syncconfl_session *s, int ns, coresave_version out[2])
{
	saveone_files *f;
	saveone one;
	char root[1200];
	int r = 0;

	memset(out, 0, 2 * sizeof *out);
	if (!save_of(tag, file, stem, &one) || !root_of(saves, &one, root, sizeof root) || !(f = malloc(sizeof *f))) return 0;
	pthread_mutex_lock(&mu);
	if (!saveone_end(root)) {
		r = saveone_left(root, &one) ? -1 : 1;
		if (r > 0) fprintf(stderr, "sync: %s: a pick of another game's files could not be ended\n", saveone_core(&one));
	} else if (saveone_read(root, &one, s, ns, f) && f->copies)
		r = f->known && version_of(root, &one, f, 0, &out[0]) && version_of(root, &one, f, 1, &out[1]) ? 2 : 1;
	pthread_mutex_unlock(&mu);
	free(f);
	return r;
}

/* The files of `c` as they are: under the names they had at the question, or
 * (`taken`) each under its own */
static bool are(const char *saves, const coresave *c, bool taken)
{
	char root[1200];
	int i;

	if (!c->n) return true;
	if (!root_of(saves, &c->save, root, sizeof root)) return false;
	for (i = 0; i < c->n; i++)
		if (!syncconfl_is(root, taken ? c->f[i].rel : c->f[i].keep, &c->f[i].is)) return false;
	return true;
}

bool coresave_there(const char *saves, const coresave *c) { return are(saves, c, false); }
bool coresave_is(const char *saves, const coresave *c) { return are(saves, c, true); }

/* Whether version `v` of the files there are now has each name `c` had at the
 * question */
static bool is_version(const coresave *c, const saveone_files *f, int v)
{
	int i;

	if (f->n != c->n) return false;
	for (i = 0; i < f->n; i++)
		if (strcmp(f->f[i].rel, c->f[i].rel) || strcmp(saveone_in(f, i, v), c->f[i].keep)) return false;
	return true;
}

bool coresave_take(const char *saves, const coresave *c)
{
	saveone_files *f;
	char root[1200];
	int v;
	bool ok = false;

	if (!c->n) return true;
	if (!root_of(saves, &c->save, root, sizeof root) || !(f = malloc(sizeof *f))) return false;
	pthread_mutex_lock(&mu);
	if (coresave_there(saves, c) && saveone_read(root, &c->save, NULL, 0, f) && f->known) {
		for (v = 0; v < 2 && !is_version(c, f, v); v++) { }
		ok = v < 2 && saveone_take(root, &c->save, f, v);
	}
	pthread_mutex_unlock(&mu);
	free(f);
	return ok;
}

void coresave_end(const char *saves)
{
	char root[1200];
	int i;

	pthread_mutex_lock(&mu);
	for (i = 0; SYNCFOLDERS_CORE_DIRS[i]; i++)
		if (snprintf(root, sizeof root, "%s/%s", saves, SYNCFOLDERS_CORE_DIRS[i]) < (int)sizeof root && !saveone_end(root))
			fprintf(stderr, "sync: %s: a pick made before could not be ended\n", SYNCFOLDERS_CORE_DIRS[i]);
	pthread_mutex_unlock(&mu);
}

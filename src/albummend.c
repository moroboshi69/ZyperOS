/* SPDX-License-Identifier: GPL-3.0-only */
/* See albummend.h. */
#include "albummend.h"
#include "album.h"
#include "recleft.h"
#include "recname.h"
#include "recnone.h"
#include "recproto.h"
#include "shotname.h"
#include "spawn.h"
#include "vidstill.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define NOT_RUN 127                    /* spawn_child's, for one that did not start */
#define STOP_MS 2000                   /* the most a game's start waits */
#define ROOM  (8ull * 1024 * 1024)     /* the cover, and some more than the index */

typedef struct { char **at; int n, cap; } names;

static struct {
	pthread_mutex_t mu;
	pthread_t th;
	bool on, over, stop;               /* a thread there is; it is through; it is to end */
	pid_t pid;                         /* the zyrec it waits for, 0 for none */
	char card[1024];
	pthread_cond_t end;                /* `over` came */
	names done, said;                  /* tried to an end in this run; and named, or given up */
	names were;                        /* said's, as each was called before */
	names owed;                        /* in hand as the card was pulled */
	names full;                        /* waiting for room, each told once */
	int full_told;
} g = { .mu = PTHREAD_MUTEX_INITIALIZER, .end = PTHREAD_COND_INITIALIZER };

static bool names_add(names *l, const char *s)
{
	if (l->n == l->cap) {
		char **b = realloc(l->at, (size_t)(l->cap + 16) * sizeof *b);

		if (!b) return false;
		l->at = b;
		l->cap += 16;
	}
	if (!(l->at[l->n] = strdup(s))) return false;
	l->n++;
	return true;
}

static bool names_has(const names *l, const char *s)
{
	for (int i = 0; i < l->n; i++)
		if (!strcmp(l->at[i], s)) return true;
	return false;
}

static bool names_drop(names *l, const char *s)
{
	for (int i = 0; i < l->n; i++)
		if (!strcmp(l->at[i], s)) {
			free(l->at[i]);
			l->at[i] = l->at[--l->n];
			return true;
		}
	return false;
}

static bool stopped(void)
{
	bool is;

	pthread_mutex_lock(&g.mu);
	is = g.stop;
	pthread_mutex_unlock(&g.mu);
	return is;
}

/* zyrec's word on the recording `full` (src/zyrec/cut.h), -1 where it crashed,
 * NOT_RUN where it never began. No limit to its time: nobody waits for it but this thread. */
static int finish(const char *zyrec, const char *full)
{
	char *argv[] = { (char *)(uintptr_t)zyrec, "--finish", (char *)(uintptr_t)full, NULL };
	const struct timespec nap = { 0, 50 * 1000 * 1000 };
	int st = 0;
	pid_t pid;

	pthread_mutex_lock(&g.mu);
	pid = g.stop ? -1 : (pid_t)spawn_child(argv);
	g.pid = pid > 0 ? pid : 0;
	pthread_mutex_unlock(&g.mu);
	if (pid <= 0) return NOT_RUN;
	for (;;) {
		pid_t k;

		/* Asked under the lock: a number that is given back is another's */
		pthread_mutex_lock(&g.mu);
		k = waitpid(pid, &st, WNOHANG);
		if (k == pid || (k < 0 && errno != EINTR)) {
			g.pid = 0;
			pthread_mutex_unlock(&g.mu);
			return k == pid && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
		}
		pthread_mutex_unlock(&g.mu);
		nanosleep(&nap, NULL);
	}
}

/* ---- one of them --------------------------------------------------------- */

/* Through for this run; named; given up; not come to; and no room on the card */
typedef enum { M_OVER, M_WHOLE, M_LOST, M_LATER, M_ROOM } mend_is;

/* Whether `rel` was in hand as the card was pulled, once */
static bool owed(const char *rel)
{
	bool is;

	pthread_mutex_lock(&g.mu);
	is = names_drop(&g.owed, rel);
	pthread_mutex_unlock(&g.mu);
	return is;
}

static mend_is give_up(int dir, const char *left)
{
	return recleft_put(dir, left, RECLEFT_NEVER) ? M_LOST : M_OVER;
}

/* 1 for a video that is whole, 0 for one that is not, -1 where that cannot be
 * read: no reason to give it up, nor for more */
static int is_whole(int fd)
{
	const int d = dup(fd);
	FILE *f = d >= 0 ? fdopen(d, "rb") : NULL;
	vidstill v;
	int is;

	if (!f) {
		if (d >= 0) close(d);
		return -1;
	}
	rewind(f);
	is = vidstill_read(f, &v) ? 1 : ferror(f) ? -1 : 0;
	fclose(f);
	return is;
}

static bool room_for(int dir, off_t list)
{
	struct statvfs v;

	return fstatvfs(dir, &v) != 0 || (unsigned long long)v.f_bavail * v.f_frsize > 2ull * (unsigned long long)list + ROOM;
}

/* A name for the recording `to` that no file has, whole or cut short: its own,
 * or a second later, and so on. The clock of a handheld that lost it says the
 * same time twice. */
static bool name_free(int dir, char *to, size_t cap)
{
	char game[256], at[260];
	struct stat st;
	long when;

	for (int i = 0; i < 3600; i++) {
		snprintf(at, sizeof at, ".%s%s", to, RECP_PART);
		if (fstatat(dir, to, &st, AT_SYMLINK_NOFOLLOW) != 0 && errno == ENOENT &&
		    (!i || (fstatat(dir, at, &st, AT_SYMLINK_NOFOLLOW) != 0 && errno == ENOENT)))
			return true;
		if (!shot_parse(to, game, sizeof game, &when) || !shot_file_name(game, when + 1, at, sizeof at)) return false;
		/* A video's, where shot_file_name gives a picture's */
		snprintf(to, cap, "%.*s.mp4", (int)(strlen(at) - 4), at);
	}
	return false;
}

/* A try that ended with no word on the recording: it read the card and could
 * not, or it crashed, which count, or the card went or is full, which do not. */
static mend_is no_word(int dir, const char *name, const char *left, const char *rel, char was, off_t list)
{
	struct stat st;
	char c = recleft_get(dir, left);

	/* Written again as it is: a card that was pulled takes nothing */
	if (!c || fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) != 0 || (c != '0' && !recleft_put(dir, left, c))) {
		pthread_mutex_lock(&g.mu);
		if (!names_has(&g.owed, rel)) names_add(&g.owed, rel);
		pthread_mutex_unlock(&g.mu);
		return M_LATER;
	}
	if (!room_for(dir, list)) {
		recleft_put(dir, left, was);
		return M_ROOM;
	}
	return c == RECLEFT_NEVER ? M_LOST : M_OVER;
}

/* The one `name` in the folder `dir`, which is `path`. Its lock is held but
 * while zyrec has it; one somebody else has is still being written, as a game's
 * recording goes on while the launcher starts again. */
static mend_is mend_in(int dir, const char *path, const char *rel, const char *name, char *to, size_t cap)
{
	const size_t n = strlen(name), e = sizeof RECP_PART - 1;
	char list[256], left[256], full[1536], zyrec[1200], was;
	struct stat is, ls, st;
	bool whole = false, gone = false, named = false, listed;
	mend_is r = M_OVER;
	int fd, rc = 0, none;

	_Static_assert(sizeof RECP_PART == sizeof RECP_LIST && sizeof RECP_PART == sizeof RECP_LEFT, "one length for all");
	if (n >= sizeof list || n - e - 1 >= cap) return M_OVER;
	snprintf(list, sizeof list, "%.*s%s", (int)(n - e), name, RECP_LIST);
	snprintf(left, sizeof left, "%.*s%s", (int)(n - e), name, RECP_LEFT);
	if (strcmp(name + n - e, RECP_PART) != 0) {
		/* What was beside one that is there no more */
		snprintf(full, sizeof full, "%.*s%s", (int)(n - e), name, RECP_PART);
		if (fstatat(dir, full, &st, AT_SYMLINK_NOFOLLOW) != 0 && errno == ENOENT) unlinkat(dir, name, 0);
		return M_OVER;
	}
	if ((fd = openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW)) < 0) return M_OVER;
	if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
		close(fd);
		return M_LATER;
	}
	was = recleft_get(dir, left);
	if (owed(rel) && was && was != '0') {
		/* The try that the pulled card has the count of */
		was = was == RECLEFT_NEVER ? '0' + RECLEFT_TRIES - 1 : (char)(was - 1);
		recleft_put(dir, left, was);
	}
	if (!was || was == RECLEFT_NEVER || fstat(fd, &is) != 0) goto out;
	listed = fstatat(dir, list, &ls, AT_SYMLINK_NOFOLLOW) == 0;
	if (!listed && errno != ENOENT) goto out;
	if (!listed) {
		/* Whole, and cut between its list's end and its name; or nothing says
		 * what is in it */
		const int is_one = is_whole(fd);

		whole = is_one == 1;
		if (!is_one) {
			none = recnone(fd);
			gone = none == 1;
			if (!none) r = give_up(dir, left);
		}
	} else {
		snprintf(zyrec, sizeof zyrec, "%s/ZyperOS/zyrec", g.card);
		if (snprintf(full, sizeof full, "%s/%s", path, name) >= (int)sizeof full || access(zyrec, X_OK) != 0) goto out;
		if (!room_for(dir, ls.st_size)) {
			r = M_ROOM;
			goto out;
		}
		/* zyrec takes the lock itself, and writes the count (src/recleft.h) */
		flock(fd, LOCK_UN);
		rc = finish(zyrec, full);
		if (stopped()) {
			recleft_put(dir, left, was);
			r = M_LATER;
			goto out;
		}
		if (rc == NOT_RUN) goto out;
		if (flock(fd, LOCK_EX | LOCK_NB) != 0 || rc == 3) {
			r = M_LATER;
			goto out;
		}
		const int is_one = rc == 0 ? is_whole(fd) : 0;

		whole = is_one == 1;
		/* Its word, and a look of one's own */
		none = rc == 1 ? recnone(fd) : 0;
		gone = none == 1;
		if (rc == 4 || (rc == 1 && !none)) r = give_up(dir, left);
		else if (rc == 0 && !is_one) r = recleft_put(dir, left, recleft_next(was)) && recleft_next(was) == RECLEFT_NEVER ? M_LOST : M_OVER;
		else if (!whole && !gone) r = no_word(dir, name, left, rel, was, ls.st_size);
		fprintf(stderr, "album: %s: %s\n", full, whole ? "made whole" : gone ? "nothing in it" : r == M_LOST ?
		        "cannot be made whole, and is kept as it is" : "not made whole now, and kept as it is");
	}
	snprintf(to, cap, "%.*s", (int)(n - e - 1), name + 1);
	/* An empty file by its own name is what a cut inside recname_give left:
	 * whoever else would give that name needs the lock that is held here */
	if (whole && fstatat(dir, to, &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(st.st_mode) && !st.st_size)
		named = renameat(dir, name, dir, to) == 0;
	/* Never over any other, also one that came by the name just now */
	while (whole && !named && name_free(dir, to, cap))
		if (!(named = recname_give(dir, name, to)) && errno != EEXIST) break;
	if (named) {
		(void)fsync(dir);
		r = M_WHOLE;
	} else if (!whole && gone) {
		unlinkat(dir, name, 0);
	} else {
		gone = false;
	}
	if (gone || r == M_WHOLE) {
		unlinkat(dir, list, 0);
		unlinkat(dir, left, 0);
	}
out:
	close(fd);
	return r;
}

static void *run(void *arg)
{
	char rel[600], path[1700], to[256];

	(void)arg;
	while (!stopped() && alb_left(rel, sizeof rel)) {
		char *name = strrchr(rel, '/');
		bool had, told;
		mend_is r;
		int dir;

		pthread_mutex_lock(&g.mu);
		had = names_has(&g.done, rel);
		pthread_mutex_unlock(&g.mu);
		if (had || !name) continue;
		snprintf(path, sizeof path, "%s/%.*s", g.card, (int)(name - rel), rel);
		if ((dir = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) continue;
		r = mend_in(dir, path, rel, name + 1, to, sizeof to);
		close(dir);
		if (r == M_LATER) {
			/* Taken away from it, not left to who has it */
			if (stopped()) alb_left_back(rel);
			continue;
		}
		pthread_mutex_lock(&g.mu);
		if (r == M_ROOM) {
			/* Come to again by the next look: there may be room by then */
			if (!names_has(&g.full, rel)) {
				fprintf(stderr, "album: %s waits for room on the card\n", rel);
				names_add(&g.full, rel);
			}
			pthread_mutex_unlock(&g.mu);
			continue;
		}
		names_drop(&g.full, rel);
		if (g.full_told > g.full.n) g.full_told = g.full.n;
		names_add(&g.done, rel);
		told = (r == M_WHOLE || r == M_LOST) && names_add(&g.were, rel);
		if (r == M_WHOLE) snprintf(name + 1, sizeof rel - (size_t)(name + 1 - rel), "%s", to);
		if (told && !names_add(&g.said, rel)) names_drop(&g.were, rel);
		pthread_mutex_unlock(&g.mu);
	}
	pthread_mutex_lock(&g.mu);
	g.over = true;
	pthread_cond_signal(&g.end);
	pthread_mutex_unlock(&g.mu);
	return NULL;
}

/* ---- the frame's side ---------------------------------------------------- */

void albmend_go(const char *card)
{
	bool over;

	if (!alb_left_any()) return;
	pthread_mutex_lock(&g.mu);
	over = g.over;
	pthread_mutex_unlock(&g.mu);
	if (g.on) {
		if (!over) return;
		pthread_join(g.th, NULL);
	}
	g.on = g.over = g.stop = false;
	snprintf(g.card, sizeof g.card, "%s", card);
	g.on = pthread_create(&g.th, NULL, run, NULL) == 0;
}

bool albmend_busy(void)
{
	bool is;

	pthread_mutex_lock(&g.mu);
	is = g.on && !g.over;
	pthread_mutex_unlock(&g.mu);
	return is;
}

int albmend_count(void)
{
	int n;

	pthread_mutex_lock(&g.mu);
	n = g.said.n;
	pthread_mutex_unlock(&g.mu);
	return n;
}

bool albmend_next(int *seen, char *rel, size_t n)
{
	bool is = false;

	pthread_mutex_lock(&g.mu);
	if (*seen < g.said.n) is = snprintf(rel, n, "%s", g.said.at[(*seen)++]) < (int)n;
	pthread_mutex_unlock(&g.mu);
	return is;
}

bool albmend_was(int at, char *rel, size_t n)
{
	bool is = false;

	pthread_mutex_lock(&g.mu);
	if (at >= 0 && at < g.said.n) is = snprintf(rel, n, "%s", g.were.at[at]) < (int)n;
	pthread_mutex_unlock(&g.mu);
	return is;
}

bool albmend_waits(const char *rel)
{
	bool is;

	pthread_mutex_lock(&g.mu);
	is = names_has(&g.full, rel);
	pthread_mutex_unlock(&g.mu);
	return is;
}

bool albmend_full(char *rel, size_t n)
{
	bool is = false;

	pthread_mutex_lock(&g.mu);
	if (g.full_told < g.full.n) is = snprintf(rel, n, "%s", g.full.at[g.full_told++]) < (int)n;
	pthread_mutex_unlock(&g.mu);
	return is;
}

bool albmend_again(const char *card, const char *rel)
{
	const size_t n = strlen(rel), e = sizeof RECP_PART - 1;
	char left[1700];

	if (n <= e || snprintf(left, sizeof left, "%s/%.*s%s", card, (int)(n - e), rel, RECP_LEFT) >= (int)sizeof left ||
	    !recleft_put(AT_FDCWD, left, '0' + RECLEFT_TRIES - 1))
		return false;
	pthread_mutex_lock(&g.mu);
	names_drop(&g.done, rel);
	pthread_mutex_unlock(&g.mu);
	alb_left_back(rel);
	albmend_go(card);
	return true;
}

void albmend_stop(void)
{
	struct timespec t;
	bool over;

	if (!g.on) return;
	clock_gettime(CLOCK_REALTIME, &t);
	t.tv_sec += STOP_MS / 1000;
	pthread_mutex_lock(&g.mu);
	g.stop = true;
	if (g.pid > 0) kill(g.pid, SIGKILL);
	while (!g.over && pthread_cond_timedwait(&g.end, &g.mu, &t) == 0) { }
	over = g.over;
	pthread_mutex_unlock(&g.mu);
	/* One that waits for the card, which nothing can end: it goes by itself
	 * once the card answers, and does nothing after that */
	if (!over) {
		fprintf(stderr, "album: the card does not answer; not waited for\n");
		return;
	}
	pthread_join(g.th, NULL);
	g.on = false;
}

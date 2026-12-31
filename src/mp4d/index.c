/* SPDX-License-Identifier: GPL-3.0-only */
/* See index.h. */
#include "index.h"

#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#endif

#include "../mp4ext.h"
#include "../mp4index.h"
#include "tags.h"

#define PATH_MAX_ 2048
/* How often the client hears of the run's progress, at most */
#define SAY_EVERY_MS 250

static struct {
	pthread_mutex_t mu;
	pthread_t       th;
	bool            running;       /* the thread is to be joined */
	bool            stop;
	char            card[PATH_MAX_];
	void          (*wake)(void);
	index_status    st;
	unsigned        run;           /* the asker's number (index.h) */
	bool            news, ever;
} X = { .mu = PTHREAD_MUTEX_INITIALIZER };

/* ---- the songs, as the launcher's scan lists them ------------------------- */

typedef struct { char **v; int n, cap; } names;

static bool names_add(names *l, const char *s)
{
	if (l->n == l->cap) {
		int more = l->cap ? l->cap * 2 : 256;
		char **bigger = realloc(l->v, (size_t)more * sizeof *bigger);

		if (!bigger) return false;
		l->v = bigger;
		l->cap = more;
	}
	if (!(l->v[l->n] = strdup(s))) return false;
	l->n++;
	return true;
}

static void names_free(names *l)
{
	int i;

	for (i = 0; i < l->n; i++) free(l->v[i]);
	free(l->v);
	memset(l, 0, sizeof *l);
}

static const char *const AUDIO[] = { MP4_AUDIO_EXTS, NULL };
static const char *const VIDEO[] = { MP4_VIDEO_EXTS, NULL };

static bool ext_in(const char *name, const char *const *list)
{
	const char *dot = strrchr(name, '.');
	int i;

	if (!dot) return false;
	for (i = 0; list[i]; i++)
		if (!strcasecmp(dot + 1, list[i])) return true;
	return false;
}

/* The files of `list` in `dir` (`rel` from the card) into `out`, and its
 * folders into `subs` when asked. A dot name is no content, as on every listing of the
 * card (the Mac's "._" files are dot names). */
static void list_dir(const char *dir, const char *rel, const char *const *list, names *out, names *subs)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	char path[PATH_MAX_];
	struct stat st;

	if (!d) return;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.' || !strcasecmp(e->d_name, "__MACOSX")) continue;
		if (snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path) continue;
		if (stat(path, &st) != 0) continue;
		if (S_ISDIR(st.st_mode)) {
			if (subs) names_add(subs, e->d_name);
		} else if (S_ISREG(st.st_mode) && ext_in(e->d_name, list)) {
			if (snprintf(path, sizeof path, "%s/%s", rel, e->d_name) < (int)sizeof path) names_add(out, path);
		}
	}
	closedir(d);
}

static void list_music(const char *card, names *out)
{
	char root[PATH_MAX_], dir[PATH_MAX_], rel[PATH_MAX_];
	names top = { 0 };
	int i, j;

	snprintf(root, sizeof root, "%s/Music", card);
	{
		names none = { 0 };

		list_dir(root, "Music", AUDIO, &none, &top);   /* loose songs go to Singles first */
		names_free(&none);
	}
	for (i = 0; i < top.n; i++) {
		names sub = { 0 };

		if (snprintf(dir, sizeof dir, "%s/%s", root, top.v[i]) >= (int)sizeof dir) continue;
		snprintf(rel, sizeof rel, "Music/%s", top.v[i]);
		list_dir(dir, rel, AUDIO, out, &sub);
		for (j = 0; j < sub.n; j++) {
			char adir[PATH_MAX_], arel[PATH_MAX_];

			if (snprintf(adir, sizeof adir, "%s/%s", dir, sub.v[j]) >= (int)sizeof adir) continue;
			if (snprintf(arel, sizeof arel, "%s/%s", rel, sub.v[j]) >= (int)sizeof arel) continue;
			list_dir(adir, arel, AUDIO, out, NULL);
		}
		names_free(&sub);
	}
	names_free(&top);
}

/* Every video under `rel`, at any depth as the launcher's scan goes
 * (src/mp4lib.c), INDEX_DEPTH folders at most */
#define INDEX_DEPTH 12

static void list_videos(const char *card, const char *rel, int depth, names *out)
{
	char dir[PATH_MAX_], sub[PATH_MAX_];
	names in = { 0 };
	int i;

	if (snprintf(dir, sizeof dir, "%s/%s", card, rel) >= (int)sizeof dir) return;
	list_dir(dir, rel, VIDEO, out, depth > 0 ? &in : NULL);
	for (i = 0; i < in.n; i++)
		if (snprintf(sub, sizeof sub, "%s/%s", rel, in.v[i]) < (int)sizeof sub)
			list_videos(card, sub, depth - 1, out);
	names_free(&in);
}

/* ---- the run ----------------------------------------------------------------- */

static void behind(void)
{
#ifdef __linux__
	struct sched_param sp = { 0 };

	pthread_setschedparam(pthread_self(), SCHED_IDLE, &sp);
	setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 19);
#ifdef SYS_ioprio_set
	syscall(SYS_ioprio_set, 1 /* IOPRIO_WHO_PROCESS */, (int)syscall(SYS_gettid),
	        (3 << 13) /* IOPRIO_CLASS_IDLE */);
#endif
#endif
}

static unsigned now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

static void tell(int done, int n, int songs, bool end, bool changed)
{
	pthread_mutex_lock(&X.mu);
	X.st = (index_status){ done, n, songs, end, changed, X.st.videos, X.run };
	X.news = X.ever = true;
	pthread_mutex_unlock(&X.mu);
	if (X.wake) X.wake();
}

static bool stopping(void)
{
	bool s;

	pthread_mutex_lock(&X.mu);
	s = X.stop;
	pthread_mutex_unlock(&X.mu);
	return s;
}

/* The videos' index as it stands: into the file, and the launcher told */
static bool videos_save(const char *card, const mi_video *rows, int n)
{
	char file[PATH_MAX_], media[PATH_MAX_];

	snprintf(file, sizeof file, "%s/Videos/" MI_FILE, card);
	snprintf(media, sizeof media, "%s/Videos/.media", card);
	mkdir(media, 0755);
	if (!mi_videos_write(file, rows, n)) return false;
	pthread_mutex_lock(&X.mu);
	X.st.videos++;
	X.news = X.ever = true;
	pthread_mutex_unlock(&X.mu);
	if (X.wake) X.wake();
	return true;
}

/* The videos' index: the same two passes as the songs', and first, since a
 * card has few and the launcher's rows wait for their lengths. Saved on the
 * way too (INDEX_VIDEOS_SAVE_MS): a card of hundreds takes minutes, and its
 * first lengths were not seen, nor kept if the handheld went off, until the
 * last was read. */
static void run_videos(const char *card)
{
	char file[PATH_MAX_], abs[PATH_MAX_];
	mi_videos old;
	mi_video *rows = NULL;
	names all = { 0 }, mine = { 0 };        /* `mine`: the strings of the rows read here */
	int *todo = NULL, ntodo = 0, n = 0, i;
	long long *mtime = NULL;                /* a video to read: its file's time, its line's once read */
	bool unsaved = false;
	unsigned saved = now_ms();

	snprintf(file, sizeof file, "%s/Videos/" MI_FILE, card);
	mi_videos_load(file, &old);
	list_videos(card, "Videos", INDEX_DEPTH, &all);
	rows = calloc((size_t)all.n + 1, sizeof *rows);
	todo = calloc((size_t)all.n + 1, sizeof *todo);
	mtime = calloc((size_t)all.n + 1, sizeof *mtime);
	if (!rows || !todo || !mtime) goto out;

	/* Every video whose line is still the file's keeps it */
	for (i = 0; i < all.n && !stopping(); i++) {
		const mi_video *was = mi_video_find(&old, all.v[i]);
		struct stat st;

		if (snprintf(abs, sizeof abs, "%s/%s", card, all.v[i]) >= (int)sizeof abs || stat(abs, &st) != 0) continue;
		if (was && was->size == (long long)st.st_size && was->mtime == (long long)st.st_mtime) {
			rows[n++] = *was;
			continue;
		}
		/* No time until it is read, so a run stopped before it reads it
		 * the next time */
		rows[n] = (mi_video){ .path = all.v[i], .size = (long long)st.st_size, .codec = "", .sound = "", .subs = "" };
		mtime[ntodo] = (long long)st.st_mtime;
		todo[ntodo++] = n++;
	}
	/* Stopped while it listed the card: the file stays as it was */
	if (stopping()) goto out;
	unsaved = ntodo > 0 || n != old.n;

	for (i = 0; i < ntodo && !stopping(); i++) {
		mi_video *v = &rows[todo[i]];
		const int first = mine.n;
		tags_video t;
		int got;

		snprintf(abs, sizeof abs, "%s/%s", card, v->path);
		/* One that will not open, or has no picture, keeps an empty line,
		 * so it is not tried at every run */
		if ((got = tags_of_video(abs, &t)) > 0 && names_add(&mine, t.codec) && names_add(&mine, t.sound) &&
		    names_add(&mine, t.subs)) {
			v->ms = t.ms;
			v->w = t.w;
			v->h = t.h;
			v->fps_milli = t.fps_milli;
			v->codec = mine.v[first];
			v->sound = mine.v[first + 1];
			v->subs = mine.v[first + 2];
		}
		/* ...but one the card would not give now has no time yet, and the
		 * next run reads it again */
		if (got != -2) v->mtime = mtime[i];
		unsaved = true;
		if (now_ms() - saved < INDEX_VIDEOS_SAVE_MS) continue;
		if (videos_save(card, rows, n)) unsaved = false;
		saved = now_ms();
	}
	if (unsaved) videos_save(card, rows, n);
out:
	free(rows);
	free(todo);
	free(mtime);
	names_free(&all);
	names_free(&mine);
	mi_videos_free(&old);
}

static void *run(void *arg)
{
	char card[PATH_MAX_], file[PATH_MAX_], media[PATH_MAX_], abs[PATH_MAX_];
	mi_index old;
	mi_song *rows = NULL;
	char **mine = NULL;          /* the strings of the rows read here, to free */
	int nmine = 0, capmine = 0;
	names songs = { 0 };
	int *todo = NULL, ntodo = 0, n = 0, i, read = 0;
	long long *mtime = NULL;     /* a song to read: its file's time, its line's once read */
	bool changed = false, cut = false;
	unsigned said = 0, saved = now_ms();
	int got;

	(void)arg;
	behind();
	pthread_mutex_lock(&X.mu);
	snprintf(card, sizeof card, "%s", X.card);
	pthread_mutex_unlock(&X.mu);
	run_videos(card);
	snprintf(file, sizeof file, "%s/Music/" MI_FILE, card);
	snprintf(media, sizeof media, "%s/Music/.media", card);

	mi_load(file, &old);
	list_music(card, &songs);
	rows = calloc((size_t)songs.n + 1, sizeof *rows);
	todo = calloc((size_t)songs.n + 1, sizeof *todo);
	mtime = calloc((size_t)songs.n + 1, sizeof *mtime);
	if (!rows || !todo || !mtime) goto out;

	/* The first pass: every song whose line is still the file's keeps it */
	for (i = 0; i < songs.n && !stopping(); i++) {
		const mi_song *was = mi_find(&old, songs.v[i]);
		struct stat st;

		if (snprintf(abs, sizeof abs, "%s/%s", card, songs.v[i]) >= (int)sizeof abs) continue;
		if (stat(abs, &st) != 0) continue;
		if (was && was->size == (long long)st.st_size && was->mtime == (long long)st.st_mtime) {
			rows[n++] = *was;
		} else {
			/* Its line's time is no file's until it is read, so a run
			 * stopped before it reads it the next time */
			rows[n] = (mi_song){ .path = songs.v[i], .size = (long long)st.st_size,
			                     .title = "", .artist = "", .album_artist = "", .album = "",
			                     .genre = "" };
			mtime[ntodo] = (long long)st.st_mtime;
			todo[ntodo++] = n++;
		}
	}
	if (stopping()) { cut = true; goto out; }
	/* A song gone from the card, or new on it: the file is not the card's */
	if (ntodo > 0 || n != old.n) changed = true;
	tell(0, ntodo, n, false, false);

	/* The second: the others, read */
	for (i = 0; i < ntodo; i++) {
		mi_song *g = &rows[todo[i]];
		tags_song t;
		char *s[5];
		int k;

		/* Stopped halfway: what was read is kept, the rest left for the
		 * next run */
		if (stopping()) { cut = true; break; }
		snprintf(abs, sizeof abs, "%s/%s", card, g->path);
		/* One that will not open keeps its empty line, so it is not tried
		 * at every run; one with no sound in it is a song by its name
		 * only, and plays or fails as it did */
		if ((got = tags_of_song(abs, &t)) > 0) {
			if (nmine + 5 > capmine) {
				int more = capmine ? capmine * 2 : 1024;
				char **bigger = realloc(mine, (size_t)more * sizeof *bigger);

				if (!bigger) break;
				mine = bigger;
				capmine = more;
			}
			s[0] = strdup(t.title); s[1] = strdup(t.artist); s[2] = strdup(t.album_artist);
			s[3] = strdup(t.album); s[4] = strdup(t.genre);
			for (k = 0; k < 5; k++) mine[nmine++] = s[k];
			if (s[0] && s[1] && s[2] && s[3] && s[4]) {
				g->title = s[0]; g->artist = s[1]; g->album_artist = s[2];
				g->album = s[3]; g->genre = s[4];
				g->ms = t.ms;
				g->track = mi_number(t.track);
				g->disc = mi_number(t.disc);
				g->year = mi_year(t.date);
				g->lyrics = t.lyrics ? MI_LYRICS_TAG : MI_LYRICS_NONE;
			}
		}
		/* A file the card would not give now (not one that is no song)
		 * keeps no time, so the next run reads it again */
		if (got != -2) g->mtime = mtime[i];
		read++;
		if (now_ms() - saved >= INDEX_SAVE_MS) {
			mkdir(media, 0755);
			mi_write(file, rows, n);
			saved = now_ms();
		}
		if (now_ms() - said >= SAY_EVERY_MS) {
			said = now_ms();
			tell(read, ntodo, n, false, false);
		}
	}
	if (changed) {
		mkdir(media, 0755);
		changed = mi_write(file, rows, n);
	}
out:
	tell(read, ntodo, n, true, changed && !cut);
	for (i = 0; i < nmine; i++) free(mine[i]);
	free(mine);
	free(rows);
	free(todo);
	free(mtime);
	names_free(&songs);
	mi_free(&old);
	return NULL;
}

void index_stop(void)
{
	bool was;

	pthread_mutex_lock(&X.mu);
	was = X.running;
	X.stop = true;
	pthread_mutex_unlock(&X.mu);
	if (was) pthread_join(X.th, NULL);
	pthread_mutex_lock(&X.mu);
	X.running = false;
	X.stop = false;
	pthread_mutex_unlock(&X.mu);
}

void index_start(const char *card, unsigned asker, void (*wake)(void))
{
	bool same;

	pthread_mutex_lock(&X.mu);
	same = X.running && !X.st.end && !strcmp(X.card, card);
	/* The run under way is this asker's from here: where it stands is said
	 * with the asker's number, as an answer to the asking */
	if (same) {
		X.run = X.st.run = asker;
		X.news = true;
	}
	pthread_mutex_unlock(&X.mu);
	if (same) {
		if (wake) wake();
		return;
	}
	index_stop();
	pthread_mutex_lock(&X.mu);
	snprintf(X.card, sizeof X.card, "%s", card);
	X.wake = wake;
	X.run = asker;
	X.st = (index_status){ .run = asker };
	X.news = false;
	X.ever = true;
	if (pthread_create(&X.th, NULL, run, NULL) == 0) X.running = true;
	else { X.st.end = true; X.news = true; }
	pthread_mutex_unlock(&X.mu);
}

bool index_take(index_status *st, bool all)
{
	bool say;

	pthread_mutex_lock(&X.mu);
	say = X.news || (all && X.ever);
	*st = X.st;
	X.news = false;
	pthread_mutex_unlock(&X.mu);
	return say;
}

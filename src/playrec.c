/* The "playing" record's file, and the one lock on it (src/playrec.h) */
#include "playrec.h"

#include "atomic.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

static pthread_mutex_t g_rec = PTHREAD_MUTEX_INITIALIZER;
static bool g_stale;            /* a removal waits */
static char g_stale_path[1024]; /* ...of this file */

bool playrec_write(const char *path, const char *tag, const char *file)
{
	FILE *f;
	bool ok = false;

	pthread_mutex_lock(&g_rec);
	f = atomic_open(path, 0644);
	if (f) {
		fprintf(f, "%s\n%s\n", tag, file);
		ok = atomic_commit(f, path);
	}
	/* The card refused it (full, or read only): the old record is still
	 * there, and still stale */
	if (ok) g_stale = false;
	pthread_mutex_unlock(&g_rec);
	return ok;
}

void playrec_clear(const char *path)
{
	pthread_mutex_lock(&g_rec);
	g_stale = false;
	remove(path);
	pthread_mutex_unlock(&g_rec);
}

void playrec_stale(const char *path)
{
	pthread_mutex_lock(&g_rec);
	g_stale = snprintf(g_stale_path, sizeof g_stale_path, "%s", path) < (int)sizeof g_stale_path;
	pthread_mutex_unlock(&g_rec);
	/* A path too long to keep: removed here, as before */
	if (!playrec_stale_waits()) playrec_clear(path);
}

void playrec_stale_go(void)
{
	pthread_mutex_lock(&g_rec);
	if (g_stale) {
		g_stale = false;
		remove(g_stale_path);
	}
	pthread_mutex_unlock(&g_rec);
}

void playrec_mark(const char *path, const char *lines)
{
	FILE *f;
	int fd = -1;

	pthread_mutex_lock(&g_rec);
	if (g_stale) {
		/* The start called this record stale: it goes, it is not marked,
		 * or the next start would go back into a game that is not there */
		g_stale = false;
		remove(g_stale_path);
	} else if ((fd = open(path, O_WRONLY | O_APPEND | O_CLOEXEC)) >= 0 && (f = fdopen(fd, "a"))) {
		/* Only a record that is there: none is made here */
		fputs(lines, f);
		fflush(f);
		fsync(fileno(f));
		fclose(f);
	} else if (fd >= 0) {
		close(fd);
	}
	pthread_mutex_unlock(&g_rec);
}

void playrec_mark_clean(const char *path) { playrec_mark(path, "off\n"); }

bool playrec_stale_waits(void)
{
	bool w;

	pthread_mutex_lock(&g_rec);
	w = g_stale;
	pthread_mutex_unlock(&g_rec);
	return w;
}

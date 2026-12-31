/* SPDX-License-Identifier: GPL-3.0-only */
/* The boot screen's words and what goes with them, written on a thread of their own (src/bootwrite.h) */
#include "bootwrite.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "boottheme.h"

typedef struct {
	char file[BOOTTHEME_MAX], line[BOOTTHEME_MAX];
	void (*write)(const char *file, const char *line);
} words;

_Static_assert(sizeof(words) <= BOOTWRITE_MOST, "the words are one of the kinds");

typedef struct {
	union { char b[BOOTWRITE_MOST]; long long whole; void *p; } data;
	size_t n;
	void (*write)(const void *data, size_t n);
	bool waits;
} job;

static const char *const NAME[BOOTWRITE_KINDS] = { "boot brightness", "boot language", "first picture's colors", "boot theme" };

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static job g_next[BOOTWRITE_KINDS];   /* the latest of each */
static bool g_running, g_begun;       /* run() is at work; bootwrite_begin */
/* The start's settings thread hands over as well as the launcher's: one of
 * them at a time begins the thread */
static pthread_mutex_t g_thread_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static bool g_threaded;               /* g_thread is there to be joined */

static unsigned now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

static int waiting(void)
{
	int k = 0;

	while (k < BOOTWRITE_KINDS && !g_next[k].waits) k++;
	return k;
}

static void *run(void *arg)
{
	int k;

	(void)arg;
	pthread_mutex_lock(&g_lock);
	while ((k = waiting()) < BOOTWRITE_KINDS) {
		job j = g_next[k];
		unsigned t0, took;

		g_next[k].waits = false;
		pthread_mutex_unlock(&g_lock);
		t0 = now_ms();
		j.write(j.data.b, j.n);
		took = now_ms() - t0;
		if (took >= 500) fprintf(stderr, "%s: slow: the card took %u ms for it\n", NAME[k], took);
		pthread_mutex_lock(&g_lock);
	}
	g_running = false;
	pthread_mutex_unlock(&g_lock);
	return NULL;
}

/* With g_thread_lock */
static void join(void)
{
	if (g_threaded) pthread_join(g_thread, NULL);
	g_threaded = false;
}

static void put(int kind, const void *data, size_t n, void (*write)(const void *data, size_t n))
{
	bool begin;

	pthread_mutex_lock(&g_lock);
	memcpy(g_next[kind].data.b, data, n);
	g_next[kind].n = n;
	g_next[kind].write = write;
	g_next[kind].waits = true;
	begin = !g_running;
	g_running = true;
	pthread_mutex_unlock(&g_lock);
	if (!begin) return;
	pthread_mutex_lock(&g_thread_lock);
	join();                 /* an earlier one: past its last write */
	g_threaded = pthread_create(&g_thread, NULL, run, NULL) == 0;
	begin = g_threaded;
	pthread_mutex_unlock(&g_thread_lock);
	if (!begin) run(NULL);
}

static void words_write(const void *data, size_t n)
{
	const words *w = data;

	(void)n;
	w->write(w->file, w->line);
}

void bootwrite_put(const char *file, const char *line, void (*write)(const char *file, const char *line))
{
	words w;

	memset(&w, 0, sizeof w);
	snprintf(w.file, sizeof w.file, "%s", file);
	snprintf(w.line, sizeof w.line, "%s", line);
	w.write = write;
	put(BOOTWRITE_WORDS, &w, sizeof w, words_write);
}

void bootwrite_keep(int kind, const void *data, size_t n, void (*write)(const void *data, size_t n))
{
	if (n > BOOTWRITE_MOST) return;
	if (__atomic_load_n(&g_begun, __ATOMIC_ACQUIRE)) put(kind, data, n, write);
	else write(data, n);
}

void bootwrite_begin(void) { __atomic_store_n(&g_begun, true, __ATOMIC_RELEASE); }

bool bootwrite_done(void)
{
	bool d;

	pthread_mutex_lock(&g_lock);
	d = !g_running;
	pthread_mutex_unlock(&g_lock);
	return d;
}

unsigned bootwrite_wait(void)
{
	unsigned t0 = now_ms();

	pthread_mutex_lock(&g_thread_lock);
	join();                 /* it ends only with nothing left to write */
	pthread_mutex_unlock(&g_thread_lock);
	return now_ms() - t0;
}

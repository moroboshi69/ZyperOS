/* A card that reads slowly, for the checks (tools/libpop-e2e.py): every
 * directory entry read under SLOWCARD_ROOT waits SLOWCARD_US microseconds
 * before it is handed over, as a slow microSD card's directory reads do. On
 * my Pixel 2's exFAT card an entry is about 40 us (src/library.c, dir_read);
 * a cheap card with thousands of games copied on is far slower, and a start
 * then reads it again for many seconds. Nothing else is touched: a read
 * outside the root, a file's open and read, are the system's own.
 *
 * And a card that answers a removal late (tools/startwrites-walk.py): with
 * SLOWCARD_HOLD naming a file, the removal of a file whose name is in
 * SLOWCARD_HELD (names with a colon between them) waits for as long as that
 * file is there.
 *
 * Loaded into the launcher it is to slow, never built into it: LD_PRELOAD on
 * Linux, DYLD_INSERT_LIBRARIES on macOS (whose dyld takes the interpose
 * table below; a launcher built here has no hardened runtime to refuse it).
 *
 *   cc -shared -fPIC -o build-native/slowcard.so tools/slowcard.c -ldl
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SLOW_MAX 64

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static DIR *g_slow[SLOW_MAX];      /* the open directories under the root */

static bool under_root(const char *path)
{
	const char *root = getenv("SLOWCARD_ROOT");
	size_t n = root ? strlen(root) : 0;

	return n && path && !strncmp(path, root, n) && (path[n] == '/' || !path[n]);
}

static void note(DIR *d, bool slow)
{
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < SLOW_MAX; i++)
		if (slow ? !g_slow[i] : g_slow[i] == d) {
			g_slow[i] = slow ? d : NULL;
			break;
		}
	pthread_mutex_unlock(&g_lock);
}

static bool slow_dir(DIR *d)
{
	bool yes = false;

	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < SLOW_MAX && !yes; i++) yes = g_slow[i] == d;
	pthread_mutex_unlock(&g_lock);
	return yes;
}

static void removal_wait(const char *path)
{
	const char *hold = getenv("SLOWCARD_HOLD"), *held = getenv("SLOWCARD_HELD");
	const char *name = path ? strrchr(path, '/') : NULL;
	struct timespec ts = { 0, 5000000 };
	size_t n;

	if (!hold || !held || !name) return;
	name++;
	n = strlen(name);
	for (const char *p = held; *p; p += strcspn(p, ":"), p += *p == ':')
		if (strcspn(p, ":") == n && !strncmp(p, name, n)) {
			while (access(hold, F_OK) == 0) nanosleep(&ts, NULL);
			return;
		}
}

static void entry_wait(void)
{
	const char *us = getenv("SLOWCARD_US");
	long n = us ? atol(us) : 0;
	struct timespec ts = { n / 1000000, (n % 1000000) * 1000 };

	if (n > 0) nanosleep(&ts, NULL);
}

#ifdef __APPLE__
/* dyld's interposing: the launcher's calls come here, and these call the
 * system's own (a library's calls to itself are not interposed) */
static DIR *slow_opendir(const char *path)
{
	DIR *d = opendir(path);

	if (d && under_root(path)) note(d, true);
	return d;
}

static struct dirent *slow_readdir(DIR *d)
{
	struct dirent *e = readdir(d);

	if (e && slow_dir(d)) entry_wait();
	return e;
}

static int slow_closedir(DIR *d)
{
	note(d, false);
	return closedir(d);
}

static int slow_remove(const char *path)
{
	removal_wait(path);
	return remove(path);
}

static int slow_unlink(const char *path)
{
	removal_wait(path);
	return unlink(path);
}

#define INTERPOSE(mine, theirs) \
	__attribute__((used)) static const struct { const void *a, *b; } interpose_##theirs \
	__attribute__((section("__DATA,__interpose"))) = { (const void *)(mine), (const void *)(theirs) }
INTERPOSE(slow_opendir, opendir);
INTERPOSE(slow_readdir, readdir);
INTERPOSE(slow_closedir, closedir);
INTERPOSE(slow_remove, remove);
INTERPOSE(slow_unlink, unlink);
#else
/* The dynamic linker's next of each: the C library's */
static void *next(const char *name)
{
	return dlsym(RTLD_NEXT, name);
}

DIR *opendir(const char *path)
{
	DIR *(*real)(const char *) = (DIR *(*)(const char *))next("opendir");
	DIR *d = real ? real(path) : NULL;

	if (d && under_root(path)) note(d, true);
	return d;
}

struct dirent *readdir(DIR *d)
{
	struct dirent *(*real)(DIR *) = (struct dirent *(*)(DIR *))next("readdir");
	struct dirent *e = real ? real(d) : NULL;

	if (e && slow_dir(d)) entry_wait();
	return e;
}

struct dirent64 *readdir64(DIR *d)
{
	struct dirent64 *(*real)(DIR *) = (struct dirent64 *(*)(DIR *))next("readdir64");
	struct dirent64 *e = real ? real(d) : NULL;

	if (e && slow_dir(d)) entry_wait();
	return e;
}

int closedir(DIR *d)
{
	int (*real)(DIR *) = (int (*)(DIR *))next("closedir");

	note(d, false);
	return real ? real(d) : -1;
}

int remove(const char *path)
{
	int (*real)(const char *) = (int (*)(const char *))next("remove");

	removal_wait(path);
	return real ? real(path) : -1;
}

int unlink(const char *path)
{
	int (*real)(const char *) = (int (*)(const char *))next("unlink");

	removal_wait(path);
	return real ? real(path) : -1;
}
#endif

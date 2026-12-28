/* SPDX-License-Identifier: GPL-3.0-only */
/* A card with no room for one more file, for the checks
 * (tools/album-walk-check.py): while the file FULLCARD_FLAG is there, a file
 * opened to be written under FULLCARD_ROOT is refused as a full card refuses
 * it, with ENOSPC. Everything else is the system's own.
 *
 * Loaded into the launcher as tools/slowcard.c is, never built into it:
 *
 *   cc -shared -fPIC -o build-native/fullcard.so tools/fullcard.c -ldl
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool refused(const char *path, const char *mode)
{
	const char *root = getenv("FULLCARD_ROOT"), *flag = getenv("FULLCARD_FLAG");

	if (!root || !flag || !path || !mode || (*mode != 'w' && *mode != 'a')) return false;
	if (strncmp(path, root, strlen(root)) || access(flag, F_OK) != 0) return false;
	errno = ENOSPC;
	return true;
}

#ifdef __APPLE__
static FILE *full_fopen(const char *path, const char *mode)
{
	return refused(path, mode) ? NULL : fopen(path, mode);
}

__attribute__((used)) static const struct { const void *a, *b; } interpose_fopen
__attribute__((section("__DATA,__interpose"))) = { (const void *)full_fopen, (const void *)fopen };
#else
typedef FILE *(*opener)(const char *, const char *);

FILE *fopen(const char *path, const char *mode)
{
	opener real = (opener)dlsym(RTLD_NEXT, "fopen");

	return refused(path, mode) || !real ? NULL : real(path, mode);
}

FILE *fopen64(const char *path, const char *mode)
{
	opener real = (opener)dlsym(RTLD_NEXT, "fopen64");

	return refused(path, mode) || !real ? NULL : real(path, mode);
}
#endif

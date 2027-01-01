/* SPDX-License-Identifier: GPL-3.0-only */
/* File failures against the real atomic.c in a private temporary directory. */
#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE        /* mkdtemp() */
#endif
#include "device/rg35xxsp_still_write.h"
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

static int failed;
static const unsigned char old[] = { 0x41, 0x00, 0x7f, 0xfe };
static unsigned char picture[16384];
#ifdef STILL_WRAP_IO
static int short_writes, flush_errors, close_faults, rename_errors;
static bool fail_close;
size_t __real_fwrite(const void *, size_t, size_t, FILE *);
int __real_fflush(FILE *);
int __real_fclose(FILE *);
int __real_rename(const char *, const char *);
size_t __wrap_fwrite(const void *ptr, size_t size, size_t count, FILE *f)
{
	size_t got = __real_fwrite(ptr, size, count, f);
	if (got != count) short_writes++;
	return got;
}
int __wrap_fflush(FILE *f)
{
	int rc = __real_fflush(f);
	if (rc != 0) flush_errors++;
	return rc;
}
int __wrap_fclose(FILE *f)
{
	int rc = __real_fclose(f);
	if (fail_close) {
		fail_close = false;
		close_faults++;
		errno = EIO;
		return EOF;
	}
	return rc;
}
int __wrap_rename(const char *from, const char *to)
{
	int rc = __real_rename(from, to);
	if (rc != 0) rename_errors++;
	return rc;
}
#endif

static void ok(bool pass, const char *what)
{
	printf("  %s %s\n", pass ? "ok  " : "FAIL", what);
	if (!pass) failed++;
}

static bool absent(const char *p)
{
	struct stat st;
	return lstat(p, &st) != 0 && errno == ENOENT;
}

static bool exactly(const char *path, const void *px, size_t n)
{
	unsigned char buf[sizeof picture];
	FILE *f = fopen(path, "rb");
	bool same = false;

	if (!f || n > sizeof buf) { if (f) fclose(f); return false; }
	same = fread(buf, 1, n, f) == n && !memcmp(buf, px, n) && fgetc(f) == EOF && !ferror(f);
	if (fclose(f) != 0) same = false;
	return same;
}

static bool seed(const char *path)
{
	FILE *f = fopen(path, "wb");
	bool written;

	if (!f) return false;
	written = fwrite(old, 1, sizeof old, f) == sizeof old;
	return fclose(f) == 0 && written;
}

/* Lower only this fixture process's file-size soft limit, never the filesystem
 * or another process. EFBIG/SIGXFSZ are real kernel failures. */
static bool limited(const char *path, size_t n, rlim_t bound)
{
	struct rlimit before, now;
	struct sigaction ignore = { .sa_handler = SIG_IGN }, prior;
	bool rejected, restored;

	if (getrlimit(RLIMIT_FSIZE, &before) || (before.rlim_cur != RLIM_INFINITY && before.rlim_cur < bound))
		return false;
	now = before;
	now.rlim_cur = bound;
	sigemptyset(&ignore.sa_mask);
	if (sigaction(SIGXFSZ, &ignore, &prior)) return false;
	if (setrlimit(RLIMIT_FSIZE, &now)) {
		sigaction(SIGXFSZ, &prior, NULL);
		return false;
	}
	rejected = !rg35xxsp_still_publish(path, picture, n, true, true);
	restored = setrlimit(RLIMIT_FSIZE, &before) == 0;
	if (sigaction(SIGXFSZ, &prior, NULL)) restored = false;
	/* The fixture's output file may be above the temporary limit: report
	 * the result only after restoring it. */
	return rejected && restored;
}

int main(void)
{
	const char *tmpdir = getenv("TMPDIR");
	char dir[1024], path[1100], temp[1120], missing[1100], missnew[1120], block[1100], blocknew[1120];
	struct stat st;
	int n;

	if (!tmpdir || !*tmpdir) tmpdir = "/tmp";
	n = snprintf(dir, sizeof dir, "%s/zyperos-still-write-XXXXXX", tmpdir);
	if (n < 0 || (size_t)n >= sizeof dir || !mkdtemp(dir)) return 2;
	snprintf(path, sizeof path, "%s/still.raw", dir);
	snprintf(temp, sizeof temp, "%s.new", path);
	snprintf(missing, sizeof missing, "%s/absent.raw", dir);
	snprintf(missnew, sizeof missnew, "%s.new", missing);
	snprintf(block, sizeof block, "%s/blocked.raw", dir);
	snprintf(blocknew, sizeof blocknew, "%s.new", block);
	for (size_t i = 0; i < sizeof picture; i++) picture[i] = (unsigned char)(i * 31u + 17u);

	ok(seed(path), "seed previous still");
	ok(rg35xxsp_still_publish(path, picture, sizeof picture, true, true) &&
	   exactly(path, picture, sizeof picture) && absent(temp), "whole new picture replaces old one, exact bytes and length");
	ok(seed(path), "restore old sentinel for failure cases");
	ok(!rg35xxsp_still_publish(path, picture, sizeof picture, false, true) &&
	   exactly(path, old, sizeof old) && absent(temp), "capture failed: old file unchanged (caller seam)");
	ok(!rg35xxsp_still_publish(path, picture, sizeof picture, true, false) &&
	   exactly(path, old, sizeof old) && absent(temp), "restore failed: old file unchanged (synthetic caller seam)");
	ok(!rg35xxsp_still_publish(missing, picture, sizeof picture, true, false) &&
	   absent(missing) && absent(missnew), "restore failed: initially absent stays absent (synthetic caller seam)");

#ifdef STILL_WRAP_IO
	short_writes = 0;
#endif
	bool rejected = limited(path, sizeof picture, 4096);
#ifdef STILL_WRAP_IO
	ok(rejected && short_writes > 0, "real EFBIG reached fwrite (short write)");
#else
	ok(rejected, "real file-size limit rejected large picture");
#endif
	ok(exactly(path, old, sizeof old) && absent(temp), "short write: old file intact and no temporary sibling");
	ok(limited(missing, sizeof picture, 4096) && absent(missing) && absent(missnew),
	   "short write: absent file remains absent");

#ifdef STILL_WRAP_IO
	short_writes = flush_errors = 0;
#endif
	rejected = limited(path, 128, 16);
#ifdef STILL_WRAP_IO
	ok(rejected && short_writes == 0 && flush_errors > 0, "buffered write accepted then real EFBIG at fflush");
#else
	ok(rejected, "real file-size limit rejected buffered picture at write/flush");
#endif
	ok(exactly(path, old, sizeof old) && absent(temp), "flush failure: old file intact and no temporary sibling");
	ok(limited(missing, 128, 16) && absent(missing) && absent(missnew), "flush failure: absent file remains absent");

#ifdef STILL_WRAP_IO
	close_faults = 0;
	fail_close = true;
	rejected = !rg35xxsp_still_publish(path, picture, 128, true, true);
	ok(rejected && close_faults == 1 && exactly(path, old, sizeof old) && absent(temp),
	   "synthetic fclose EIO after real close: old intact, no temporary sibling");
	fail_close = true;
	rejected = !rg35xxsp_still_publish(missing, picture, 128, true, true);
	ok(rejected && close_faults == 2 && absent(missing) && absent(missnew),
	   "synthetic fclose EIO: absent file remains absent");
#else
	puts("still-write: close fault injection skipped (GNU linker wrap unavailable)");
#endif

	ok(mkdir(block, 0700) == 0, "rename failure fixture: directory as destination");
#ifdef STILL_WRAP_IO
	rename_errors = 0;
#endif
	rejected = !rg35xxsp_still_publish(block, picture, 128, true, true);
#ifdef STILL_WRAP_IO
	ok(rejected && rename_errors == 1, "real rename failure (regular file over a directory)");
#else
	ok(rejected, "real rename failure (regular file over a directory)");
#endif
	ok(stat(block, &st) == 0 && S_ISDIR(st.st_mode) && absent(blocknew),
	   "rename failure: directory unchanged and no temporary sibling");
	ok(rg35xxsp_still_publish(missing, picture, sizeof picture, true, true) &&
	   exactly(missing, picture, sizeof picture) && absent(missnew), "new still exact after failures");

	/* Only names this fixture created under its own mkdtemp directory. */
	if (unlink(path) || unlink(missing) || rmdir(block) || rmdir(dir)) {
		perror("still-write fixture cleanup");
		failed++;
	}
	printf("still-write: %d failed\n", failed);
	return failed != 0;
}

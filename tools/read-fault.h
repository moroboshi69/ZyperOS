/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_READ_FAULT_H
#define ZYPEROS_READ_FAULT_H

/* A card that fails to read, for check-zyrec: a second zyrec is built with this
 * before each of its files. The ZYREC_READ_FAULT-th read of the program is an
 * EIO, and the file that ZYREC_READ_FAULT_AT names is there from then on. The
 * handheld's zyrec has nothing of this. ZYREC_CUT_AT_NAME ends the program as
 * the power does, before a renameat: inside src/recname.h, with the empty file
 * made and the recording not in its place. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

__attribute__((weak)) int read_fault_n;

static inline int read_fault(void)
{
	const char *n = getenv("ZYREC_READ_FAULT"), *at = getenv("ZYREC_READ_FAULT_AT");

	if (!n || ++read_fault_n != atoi(n)) return 0;
	if (at) close(open(at, O_WRONLY | O_CREAT, 0644));
	errno = EIO;
	return 1;
}

static inline ssize_t fault_read(int fd, void *b, size_t n) { return read_fault() ? -1 : read(fd, b, n); }
static inline ssize_t fault_pread(int fd, void *b, size_t n, off_t at) { return read_fault() ? -1 : pread(fd, b, n, at); }

static inline int fault_renameat(int from, const char *a, int to, const char *b)
{
	if (getenv("ZYREC_CUT_AT_NAME")) _exit(9);
	return renameat(from, a, to, b);
}

#define renameat(from, a, to, b) fault_renameat(from, a, to, b)
#define read(fd, b, n) fault_read(fd, b, n)
#define pread(fd, b, n, at) fault_pread(fd, b, n, at)

#endif

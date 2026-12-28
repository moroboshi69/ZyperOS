/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RECLEFT_H
#define ZYPEROS_RECLEFT_H

/* RECP_LEFT (src/recproto.h), the file beside a recording that a cut left: how
 * many times zyrec began to make it whole and died of it, one digit; or that it
 * is given up, RECLEFT_NEVER, and shown in Album as what it is.
 *
 * zyrec writes the count itself, before it touches the recording, and takes it
 * back at its end: so what stays is only a try that was running and died (a
 * crash, a power-off), or read the card and could not. A launcher that went
 * before zyrec ran, or one that could not start it, is none. */
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <unistd.h>

#define RECLEFT_TRIES 3
#define RECLEFT_NEVER 'x'

/* '0' with no such file, to '2'; RECLEFT_NEVER; 0 where the card does not say */
static inline char recleft_get(int dir, const char *left)
{
	const int fd = openat(dir, left, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	char c;
	ssize_t got;

	if (fd < 0) return errno == ENOENT ? '0' : 0;
	got = read(fd, &c, 1);
	close(fd);
	if (got < 0) return 0;
	/* With nothing in it: the power went as it was written, in a try */
	if (!got) return '1';
	return c >= '0' && c < '0' + RECLEFT_TRIES ? c : RECLEFT_NEVER;
}

static inline bool recleft_put(int dir, const char *left, char c)
{
	bool ok;
	int fd;

	if (c == '0') return unlinkat(dir, left, 0) == 0 || errno == ENOENT;
	if ((fd = openat(dir, left, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644)) < 0) return false;
	ok = write(fd, &c, 1) == 1 && fsync(fd) == 0;
	close(fd);
	return ok;
}

/* One more than `was` */
static inline char recleft_next(char was)
{
	return was >= '0' && was < '0' + RECLEFT_TRIES - 1 ? (char)(was + 1) : RECLEFT_NEVER;
}

#endif

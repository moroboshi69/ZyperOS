/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RECNONE_H
#define ZYPEROS_RECNONE_H

/* Whether a recording that a cut left (RECP_PART, src/recproto.h) has nothing
 * in it, which is all that lets a program take one off the card. The one place
 * that says so: zyrec asks for each of its reasons (src/zyrec/cut.c), and the
 * launcher again before it deletes (src/albummend.c), each of the file itself.
 *
 * Its size says nothing: ten seconds of a calm game are 40 KB. Nor does its
 * list: one that is gone, empty or damaged stands beside pictures that are
 * whole. So all of the file is read, and one byte of a packet keeps it. zyrec
 * begins a file with 48 bytes that are always the same (src/zyrec/mp4.c), and a
 * card that lost its power has zeros where bytes never came. Plain C. */
#include "recproto.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define RECNONE_HEAD 48

/* 1 where all of the file `fd` was read and nothing is in it; 0 where there is
 * something, a picture or not, or more than RECP_LITTLE, which nobody reads for
 * this; -1 where the card could not read it. */
static inline int recnone(int fd)
{
	struct stat st;
	uint8_t b[4096];
	bool ours = false, zeros = true;
	off_t at = 0;

	if (fstat(fd, &st) != 0) return -1;
	if (st.st_size > RECP_LITTLE) return 0;
	while (at < st.st_size) {
		const ssize_t got = pread(fd, b, sizeof b, at);

		if (got < 0 && errno == EINTR) continue;
		if (got <= 0) return -1;
		if (!at) ours = got >= 8 && !memcmp(b + 4, "ftyp", 4);
		for (ssize_t i = 0; i < got; i++) {
			if (!b[i]) continue;
			if (at + i >= RECNONE_HEAD) return 0;
			zeros = false;
		}
		at += got;
	}
	return zeros || ours;
}

#endif

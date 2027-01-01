/* SPDX-License-Identifier: GPL-3.0-only */
/* See statetake.h. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../diatom/include/diatom_statesum.h"
#include "atomic.h"
#include "safemove.h"
#include "statetake.h"

/* A state's end: its sum's block, then the save mark
 * (diatom/src/statefile.h) */
#define END_N      (DIATOM_STATESUM + DIATOM_STATESUM_TAIL)
#define MARK_MAGIC "DSRM"

/* Read in parts of this, a multiple of eight as the sum wants */
#define PART (256 * 1024)

/* Whether the state in `fd`, `len` bytes, is all there, by its own sum */
static bool whole(int fd, off_t len)
{
	static uint8_t part[PART];
	uint8_t end[END_N];
	uint64_t h = 0;
	off_t at = 0;

	if (len <= (off_t)END_N || pread(fd, end, sizeof end, len - (off_t)END_N) != (ssize_t)sizeof end ||
	    memcmp(end, DIATOM_STATESUM_MAGIC, 4) || memcmp(end + DIATOM_STATESUM, MARK_MAGIC, 4))
		return false;
	for (len -= END_N; at < len;) {
		size_t want = len - at < PART ? (size_t)(len - at) : PART, got = 0;

		while (got < want) {
			ssize_t n = pread(fd, part + got, want - got, at + (off_t)got);

			if (n <= 0) return false;
			got += (size_t)n;
		}
		h = diatom_statesum_add(h, part, want);
		at += (off_t)want;
	}
	return diatom_statesum_end(h, end + DIATOM_STATESUM, (uint64_t)len + END_N) == diatom_statesum_read(end);
}

bool state_take(const char *state)
{
	char tmp[1100], real[1100];
	struct stat t, s;
	bool all;
	int fd, r;

	if (!state || !state[0] || snprintf(tmp, sizeof tmp, "%s.tmp", state) >= (int)sizeof tmp ||
	    stat(tmp, &t) || !S_ISREG(t.st_mode))
		return false;
	if (!stat(state, &s) && s.st_mtime > t.st_mtime) {
		fprintf(stderr, "statetake: %s stays: the state there is newer\n", tmp);
		return false;
	}
	if ((fd = open(tmp, O_RDONLY | O_CLOEXEC)) < 0) return false;
	all = whole(fd, t.st_size);
	close(fd);
	if (!all) {
		fprintf(stderr, "statetake: %s stays: not a whole state\n", tmp);
		return false;
	}
	atomic_card_path(state, real, sizeof real);
	if ((r = safe_rename(tmp, real)) == SAFEMOVE_NOT) {
		fprintf(stderr, "statetake: %s stays: it cannot be renamed\n", tmp);
		return false;
	}
	fprintf(stderr, "statetake: %s, written as the power went, is the state now\n", real);
	return true;
}

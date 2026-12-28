/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RECNAME_H
#define ZYPEROS_RECNAME_H

/* A recording gets its name, for zyrec as it ends one (src/zyrec/zyrec.c) and
 * for the launcher that has one made whole (src/albummend.c). A rename goes
 * over whatever has the name, and a look before it is no hold on it: so the
 * name is made first, empty, only where no file has it, and the recording then
 * takes the place of that. FAT has no other way that every kernel knows. A
 * power-off between the two leaves the empty one beside the recording, which
 * the launcher puts in its place (src/albummend.c). */
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>

/* `from` is `to` now, both in the folder `dir`. False and as they were, with
 * EEXIST where a file has the name. */
static inline bool recname_give(int dir, const char *from, const char *to)
{
	const int fd = openat(dir, to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0644);
	int e;

	if (fd < 0) return false;
	close(fd);
	if (renameat(dir, from, dir, to) == 0) return true;
	e = errno;
	unlinkat(dir, to, 0);
	errno = e;
	return false;
}

#endif

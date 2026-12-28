/* SPDX-License-Identifier: GPL-3.0-only */
#include "movedkeep.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void movedkeep_init(struct movedkeep *k)
{
	memset(k, 0, sizeof *k);
	k->fd = k->dir_fd = -1;
}


/* A line, whole or not at all as far as this hand can make it: one write */
static bool put(struct movedkeep *k, const char *line, size_t len)
{
	ssize_t w;

	if (k->fd < 0 || !len) return false;
	do w = write(k->fd, line, len);
	while (w < 0 && errno == EINTR);
	if (w == (ssize_t)len) return true;
	/* A part of a line is on the card, or nothing: nothing more is written
	 * behind it, and the run gets no end, so the list is not whole */
	close(k->fd);
	k->fd = -1;
	return false;
}

/* The list under the system card's top, for this run: each folder on the
 * way and the file itself never through a link, a plain file and nothing
 * that would hold the keeper; written at its end, behind the runs the
 * launcher did not read yet; and this run's head written, with a new id. */
static void list_open(struct movedkeep *k)
{
	static const char *const dirs[] = { MOVEDLIST_DIRS };
	const char *top = k->root[0];
	char head[MOVEDLIST_MARK], last = '\n';
	struct stat st;
	size_t i;
	int at, next;

	k->tried = true;
	if (!top || top[0] != '/') return;
	if ((at = open(top, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)) < 0) return;
	for (i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
		next = openat(at, dirs[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		close(at);
		if ((at = next) < 0) return;
	}
	next = openat(at, MOVEDLIST_NAME, O_RDWR | O_APPEND | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
	if (next < 0 || fstat(next, &st) != 0 || !S_ISREG(st.st_mode)) {
		if (next >= 0) close(next);
		close(at);
		return;
	}
	k->fd = next;
	/* A list that is long already is not written on: the reader stops at
	 * its most. This run says only that it is not whole. */
	k->full = (unsigned long)st.st_size >= MOVEDLIST_BYTES / 2;
	/* What a power cut left of a line: a line break behind it, so this
	 * run's first line is not lost with it */
	if (st.st_size > 0 && (pread(next, &last, 1, st.st_size - 1) != 1 || last != '\n')) put(k, "\n", 1);
	movedlist_id_new(k->id);
	put(k, head, movedlist_head(head, sizeof head, k->id));
	/* A list made here: its name is put on the card too, with its bytes,
	 * at the run's end (movedkeep_end) */
	if (k->fd >= 0 && st.st_size == 0) k->dir_fd = at;
	else close(at);
}

/* A move was said and is not kept: the list says so, once a run, and
 * nothing of it is said then (src/movedlist.h) */
static void not_whole(struct movedkeep *k)
{
	char line[MOVEDLIST_MARK];

	if (k->fd < 0 && !k->tried) list_open(k);
	if (k->fd < 0 || k->marked) return;
	k->marked = put(k, line, movedlist_not_whole(line, sizeof line, k->id));
}

bool movedkeep_end(struct movedkeep *k)
{
	char line[MOVEDLIST_MARK];
	bool on_card = true;

	/* A first place whose second record never came: a move is missing */
	if (k->has_from) {
		k->has_from = false;
		k->lost++;
		not_whole(k);
	}
	/* The run's end: its id and the count of its lines. A run with no end
	 * (the keeper was killed, the power went) is not whole. */
	if (k->fd >= 0 && !k->no_end) put(k, line, movedlist_end(line, sizeof line, k->id, k->lines));
	/* On the card now, once for the whole run, and never between two
	 * reads of the app's pipe: a card that is busy takes its time over
	 * this, and an app that says many moves must not find its pipe full
	 * meanwhile. A run that a power cut ends has no end and says nothing,
	 * so its lines need not be on the card before its end is. */
	if (k->fd >= 0) {
		k->syncs++;
		on_card = fsync(k->fd) == 0 && (k->dir_fd < 0 || fsync(k->dir_fd) == 0);
		close(k->fd);
	}
	if (k->dir_fd >= 0) close(k->dir_fd);
	k->fd = k->dir_fd = -1;
	return on_card;
}

void movedkeep_no_end(struct movedkeep *k)
{
	k->no_end = true;
}

bool movedkeep_asked(struct movedkeep *k, const struct cardask *ask)
{
	static char from[MOVEDLIST_PATH], to[MOVEDLIST_PATH], line[MOVEDLIST_LINE];
	size_t len;

	if (ask->what == CARDASK_MOVED_FROM) {
		/* The app's library could not say a move (its pipe was full): it
		 * says that much as soon as it can */
		if (ask->a[0] == '!') {
			k->lost++;
			k->has_from = false;
			not_whole(k);
			return true;
		}
		/* A first place that waits still: its second record was lost */
		if (k->has_from) {
			k->lost++;
			not_whole(k);
		}
		snprintf(k->from, sizeof k->from, "%s", ask->b);
		k->from_id = ask->id;
		k->has_from = true;
		return true;
	}
	if (ask->what != CARDASK_MOVED) return false;
	/* The pair is this record and the first place said before it with its
	 * number: one that was lost on the way makes no pair with another,
	 * and a move is missing then */
	if (!k->has_from || k->from_id != ask->id) {
		k->has_from = false;
		k->lost++;
		not_whole(k);
		return true;
	}
	k->has_from = false;
	switch ((ask->a[0] != 'f' && ask->a[0] != 'd') || ask->a[1] ? MOVEDLIST_UNHEARD :
	        movedlist_real(k->from, ask->b, k->root[0], k->root[1], from, to)) {
	case MOVEDLIST_PAIR:
		break;
	case MOVEDLIST_CANNOT:
		/* No move an app can have made: the list lacks nothing by it */
		k->refused++;
		return true;
	default:
		/* A move an app can have made, and no line can hold it (a hidden
		 * folder, a card that has just left, a record that says no kind):
		 * the list has a hole */
		k->lost++;
		not_whole(k);
		return true;
	}
	/* The same place is no move; a path with a byte no line holds is a hole */
	if (!strcmp(from, to)) {
		k->refused++;
		return true;
	}
	if (!(len = movedlist_line(line, sizeof line, ask->a[0] == 'd', from, to))) {
		k->lost++;
		not_whole(k);
		return true;
	}
	if (k->fd < 0 && !k->tried) list_open(k);
	if (k->lines >= MOVEDLIST_MOST || k->full) {
		k->dropped++;
		not_whole(k);
		return true;
	}
	if (!put(k, line, len)) {
		k->dropped++;
		return true;
	}
	k->lines++;
	return true;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* What an app asked the system to change on a card, done (src/carddo.h says
 * how each path is reached and why) */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "carddo.h"
#include "cardown.h"
#include "leftover.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

/* The folder of the system card's top that holds each system's BIOS: the
 * launcher's BIOS_PATH (sd/zyperos/launch.sh), and one of the names the
 * box keeps read only (src/cardown.h) */
#define BIOS "Bios"

/* A folder on the way to something, opened to go on from: on Linux a
 * handle that neither reads it nor needs the right to */
#ifdef O_PATH
#define WAY (O_PATH | O_DIRECTORY)
#else
#define WAY (O_RDONLY | O_DIRECTORY)
#endif

void carddo_init(struct carddo *d)
{
	memset(d, 0, sizeof *d);
	d->job.src = d->job.dst = d->job.dir = -1;
}

/* What a change that failed with `e` is to the app */
static int of_errno(int e)
{
	switch (e) {
	case EEXIST: return CARDASK_EXISTS;
	case ENOTEMPTY: return CARDASK_NOT_EMPTY;
	case ENOENT: return CARDASK_NOT_THERE;
	case ELOOP:
	case ENOTDIR: return CARDASK_NOT_PLAIN;
	case ENOSPC:
#ifdef EDQUOT
	case EDQUOT:
#endif
		return CARDASK_NO_ROOM;
	/* The card's device stopped answering: it left its slot, whatever the
	 * system has heard of it yet */
	case EIO:
	case ENODEV:
	case ENXIO:
#ifdef ESTALE
	case ESTALE:
#endif
		return CARDASK_GONE;
	}
	return CARDASK_FAILED;
}

/* ---- A path with no link on its way ---- */

#ifdef __linux__
/* openat2 and its struct open_how by their values (linux/openat2.h, Linux
 * 5.6): a C library older than the call has neither */
#define NR_OPENAT2 437
struct how {
	uint64_t flags, mode, resolve;
};
#define HOW_NO_MAGICLINKS 0x02
#define HOW_NO_SYMLINKS   0x04
#define HOW_BENEATH       0x08

/* -2 where this kernel has no such call */
static int beneath_at_once(int dir, const char *path, int flags)
{
	struct how how;
	int fd;

	memset(&how, 0, sizeof how);
	how.flags = (uint64_t)(unsigned)(flags | O_NOFOLLOW | O_CLOEXEC);
	how.resolve = HOW_BENEATH | HOW_NO_SYMLINKS | HOW_NO_MAGICLINKS;
	fd = (int)syscall(NR_OPENAT2, dir, path, &how, sizeof how);
	return fd < 0 && errno == ENOSYS ? -2 : fd;
}
#endif

/* The same a part at a time: each opened from the one before it, itself
 * and never what a link there leads to, and none of them a step up */
static int beneath_by_parts(int dir, const char *path, int flags)
{
	const char *at = path;
	int cur = dir;

	for (;;) {
		const char *slash = strchr(at, '/');
		const size_t n = slash ? (size_t)(slash - at) : strlen(at);
		char part[CARDASK_NAME_MAX + 1];
		int next = -1, e = EINVAL;

		if (n >= 1 && n <= CARDASK_NAME_MAX && !(n == 1 && at[0] == '.') &&
		    !(n == 2 && at[0] == '.' && at[1] == '.')) {
			memcpy(part, at, n);
			part[n] = '\0';
			next = openat(cur, part, (slash ? WAY : flags) | O_NOFOLLOW | O_CLOEXEC);
			e = errno;
		}
		if (cur != dir) close(cur);
		errno = e;
		if (next < 0 || !slash) return next;
		cur = next;
		at = slash + 1;
	}
}

/* `path` opened beneath the open folder `dir`, no link followed on the way
 * or at its end: the file or the folder itself, or -1 */
static int beneath(const struct carddo *d, int dir, const char *path, int flags)
{
#ifdef __linux__
	static bool none;

	if (!d->by_parts && !none) {
		const int fd = beneath_at_once(dir, path, flags);

		if (fd != -2) return fd;
		none = true;
	}
#else
	(void)d;
#endif
	return beneath_by_parts(dir, path, flags);
}

/* ---- A folder's own list ---- */

/* The entry of the open folder `dir` that is `name`: letter for letter, or
 * where there is no such one the entry that is it in another case of its
 * letters, as a card holds the two to be one. Its own spelling into
 * `real`. 0 for none, 1 for one, 2 for two or more in other cases and none
 * letter for letter (a card with a filesystem that tells cases apart), -1
 * where the folder cannot be read. */
static int entry(int dir, const char *name, char real[CARDASK_A_ROOM])
{
	const int fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	DIR *list = fd >= 0 ? fdopendir(fd) : NULL;
	struct dirent *e;
	int twins = 0;

	real[0] = '\0';
	if (!list) {
		if (fd >= 0) close(fd);
		return -1;
	}
	errno = 0;
	while ((e = readdir(list)) != NULL) {
		if (strlen(e->d_name) > CARDASK_NAME_MAX || !cardown_same(e->d_name, name)) continue;
		if (strcmp(e->d_name, name) == 0) {
			twins = 1;
			strcpy(real, name);
			break;
		}
		twins++;
		strcpy(real, e->d_name);
	}
	if (!e && errno) twins = -1;
	closedir(list);
	return twins > 2 ? 2 : twins;
}

/* Whether the open folder `dir` has nothing in it; -1 where it cannot be read */
static int empty(int dir, const char *name)
{
	const int fd = openat(dir, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	DIR *list = fd >= 0 ? fdopendir(fd) : NULL;
	struct dirent *e;
	int is = 1;

	if (!list) {
		if (fd >= 0) close(fd);
		return -1;
	}
	while (is && (e = readdir(list)) != NULL)
		if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) is = 0;
	closedir(list);
	return is;
}

/* from to to in the open folder `dir`, where nothing is named `to`: never
 * over something */
static int rename_new(int dir, const char *from, const char *to)
{
	/* The system's one rename for a card (src/safemove.h): never over
	 * something, and written out to the card before it says done */
	return safemove_new_at(dir, from, dir, to) < 0 ? -1 : 0;
}

/* The part an earlier copy left in the open BIOS folder `dir`, gone before a
 * new one is made, or after a copy that did not end well. After a power cut
 * in the middle of its rename it can be a BIOS file's own data, and removing
 * it then frees that file's bytes (src/leftover.h). Which file it was for
 * its name does not say, so it is asked against every plain file of the
 * folder: one it may be the data of keeps it, under that file's kept name.
 * Asked before a new part is made and before a BIOS file is removed, never
 * of the part a running copy made itself.
 * 0: the name is free. -1: it stays, and nothing is written over it. */
static int part_free(int dir)
{
	struct dirent *e;
	struct stat st;
	DIR *list;
	int fd, r = 0;

	if (fstatat(dir, CARDDO_PART, &st, AT_SYMLINK_NOFOLLOW) != 0) return errno == ENOENT ? 0 : -1;
	if (S_ISREG(st.st_mode) && st.st_size) {
		if ((fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) return -1;
		if (!(list = fdopendir(fd))) {
			close(fd);
			return -1;
		}
		while (r == 0 && (errno = 0, e = readdir(list))) {
			if (e->d_name[0] == '.') continue;
			r = leftover_spare_at(dir, CARDDO_PART, dir, e->d_name);
		}
		if (r == 0 && errno) r = -1;
		closedir(list);
		/* Kept aside (1), or not known (-1) */
		if (r) return r < 0 ? -1 : 0;
	}
	return unlinkat(dir, CARDDO_PART, 0) != 0 && errno != ENOENT ? -1 : 0;
}

/* The top of card `card` as the system has it, open; -1 while it is not in */
static int top_open(const struct carddo *d, int card)
{
	return d->card[card].top ? open(d->card[card].top, O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
}

static void layer_off(struct carddo *d, int card, const char *name)
{
	if (d->off) d->off(d->layers, card, name);
}

static void layer_on(struct carddo *d, int card, const char *name)
{
	if (d->on) d->on(d->layers, card, name);
}

static int of_name(enum cardask_name n)
{
	return n == CARDASK_NAME_OWN ? CARDASK_OWN : CARDASK_BAD_NAME;
}

/* ---- A card's top ---- */

static int top_make(struct carddo *d, const struct cardask *ask)
{
	const enum cardask_name n = cardask_name_new(ask->a);
	char real[CARDASK_A_ROOM];
	int top, r;

	if (n != CARDASK_NAME_OK) return of_name(n);
	if ((top = top_open(d, ask->card)) < 0) return CARDASK_GONE;
	r = entry(top, ask->a, real);
	if (r != 0) {
		close(top);
		return r < 0 ? CARDASK_FAILED : CARDASK_EXISTS;
	}
	if (mkdirat(top, ask->a, 0755) != 0) {
		r = of_errno(errno);
		close(top);
		return r;
	}
	fsync(top);
	close(top);
	layer_on(d, ask->card, ask->a);
	return CARDASK_DONE;
}

static int top_rename(struct carddo *d, const struct cardask *ask)
{
	enum cardask_name n = cardask_name_there(ask->a);
	char from[CARDASK_A_ROOM], twin[CARDASK_A_ROOM];
	struct stat st;
	bool folder;
	int top, r;

	if (n != CARDASK_NAME_OK) return of_name(n);
	if ((n = cardask_name_new(ask->b)) != CARDASK_NAME_OK) return of_name(n);
	if ((top = top_open(d, ask->card)) < 0) return CARDASK_GONE;
	r = entry(top, ask->a, from);
	if (r != 1) {
		close(top);
		return r == 0 ? CARDASK_NOT_THERE : CARDASK_FAILED;
	}
	if (fstatat(top, from, &st, AT_SYMLINK_NOFOLLOW) != 0 || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) {
		close(top);
		return CARDASK_NOT_PLAIN;
	}
	folder = S_ISDIR(st.st_mode);
	/* A plain file the system wrote here under its own name keeps its name:
	 * under another one, the rule on what is never sent would not know it */
	if (!folder && cardown_system_file(from)) {
		close(top);
		return CARDASK_OWN;
	}
	if (strcmp(from, ask->b) == 0) {
		close(top);
		return CARDASK_DONE;
	}
	/* The new name is free, or is this entry's own in another case */
	r = entry(top, ask->b, twin);
	if (r < 0 || r > 1 || (r == 1 && strcmp(twin, from) != 0)) {
		close(top);
		return r < 0 ? CARDASK_FAILED : CARDASK_EXISTS;
	}
	if (folder) layer_off(d, ask->card, from);
	if (cardown_same(from, ask->b)) {
		/* Its own name in another case. A card that holds the two to be
		 * one has one entry for both, and the kernel takes a rename of an
		 * entry to itself for no change at all (exFAT, on Linux 7.1: it
		 * says done and the spelling stays). So it goes by a second name:
		 * the new one with the system's ending for it, then the new one
		 * itself, and back where the second step fails. The second name
		 * is written down first where somebody finishes such a change at
		 * the next start (recase_note), so that a power cut between the
		 * two leaves the entry in a list and not under a name nobody
		 * knows. */
		char via[CARDASK_NAME_MAX + 1], path[PATH_MAX];

		if (snprintf(via, sizeof via, "%s" CARDDO_RN, ask->b) >= (int)sizeof via) {
			errno = ENAMETOOLONG;
			r = -1;
		} else if (d->recase_note && (snprintf(path, sizeof path, "%s/%s", d->card[ask->card].top, via) >= (int)sizeof path ||
		                              d->recase_note(path) != 0)) {
			if (!errno) errno = EIO;
			r = -1;
		} else {
			r = rename_new(top, from, via);
			if (r == 0 && (r = rename_new(top, via, ask->b)) != 0) {
				const int e = errno;

				rename_new(top, via, from);
				errno = e;
			}
			if (d->recase_done) d->recase_done();
		}
	} else {
		r = rename_new(top, from, ask->b);
	}
	if (r != 0) {
		r = of_errno(errno);
		close(top);
		if (folder) layer_on(d, ask->card, from);
		return r;
	}
	fsync(top);
	close(top);
	if (folder) layer_on(d, ask->card, ask->b);
	return CARDASK_DONE;
}

static int top_remove(struct carddo *d, const struct cardask *ask)
{
	const enum cardask_name n = cardask_name_there(ask->a);
	char real[CARDASK_A_ROOM];
	struct stat st;
	int top, r;

	if (n != CARDASK_NAME_OK) return of_name(n);
	if ((top = top_open(d, ask->card)) < 0) return CARDASK_GONE;
	r = entry(top, ask->a, real);
	if (r != 1) {
		close(top);
		return r == 0 ? CARDASK_NOT_THERE : CARDASK_FAILED;
	}
	if (fstatat(top, real, &st, AT_SYMLINK_NOFOLLOW) != 0) {
		close(top);
		return CARDASK_NOT_THERE;
	}
	if (S_ISREG(st.st_mode) && cardown_system_file(real)) {
		/* The system's own file: it takes it away itself */
		r = CARDASK_OWN;
	} else if (S_ISREG(st.st_mode)) {
		/* A file that may share its data with a kept name of its own
		 * (two names on one data after a power cut, src/leftover.h) is
		 * put apart, which frees nothing: the name is gone, as asked.
		 * Removing it would give the bytes back under the kept file.
		 * Not known, and nothing is removed. */
		r = leftover_apart_at(top, real);
		if (r > 0) r = CARDASK_DONE;
		else if (r < 0) r = CARDASK_FAILED;
		else r = unlinkat(top, real, 0) == 0 ? CARDASK_DONE : of_errno(errno);
	} else if (!S_ISDIR(st.st_mode)) {
		r = CARDASK_NOT_PLAIN;
	} else if ((r = empty(top, real)) != 1) {
		/* Asked of its own list first, so the app's layer of a folder
		 * with something in it is never taken away for nothing */
		r = r == 0 ? CARDASK_NOT_EMPTY : CARDASK_FAILED;
	} else {
		layer_off(d, ask->card, real);
		if (unlinkat(top, real, AT_REMOVEDIR) == 0) {
			r = CARDASK_DONE;
		} else {
			r = errno == EEXIST ? CARDASK_NOT_EMPTY : of_errno(errno);
			layer_on(d, ask->card, real);
		}
	}
	if (r == CARDASK_DONE) fsync(top);
	close(top);
	return r;
}

/* ---- Bios ---- */

/* A folder named `name` in the open folder `in`, open: the entry the card
 * lists by that name in any case, itself and never a link; made first
 * where there is none and `make` says so. -1 with what to answer in *why. */
static int folder_in(struct carddo *d, int in, const char *name, bool make, int *why)
{
	char real[CARDASK_A_ROOM];
	int r = entry(in, name, real), fd;

	*why = CARDASK_FAILED;
	if (r < 0 || r > 1) return -1;
	if (r == 0) {
		*why = CARDASK_NOT_THERE;
		if (!make) return -1;
		if (mkdirat(in, name, 0755) != 0) {
			*why = of_errno(errno);
			return -1;
		}
		strcpy(real, name);
	}
	if ((fd = beneath(d, in, real, O_RDONLY | O_DIRECTORY)) < 0) *why = of_errno(errno);
	return fd;
}

/* The folder the BIOS file `listed` goes to or is in, open: Bios at the
 * system card's top, or the one folder of Bios its name has; and where its
 * own name starts, in *file */
static int bios_folder(struct carddo *d, const char *listed, bool make, const char **file, int *why)
{
	const char *slash = strchr(listed, '/');
	char sub[CARDASK_A_ROOM];
	int top, bios, in;

	*file = slash ? slash + 1 : listed;
	*why = CARDASK_GONE;
	if ((top = top_open(d, 0)) < 0) return -1;
	bios = folder_in(d, top, BIOS, make, why);
	close(top);
	if (bios < 0 || !slash) return bios;
	memcpy(sub, listed, (size_t)(slash - listed));
	sub[slash - listed] = '\0';
	in = folder_in(d, bios, sub, make, why);
	close(bios);
	return in;
}

static void job_close(struct carddo *d, bool part_too)
{
	if (d->job.src >= 0) close(d->job.src);
	if (d->job.dst >= 0) close(d->job.dst);
	if (d->job.dir >= 0) {
		/* This copy's own part: made new by it (O_EXCL) and not renamed,
		 * so it is no file's data but its own half, and goes */
		if (part_too) unlinkat(d->job.dir, CARDDO_PART, 0);
		close(d->job.dir);
	}
	memset(&d->job, 0, sizeof d->job);
	d->job.src = d->job.dst = d->job.dir = -1;
}

static int bios_put(struct carddo *d, const struct cardask *ask)
{
	const int which = cardask_bios(ask->a);
	const char *listed, *file;
	char old[CARDASK_A_ROOM];
	struct stat st;
	int view, src, dir, dst, why, r;

	if (which < 0) return CARDASK_NOT_BIOS;
	if (!cardask_path_ok(ask->b)) return CARDASK_NO_SOURCE;
	if (!d->card[ask->card].view || !d->card[0].top) return CARDASK_GONE;
	listed = cardask_bios_name(which);
	/* The file, as the app's box has the card: itself, a plain file */
	if ((view = open(d->card[ask->card].view, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) return CARDASK_GONE;
	src = beneath(d, view, ask->b, O_RDONLY | O_NONBLOCK);
	close(view);
	if (src < 0) return CARDASK_NO_SOURCE;
	if (fstat(src, &st) != 0 || !S_ISREG(st.st_mode)) {
		close(src);
		return CARDASK_NO_SOURCE;
	}
	if ((unsigned long long)st.st_size > CARDASK_BIOS_MOST) {
		close(src);
		return CARDASK_TOO_LARGE;
	}
	if ((dir = bios_folder(d, listed, true, &file, &why)) < 0) {
		close(src);
		return why;
	}
	/* What has the name already: a plain file, and only for a request
	 * that says it may go */
	r = entry(dir, file, old);
	why = CARDASK_DONE;
	if (r < 0 || r > 1) why = CARDASK_FAILED;
	else if (r == 1 && (fstatat(dir, old, &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(st.st_mode)))
		why = CARDASK_NOT_PLAIN;
	else if (r == 1 && !ask->replace) why = CARDASK_EXISTS;
	if (why == CARDASK_DONE) {
		/* A part an ended copy left goes first, or is kept aside where it
		 * may be a BIOS file's own data; the new one is made, never opened
		 * over something */
		if (part_free(dir) != 0) {
			why = CARDASK_FAILED;
		} else {
			dst = openat(dir, CARDDO_PART, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
			if (dst < 0) why = of_errno(errno);
		}
	}
	if (why != CARDASK_DONE) {
		close(src);
		close(dir);
		return why;
	}
	d->job.on = true;
	d->job.id = ask->id;
	d->job.from_card = ask->card;
	d->job.src = src;
	d->job.dst = dst;
	d->job.dir = dir;
	d->job.copied = 0;
	d->job.total = (unsigned long long)st.st_size;
	d->job.replace = ask->replace;
	snprintf(d->job.name, sizeof d->job.name, "%s", file);
	snprintf(d->job.old, sizeof d->job.old, "%s", r == 1 ? old : "");
	return CARDDO_WORKING;
}

/* The copy is whole: written out, then under its name */
static int job_finish(struct carddo *d)
{
	struct stat was, is;
	int r;

	if (fsync(d->job.dst) != 0) return of_errno(errno);
	r = close(d->job.dst);
	d->job.dst = -1;
	if (r != 0) return of_errno(errno);
	if (d->job.old[0] && (fstatat(d->job.dir, d->job.old, &was, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(was.st_mode)))
		return CARDASK_NOT_PLAIN;
	/* The file this copy takes the place of may share its data with a kept
	 * name of its own (src/leftover.h): replacing or removing it would give
	 * those bytes back under the kept file. It is put apart first, which
	 * frees nothing; not known, and nothing is replaced. The part is whole
	 * on the card by now, as that asks. */
	if (d->job.old[0] && leftover_apart_at(d->job.dir, d->job.old) < 0) return CARDASK_FAILED;
	/* The system's one rename for a card, written out before it says done;
	 * the one that replaces holds the replaced file until the folder is
	 * written (src/safemove.h) */
	r = d->job.replace ? (safemove_at(d->job.dir, CARDDO_PART, d->job.dir, d->job.name) < 0 ? -1 : 0)
	                   : rename_new(d->job.dir, CARDDO_PART, d->job.name);
	if (r != 0) return of_errno(errno);
	/* One name for a BIOS file. On a card that tells cases apart the one
	 * it took the place of may still be there under its own spelling. */
	if (d->job.old[0] && strcmp(d->job.old, d->job.name) != 0 &&
	    fstatat(d->job.dir, d->job.old, &was, AT_SYMLINK_NOFOLLOW) == 0 &&
	    fstatat(d->job.dir, d->job.name, &is, AT_SYMLINK_NOFOLLOW) == 0 &&
	    (was.st_ino != is.st_ino || was.st_dev != is.st_dev))
		unlinkat(d->job.dir, d->job.old, 0);
	fsync(d->job.dir);
	return CARDASK_DONE;
}

int carddo_step(struct carddo *d)
{
	static unsigned char piece[CARDDO_PIECE];
	ssize_t n, w;
	size_t at = 0;
	int r = CARDDO_WORKING;

	if (!d->job.on) return CARDASK_FAILED;
	do n = read(d->job.src, piece, sizeof piece);
	while (n < 0 && errno == EINTR);
	if (n < 0) {
		r = of_errno(errno) == CARDASK_GONE ? CARDASK_GONE : CARDASK_NO_SOURCE;
	} else if (n == 0) {
		r = job_finish(d);
	} else if ((d->job.copied += (unsigned long long)n) > CARDASK_BIOS_MOST) {
		/* It grew under the copy */
		r = CARDASK_TOO_LARGE;
	} else {
		while (r == CARDDO_WORKING && at < (size_t)n) {
			w = write(d->job.dst, piece + at, (size_t)n - at);
			if (w < 0 && errno == EINTR) continue;
			if (w <= 0) r = w < 0 ? of_errno(errno) : CARDASK_FAILED;
			else at += (size_t)w;
		}
	}
	if (r != CARDDO_WORKING) job_close(d, r != CARDASK_DONE);
	return r;
}

static int bios_remove(struct carddo *d, const struct cardask *ask)
{
	const int which = cardask_bios(ask->a);
	char real[CARDASK_A_ROOM];
	const char *file;
	struct stat st;
	int dir, why, r;

	if (which < 0) return CARDASK_NOT_BIOS;
	if (!d->card[0].top) return CARDASK_GONE;
	if ((dir = bios_folder(d, cardask_bios_name(which), false, &file, &why)) < 0) return why;
	r = entry(dir, file, real);
	if (r != 1) r = r == 0 ? CARDASK_NOT_THERE : CARDASK_FAILED;
	else if (fstatat(dir, real, &st, AT_SYMLINK_NOFOLLOW) != 0) r = CARDASK_NOT_THERE;
	else if (!S_ISREG(st.st_mode)) r = CARDASK_NOT_PLAIN;
	/* A part that a cut-short copy left may be this file's own data. It is
	 * asked about BEFORE the file goes: once the file is gone the part has
	 * no twin to be told by, and the next copy would remove it and free the
	 * same bytes a second time. Kept aside it is never touched again. */
	else if (part_free(dir) != 0) r = CARDASK_FAILED;
	/* And where the file itself may share its data with a kept name of its
	 * own (the part that was just put aside, or an earlier one), removing
	 * it would give those bytes back under the kept file. It is put apart
	 * instead, which frees nothing: 1 and the name is gone, which is what
	 * was asked; -1 and nothing is removed. */
	else if ((r = leftover_apart_at(dir, real)) != 0) r = r < 0 ? CARDASK_FAILED : CARDASK_DONE;
	else if (unlinkat(dir, real, 0) != 0) r = of_errno(errno);
	else r = CARDASK_DONE;
	if (r == CARDASK_DONE) fsync(dir);
	close(dir);
	return r;
}

int carddo_ask(struct carddo *d, const struct cardask *ask)
{
	if (d->job.on) return CARDASK_BUSY;
	if (ask->card != 0 && ask->card != 1) return CARDASK_FAILED;
	switch (ask->what) {
	case CARDASK_MAKE: return top_make(d, ask);
	case CARDASK_RENAME: return top_rename(d, ask);
	case CARDASK_REMOVE: return top_remove(d, ask);
	case CARDASK_BIOS_PUT: return bios_put(d, ask);
	case CARDASK_BIOS_REMOVE: return bios_remove(d, ask);
	}
	return CARDASK_FAILED;
}

bool carddo_far(const struct carddo *d, uint32_t *id, unsigned long long *done, unsigned long long *total)
{
	if (!d->job.on) return false;
	*id = d->job.id;
	/* A file that grew under the copy is not further than its end */
	*done = d->job.copied < d->job.total ? d->job.copied : d->job.total;
	*total = d->job.total;
	return true;
}

bool carddo_working(const struct carddo *d, uint32_t *id)
{
	if (d->job.on && id) *id = d->job.id;
	return d->job.on;
}

bool carddo_gone(struct carddo *d, int card, uint32_t *id)
{
	if (!d->job.on || (card != 0 && d->job.from_card != card)) return false;
	if (id) *id = d->job.id;
	job_close(d, true);
	return true;
}

void carddo_end(struct carddo *d)
{
	if (d->job.on) job_close(d, true);
}

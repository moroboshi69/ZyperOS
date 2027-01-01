/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DIATOM_ONESECTOR_H
#define DIATOM_ONESECTOR_H
/* A new file on an exFAT card whose folder entry lies in one sector.
 *
 * exFAT keeps a file's entry in 3 or more pieces of 32 bytes, one after the
 * other, and they can lie across two sectors of the folder. A rename changes
 * all of them, and the two sectors go to the card one after the other. Linux
 * gives the new name the old one's own place when it needs no more pieces
 * (fs/exfat/namei.c, exfat_rename_file), so a file that is to take a name by
 * a rename is made where its entry is in one sector: a sector is written
 * whole or not at all.
 *
 * Where an entry lies is asked of the folder's reading, not of a kernel's
 * version. A reading may start at any multiple of 32, and passes over all
 * that is no file's first piece (exfat_readdir, the same from 4.9 to 7.1). So
 * the last place from which the file is still the first one named is its
 * first piece. The position a reading gives with a name does not say it: it
 * is behind the first piece on one kernel, behind the entry on another, and
 * after the last file it is past the removed ones that follow.
 *
 * On another kind of card, or where the place is not known, the file is left
 * as it was made. Nothing here is written out: that is the caller's. */
#include "leftover.h"
#include "safemove.h"

#include <stdbool.h>

/* When `st`'s file was written, to the nanosecond */
static inline struct timespec *onesector_time(struct stat *st)
{
#ifdef __APPLE__
	return &st->st_mtimespec;
#else
	return &st->st_mtim;
#endif
}

/* Whether `a` was written after `b` */
static inline bool onesector_newer(struct stat *a, struct stat *b)
{
	const struct timespec *x = onesector_time(a), *y = onesector_time(b);

	return x->tv_sec != y->tv_sec ? x->tv_sec > y->tv_sec : x->tv_nsec > y->tv_nsec;
}

/* The pieces of `name`'s entry: two, and one for each 15 of its UTF-16 units */
static inline int onesector_pieces(const char *name)
{
	const unsigned char *p = (const unsigned char *)name;
	int units = 0;

	for (; *p; p++)
		if ((*p & 0xc0) != 0x80) units += *p >= 0xf0 ? 2 : 1;
	return 2 + (units + 14) / 15;
}

#ifdef __linux__
#include <stdint.h>
#include <sys/statfs.h>
#include <sys/syscall.h>

#define ONESECTOR_EXFAT  0x2011BAB0L   /* EXFAT_SUPER_MAGIC */
#define ONESECTOR_PIECE  32
#define ONESECTOR_SECTOR 512
#define ONESECTOR_TRIES  9             /* as many as there are kept names of 3 pieces */

/* getdents64(2)'s record: the inode, the position after it, its length, its
 * type, its name */
#define ONESECTOR_AT_POS  8
#define ONESECTOR_AT_LEN  16
#define ONESECTOR_AT_NAME 19

/* Whether the folder `dir` is on an exFAT card */
static inline bool onesector_card(int dir)
{
	struct statfs fs;

	return !fstatfs(dir, &fs) && (unsigned long)fs.f_type == (unsigned long)ONESECTOR_EXFAT;
}

/* Whether `name` is the first file a reading from `pos` gives. -1 not known */
static inline int onesector_first(int fd, off_t pos, const char *name)
{
	_Alignas(8) char b[1100];   /* one name of 255 units, at the least */
	uint16_t len;
	long n, at;

	if (lseek(fd, pos, SEEK_SET) != pos) return -1;
	n = syscall(SYS_getdents64, fd, b, sizeof b);
	if (n < 0) return -1;
	for (at = 0; at < n; at += len) {
		const char *got = b + at + ONESECTOR_AT_NAME;

		memcpy(&len, b + at + ONESECTOR_AT_LEN, sizeof len);
		if (!len) return -1;
		if (strcmp(got, ".") && strcmp(got, "..")) return !strcmp(got, name);
	}
	return 0;
}

/* Where the entry of the file `name` begins in the folder open at `fd`, in
 * bytes. -1 not known */
static inline off_t onesector_place(int fd, const char *name)
{
	_Alignas(8) char b[8192];
	/* 32, as 0 gives the dots and 2 is theirs too */
	off_t from = ONESECTOR_PIECE, to = -1;
	uint16_t len;
	int64_t pos;
	bool any = false;
	long n, at;
	int r;

	if (lseek(fd, 0, SEEK_SET)) return -1;
	while (to < 0 && (n = syscall(SYS_getdents64, fd, b, sizeof b)) > 0)
		for (at = 0; to < 0 && at < n; at += len) {
			const char *got = b + at + ONESECTOR_AT_NAME;

			memcpy(&pos, b + at + ONESECTOR_AT_POS, sizeof pos);
			memcpy(&len, b + at + ONESECTOR_AT_LEN, sizeof len);
			if (!len) return -1;
			if (!strcmp(got, ".") || !strcmp(got, "..")) continue;
			pos = (pos + ONESECTOR_PIECE - 1) / ONESECTOR_PIECE * ONESECTOR_PIECE;
			if (!strcmp(got, name)) to = pos;
			else {
				from = pos;
				any = true;
			}
		}
	if (to < 0) return -1;
	if ((r = onesector_first(fd, from, name)) < 0) return -1;
	/* The folder's first file, and not found from 32 on: it is at its start */
	if (!r) return any ? -1 : 0;
	/* From `from` it is the first one named, from `to` it is not */
	while (to - from > ONESECTOR_PIECE) {
		off_t mid = (from + to) / 2 / ONESECTOR_PIECE * ONESECTOR_PIECE;

		if ((r = onesector_first(fd, mid, name)) < 0) return -1;
		if (r) from = mid;
		else to = mid;
	}
	return from;
}

/* Whether the entry of `name` in the folder `dir` lies over two sectors, and
 * could lie in one. 0 too on another kind of card, or where it is not known */
static inline bool onesector_split(int dir, const char *name)
{
	const int size = onesector_pieces(name) * ONESECTOR_PIECE;
	off_t at;
	int fd;

	if (size > ONESECTOR_SECTOR || !onesector_card(dir)) return false;
	/* Its own position in the folder, not `dir`'s */
	fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd < 0) return false;
	at = onesector_place(fd, name);
	close(fd);
	return at >= 0 && at % ONESECTOR_SECTOR + size > ONESECTOR_SECTOR;
}

/* The next numbered kept name from *nth on, in `out`. One digit alone: with
 * two the name needs a piece more than the shortest .tmp has. One that is
 * there and empty is a place kept for an earlier save: it holds nothing,
 * and is taken away. False when there is none */
static inline bool onesector_keeper(int dir, char *out, size_t n, int *nth)
{
	struct stat st;

	for (; *nth <= 9; ++*nth) {
		if (!leftover_nth_name(out, n, NULL, *nth)) return false;
		if (fstatat(dir, out, &st, AT_SYMLINK_NOFOLLOW)) {
			if (errno != ENOENT) return false;
		} else if (!S_ISREG(st.st_mode) || st.st_size || unlinkat(dir, out, 0)) continue;
		++*nth;
		return true;
	}
	return false;
}

/* The file `name` in `dir`, just made, empty, and open for writing at `fd`:
 * made again further on until its entry is in one sector. The file made
 * before keeps its place meanwhile, empty, under a kept name, which no start
 * takes for a save and Sync leaves out. On a full card the kept places are
 * given back, and the file is made there again. `*split`: its entry lies over
 * two sectors all the same, though it could lie in one.
 *
 * The folder is then written out before the file has a byte. A folder ends at
 * its first place that was never used, and the sectors of a folder go to the
 * card in any order: with the file's own there before those of the places it
 * passed over, it would lie behind the folder's end, where nothing finds it,
 * and be a file again as soon as those places are used, on data that is
 * another file's by then. Empty, it has none. A folder that can't be written
 * out gets no save. The descriptor to write to, or -1 with errno */
static inline int onesector_new(int dir, const char *name, int fd, bool *split)
{
	char kept[ONESECTOR_TRIES][NAME_MAX + 1];
	struct stat st;
	int n = 0, nth = 1, err;
	bool again, made;

	while ((*split = onesector_split(dir, name)) && n < ONESECTOR_TRIES &&
	       onesector_keeper(dir, kept[n], sizeof kept[n], &nth) &&
	       !safemove_rename_new(dir, name, dir, kept[n])) {
		n++;
		close(fd);
		fd = openat(dir, name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
		if (fd < 0) break;
	}
	err = errno;
	again = n && fd < 0;
	made = n > 0;
	/* Still the empty one made here, and not another write's kept file */
	while (n--)
		if (!fstatat(dir, kept[n], &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode) && !st.st_size)
			unlinkat(dir, kept[n], 0);
	if (again) {
		fd = openat(dir, name, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
		err = errno;
	}
	if (made && fd >= 0 && SAFEMOVE_FSYNC(dir)) {
		safemove_close(fd);
		return -1;
	}
	errno = err;
	return fd;
}

/* Whether the folder `dir` has the name `name` twice. The start then keeps
 * the newer one (save.c, one_of_two) */
static inline bool onesector_twice(int dir, const char *name)
{
	struct dirent *e;
	int fd, n = 0;
	DIR *d;

	if (!onesector_card(dir)) return false;
	fd = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd < 0) return false;
	if (!(d = fdopendir(fd))) {
		close(fd);
		return false;
	}
	while (n < 2 && (e = readdir(d)))
		if (!strcasecmp(e->d_name, name)) n++;
	closedir(d);
	return n > 1;
}
#else
static inline int onesector_new(int dir, const char *name, int fd, bool *split)
{
	(void)dir, (void)name;
	*split = false;
	return fd;
}
static inline bool onesector_twice(int dir, const char *name)
{
	(void)dir, (void)name;
	return false;
}
#endif
#endif

/* SPDX-License-Identifier: MIT */
/* fops.c: see fops.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* syscall(), for the rename that must find its name free */
#endif
#include "fops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#ifdef __APPLE__
#include <sys/stdio.h>
#endif

/* What goes to the card in one write, and between two looks at fop_stop */
#define PIECE (256 * 1024)

/* macOS names the two times of a file its own way */
#ifdef __APPLE__
#define ST_ATIME(st) ((st).st_atimespec)
#define ST_MTIME(st) ((st).st_mtimespec)
#else
#define ST_ATIME(st) ((st).st_atim)
#define ST_MTIME(st) ((st).st_mtim)
#endif

/* One of the paths the caller named */
struct item {
	char       *path;   /* as given, with no slash at its end */
	const char *name;   /* its last part */
	long        files;  /* what is in it */
	long long   bytes;
	bool        beside; /* a copy into the folder it is in: always kept beside */
	bool        far;    /* a move to another card: a copy, then a removal */
};

struct fop {
	fop_kind     kind;
	fop_hooks    hooks;
	fop_clash    way;
	struct item *items;
	int          n;
	char        *dest;

	pthread_mutex_t lock;   /* over `progress` */
	fop_progress    progress;
	atomic_bool     stop;
	bool            ran;

	/* The run. `res.state` is FOP_PLANNED while it goes on. */
	unsigned char *piece;
	fop_result     res;

	/* What moved (fop_keep_moves) */
	bool       keeps;
	fop_moved *moved;
	int        nmoved, moved_room;
};

/* ---- Small things ---- */

/* "dir/name", the caller's to free; NULL with no memory */
static char *join(const char *dir, const char *name)
{
	size_t a = strlen(dir), b = strlen(name);
	char *out = malloc(a + b + 2);

	if (!out) return NULL;
	memcpy(out, dir, a);
	/* "/" is the one folder whose name ends with the slash already */
	if (a && dir[a - 1] != '/') out[a++] = '/';
	memcpy(out + a, name, b + 1);
	return out;
}

static fop_err err_of(int sys)
{
	switch (sys) {
	case ENOSPC:
#ifdef EDQUOT
	case EDQUOT:
#endif
		return FOP_E_ROOM;
	case ENOENT:
	case ENOTDIR:
	case ENODEV:
	case ENXIO:
		return FOP_E_GONE;
	case ENAMETOOLONG:
	case EILSEQ:
		return FOP_E_NAME;
	/* A write the system refuses: a read-only card or folder, or one
	 * this program may not write into */
	case EROFS:
	case EACCES:
		return FOP_E_KEPT;
	case ENOMEM:
		return FOP_E_MEMORY;
	default:
		return FOP_E_IO;
	}
}

/* The run ends here with an error. The first one is the one that is told. */
static bool fail(fop *job, fop_err err, int sys, const char *path)
{
	if (job->res.state != FOP_PLANNED) return false;
	job->res.state = FOP_FAILED;
	job->res.err = err;
	job->res.sys = sys;
	snprintf(job->res.path, sizeof job->res.path, "%s", path ? path : "");
	return false;
}

static bool fail_sys(fop *job, int sys, const char *path)
{
	return fail(job, err_of(sys), sys, path);
}

/* What a failure to read is: a file or a folder that may not be read is
 * no place the system keeps from being written */
static fop_err err_of_read(int sys)
{
	return sys == EACCES ? FOP_E_IO : err_of(sys);
}

static bool fail_read(fop *job, int sys, const char *path)
{
	return fail(job, err_of_read(sys), sys, path);
}

/* Whether the system keeps the folder `dir` from being written into */
static bool kept(const char *dir)
{
	return access(dir, W_OK) && (errno == EROFS || errno == EACCES);
}

/* Whether the run is over: failed, or asked to stop. Looked at between
 * two pieces of a file and between two entries, where nothing is half done. */
static bool halt(fop *job)
{
	if (job->res.state == FOP_PLANNED && atomic_load(&job->stop)) job->res.state = FOP_STOPPED;
	return job->res.state != FOP_PLANNED;
}

/* Put the names a folder holds on the card. -1 with errno. */
static int sync_dir(const fop_hooks *hooks, const char *dir)
{
	int fd, r, sys;

	if (hooks && hooks->sync) return hooks->sync(hooks->ctx, dir);
	if ((fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) return -1;
	r = fsync(fd);
	sys = errno;
	close(fd);
	errno = sys;
	return r;
}

int fop_sync_entry(const fop_hooks *hooks, const char *path)
{
	struct stat st;
	int fd, r, sys;

	if (hooks && hooks->sync_entry) return hooks->sync_entry(hooks->ctx, path);
	if (lstat(path, &st)) return -1;
	/* A link would open what it leads to, and a pipe waits for its other
	 * end: neither has a content of its own to put on the card */
	if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) return 0;
	if ((fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC)) < 0) return -1;
	r = fsync(fd);
	sys = errno;
	close(fd);
	errno = sys;
	return r;
}

/* What a rename changed, put on the card: the entry that is now at `path` in
 * the folder `dir`, and the folder `left` it came from, NULL where that is
 * the same one. -1 with errno, and what comes after the one that failed is
 * not asked for.
 *
 * The order is the one that leaves a whole entry on the card wherever the
 * power goes. Linux's vfat makes the new name with no clusters and no size
 * (vfat_rename, vfat_add_entry) and has the real ones in the entry's own
 * inode, which only a sync of the file or the folder itself writes
 * (__fat_write_inode). Each folder's names are its own blocks, and its sync
 * writes no other's (fat_file_fsync). So the entry first: a folder synced
 * before it has an empty file under the new name, and where that folder has
 * the old name's removal too, the file is lost. The folder it left last:
 * until then a power loss leaves the entry under both names, and after it
 * under the new one. exFAT copies clusters and size with the name, and its
 * sync writes the whole card: there the first of the three does it all. */
static int confirm(const fop_hooks *hooks, const char *path, const char *dir, const char *left)
{
	if (fop_sync_entry(hooks, path) || sync_dir(hooks, dir)) return -1;
	return left ? sync_dir(hooks, left) : 0;
}

static void went(fop *job, long files, long long bytes)
{
	pthread_mutex_lock(&job->lock);
	job->progress.files_done += files;
	job->progress.bytes_done += bytes;
	pthread_mutex_unlock(&job->lock);
}

/* Whether the card things go to has room for `bytes` more, with the room
 * that is kept. False with errno, 0 where the card answered and has not. */
static bool room_for(const fop *job, long long bytes)
{
	struct statvfs card;
	long long room;

	errno = 0;
	if (!bytes) return true;
	if (job->hooks.free_bytes) {
		room = job->hooks.free_bytes(job->hooks.ctx, job->dest);
	} else {
		if (statvfs(job->dest, &card)) return false;
		room = (long long)card.f_bavail * (long long)card.f_frsize;
	}
	errno = 0;
	return room - bytes >= FOP_ROOM_KEPT;
}

/* The bytes a job writes: those of a copy, and of a move to another card */
static long long writes(const fop *job)
{
	long long bytes = 0;

	for (int i = 0; i < job->n; i++)
		if (job->kind == FOP_COPY || job->items[i].far) bytes += job->items[i].bytes;
	return bytes;
}

static void tick(fop *job)
{
	if (job->hooks.tick) job->hooks.tick(job->hooks.ctx);
}

static int by_bytes(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

static void free_names(char **names, int n)
{
	for (int i = 0; i < n; i++) free(names[i]);
	free(names);
}

/* The names in a folder, in their order by bytes, the caller's to free
 * with free_names. All of them are read before any is used: a folder that
 * loses or gains entries while it is read may pass some by. -1 with errno. */
static int list_dir(const char *dir, char ***out)
{
	char **names = NULL, **more;
	int n = 0, room = 0, sys;
	struct dirent *e;
	DIR *d = opendir(dir);

	if (!d) return -1;
	for (;;) {
		errno = 0;
		if (!(e = readdir(d))) break;
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (n == room) {
			room = room ? room * 2 : 32;
			if (!(more = realloc(names, (size_t)room * sizeof *names))) {
				errno = ENOMEM;
				break;
			}
			names = more;
		}
		if (!(names[n] = strdup(e->d_name))) {
			errno = ENOMEM;
			break;
		}
		n++;
	}
	sys = errno;
	closedir(d);
	if (sys) {
		free_names(names, n);
		errno = sys;
		return -1;
	}
	if (n) qsort(names, (size_t)n, sizeof *names, by_bytes);
	*out = names;
	return n;
}

/* The real path of the folder `path` is in, the caller's to free; NULL
 * with errno */
static char *real_parent(const char *path)
{
	const char *slash = strrchr(path, '/');
	char *dir, *real;

	if (!slash) return realpath(".", NULL);
	if (slash == path) return strdup("/");
	if (!(dir = strndup(path, (size_t)(slash - path)))) return NULL;
	real = realpath(dir, NULL);
	free(dir);
	return real;
}

/* The files under `path` and their bytes, added to what is there. Links
 * are not gone through. False with errno. */
static bool tally(const char *path, long *files, long long *bytes)
{
	struct stat st;
	char **names;
	bool ok = true;
	int n;

	if (lstat(path, &st)) return false;
	if (S_ISREG(st.st_mode)) {
		++*files;
		*bytes += st.st_size;
	}
	if (!S_ISDIR(st.st_mode)) return true;
	if ((n = list_dir(path, &names)) < 0) return false;
	for (int i = 0; i < n && ok; i++) {
		char *child = join(path, names[i]);

		if (!child) errno = ENOMEM;
		ok = child && tally(child, files, bytes);
		free(child);
	}
	free_names(names, n);
	return ok;
}

/* ---- A name that must be free ---- */

/* The kernel's own number for it, where the C library's headers are older
 * than the call */
#if defined(__linux__) && !defined(RENAME_NOREPLACE)
#define RENAME_NOREPLACE (1 << 0)
#endif

/* rename(2) for a name the job found free: it never lands on an entry
 * another program made there since the job looked. -1 with EEXIST where one
 * is there now, and nothing is changed. */
static int rename_new(const char *from, const char *to)
{
	struct stat st;

#if defined(__linux__) && defined(SYS_renameat2)
	if (!syscall(SYS_renameat2, AT_FDCWD, from, AT_FDCWD, to, RENAME_NOREPLACE)) return 0;
	/* A kernel before 3.15 has no such call (ENOSYS), and a file system
	 * that does not know the flag says EINVAL: an out-of-tree exFAT or
	 * FAT driver on an old kernel. Any other answer is the rename's own. */
	if (errno != ENOSYS && errno != EINVAL) return -1;
#elif defined(__APPLE__)
	if (!renamex_np(from, to, RENAME_EXCL)) return 0;
	/* A volume that cannot do it says ENOTSUP */
	if (errno != ENOTSUP && errno != EINVAL) return -1;
#endif
	/* No such call here: look, then rename. Between the two another
	 * program can still take the name, and this file system has nothing
	 * that closes that. */
	if (!lstat(to, &st)) {
		errno = EEXIST;
		return -1;
	}
	if (errno != ENOENT) return -1;
	return rename(from, to);
}

int fop_rename_free(const char *from, const char *to)
{
	return rename_new(from, to);
}

/* `from` gets the name `to`, which must be free but for the entry's own name
 * under another spelling (`own`). -1 with errno. */
static int renamed(const fop_hooks *hooks, const char *from, const char *to, bool own)
{
	if (hooks && hooks->rename) return hooks->rename(hooks->ctx, from, to);
	return own ? rename(from, to) : rename_new(from, to);
}

/* ---- One file under two names ----
 *
 * The power gone between the syncs of a rename can leave the entry under both
 * names, on FAT and exFAT, over the same clusters. To remove either, or to
 * write over it, frees the other's: seen on both, the other cannot be read
 * then and the card goes read-only. To rename one of them frees nothing.
 * Only a card check with Repair separates the two.
 *
 * So there are two judgments, made before anything is removed or written
 * over. What can be an entry's second name is renamed to a hidden name of
 * that entry's, in its folder (fop_spare), and a name of that kind is never
 * listed, removed, replaced or copied. The entry has the same data still: so
 * where one of its hidden names can be on it, the entry is renamed to the
 * next one itself, in place of being removed or written over
 * (fop_step_aside). The name's form and its
 * test are the launcher's, src/leftover.h (leftover_kept_name,
 * leftover_kept_of), so that its sweeps and these know each other's: change
 * them there and here together. It names the entry the bytes are of, since a
 * Repair leaves one of the two names with nothing in it, and the launcher
 * gives an empty file its bytes back by that name. */

#define KEPT ".zyperos-kept"
/* The names this engine gives one entry there: .name.zyperos-kept, then 2 to 9 */
#define KEPT_MOST 9
/* ...and the numbers such a name can have: the launcher and the system give
 * more than nine, up to 9999 (src/leftover.h, LEFTOVER_KEPT_MAX), and each
 * of theirs is one here too. The test under this is the app's own writing
 * of that rule, with no line of the launcher's header; check-files holds
 * the two to the same answer for every name. */
#define KEPT_NUMBERS 9999
#define KEPT_DIGITS 4   /* as long as that is written */
/* What is read at each end of two files to tell them apart, where not all is */
#define ENDS (64 * 1024)

bool fop_kept(const char *name)
{
	const char *at = NULL, *p = name;
	size_t digits;

	/* A dot, the owner's name, the word, and then nothing or a number */
	if (name[0] != '.') return false;
	while ((p = strstr(p + 1, KEPT))) at = p;
	if (!at || at == name + 1) return false;
	at += sizeof KEPT - 1;
	digits = strspn(at, "0123456789");
	if (at[digits]) return false;
	if (!digits) return true;
	/* The number: 2 to 9999, written with no zero first */
	if (digits > KEPT_DIGITS || at[0] == '0') return false;
	return !(digits == 1 && at[0] == '1');
}

static bool is_part(const char *name)
{
	return !strncmp(name, FOP_PART_PREFIX, strlen(FOP_PART_PREFIX));
}

/* Whether two files of `size` bytes have the same ones: all of them, or with
 * `all` false those at their two ends, for a look that is not to take long.
 * True where one cannot be read: it is not known to be another file then. */
static bool same_bytes(const char *a, const char *b, long long size, bool all)
{
	const int x = open(a, O_RDONLY | O_NOFOLLOW | O_CLOEXEC), y = open(b, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	char one[4096], two[4096];
	bool same = true;

	for (long long at = 0; x >= 0 && y >= 0 && at < size && same;) {
		const ssize_t n = pread(x, one, sizeof one, (off_t)at), m = pread(y, two, sizeof two, (off_t)at);

		if (n <= 0 || m <= 0) break;
		same = n == m && !memcmp(one, two, (size_t)n);
		at += n;
		if (!all && at >= ENDS && at < size - ENDS) at = size - ENDS;
	}
	if (x >= 0) close(x);
	if (y >= 0) close(y);
	return same;
}

static bool same_time(const struct stat *a, const struct stat *b)
{
	return ST_MTIME(*a).tv_sec == ST_MTIME(*b).tv_sec && ST_MTIME(*a).tv_nsec == ST_MTIME(*b).tv_nsec;
}

/* Whether the folders `a` and `b` read the same: one folder under two names
 * does, name by name. Two with nothing in them are told by their time. -1
 * with errno. */
static int same_listing(const char *a, const struct stat *x, const char *b, const struct stat *y)
{
	char **one, **two;
	int n, m, same;

	if ((n = list_dir(a, &one)) < 0) return -1;
	if ((m = list_dir(b, &two)) < 0) {
		const int sys = errno;

		free_names(one, n);
		errno = sys;
		return -1;
	}
	same = n == m && (n || same_time(x, y));
	for (int i = 0; i < n && same; i++) {
		char *p = join(a, one[i]), *q = join(b, two[i]);
		struct stat s, t;

		same = !strcmp(one[i], two[i]) && p && q && !lstat(p, &s) && !lstat(q, &t) && s.st_size == t.st_size &&
		       (s.st_mode & S_IFMT) == (t.st_mode & S_IFMT) && same_time(&s, &t);
		free(p);
		free(q);
	}
	free_names(one, n);
	free_names(two, m);
	return same;
}

/* Whether `a` can be `b` under a second name: 1 or 0, -1 with errno. What the
 * card has under the two is the same then, its size, its time and its bytes.
 * An empty `b` of that time counts too: a Repair leaves the bytes under one
 * name and empties the other (spare_one takes an empty one of the entry's own
 * name at any time). A file with nothing in it has nothing to free.
 * The number of a file tells nothing: FAT and exFAT keep none, and Linux
 * gives each name one of its own after a mount (iunique, in fat_build_inode
 * and exfat_build_inode). */
static int twin(const char *a, const struct stat *x, const char *b, const struct stat *y)
{
	if (S_ISDIR(x->st_mode)) return S_ISDIR(y->st_mode) ? same_listing(a, x, b, y) : 0;
	if (!S_ISREG(x->st_mode) || !S_ISREG(y->st_mode) || !x->st_size || !same_time(x, y)) return 0;
	return !y->st_size || (x->st_size == y->st_size && same_bytes(a, b, x->st_size, false));
}

/* The nth hidden name of the entry `name`, into `file` of FOP_NAME_MAX + 1
 * bytes. False where it is too long for a name. */
static bool hidden_name(char *file, const char *name, int nth)
{
	const int n = nth > 1 ? snprintf(file, FOP_NAME_MAX + 1, ".%s" KEPT "%d", name, nth) : snprintf(file, FOP_NAME_MAX + 1, ".%s" KEPT, name);

	return n > 0 && n <= FOP_NAME_MAX;
}

/* `path` renamed to a hidden name of the entry `name` in `dir`: 1, or -1 with
 * errno. A folder is renamed as one: its own entry is written, and not those
 * of what is in it, which can be under two names each. `held`, where it is
 * asked for: the path it has now, for free(), also where the rename was done
 * and the card did not confirm it (-1). */
static int put_aside(const fop_hooks *hooks, const char *path, const char *dir, const char *name, char **held)
{
	char file[FOP_NAME_MAX + 1], *left = real_parent(path);
	int r = -1, sys;

	if (!left) return -1;
	errno = EEXIST;
	for (int nth = 1; nth <= KEPT_MOST && r && errno == EEXIST; nth++) {
		char *to;

		if (!hidden_name(file, name, nth)) {
			errno = ENAMETOOLONG;
			break;
		}
		if (!(to = join(dir, file))) {
			errno = ENOMEM;
			break;
		}
		if (!(r = renamed(hooks, path, to, false))) {
			const bool sure = !confirm(hooks, to, dir, strcmp(left, dir) ? left : NULL);

			sys = errno;
			if (held) *held = to;
			else free(to);
			errno = sys;
			if (sure) break;
			/* The name is given, and the card did not say so */
			if (errno == EEXIST) errno = EIO;
			r = -1;
			break;
		}
		sys = errno;
		free(to);
		errno = sys;
	}
	sys = errno;
	free(left);
	errno = sys;
	return r ? -1 : 1;
}

/* Whether one of the hidden names of the entry `path` can be on its data: 1
 * or 0, -1 with errno. A file by its size and its time, to the second, which
 * a rename keeps; its bytes are not read, since a second name too many put
 * aside costs room and one missed costs the card. A folder by what it lists.
 * The names are given from the first on, each where the one before is taken,
 * so the first that is not there is the end of them. Where the entry's name
 * is too long for one of its own, the launcher gives a number alone. */
static int has_second(const char *path, const struct stat *it)
{
	const char *slash = strrchr(path, '/'), *name = slash ? slash + 1 : path;
	char file[FOP_NAME_MAX + 1], digits[12], *dir;
	bool own = true;
	int r = 0;

	/* What has no data of its own on the card has none to share */
	if (!S_ISDIR(it->st_mode) && (!S_ISREG(it->st_mode) || !it->st_size)) return 0;
	if (!(dir = real_parent(path))) return -1;
	for (int nth = 1; !r && nth <= KEPT_NUMBERS; nth++) {
		struct stat st;
		char *there;

		if (own && !hidden_name(file, name, nth)) {
			own = false;
			nth = 1;
		}
		if (!own) {
			snprintf(digits, sizeof digits, "%d", nth);
			hidden_name(file, digits, 1);
		}
		if (!(there = join(dir, file))) {
			errno = ENOMEM;
			r = -1;
		} else if (lstat(there, &st)) {
			const int sys = errno;

			free(there);
			free(dir);
			errno = sys;
			return sys == ENOENT ? 0 : -1;
		} else if (S_ISDIR(it->st_mode)) {
			r = S_ISDIR(st.st_mode) ? same_listing(path, it, there, &st) : 0;
		} else {
			r = S_ISREG(st.st_mode) && st.st_size == it->st_size && ST_MTIME(st).tv_sec == ST_MTIME(*it).tv_sec;
		}
		if (r < 0) {
			const int sys = errno;

			free(there);
			free(dir);
			errno = sys;
			return -1;
		}
		free(there);
	}
	free(dir);
	return r;
}

int fop_step_aside(const char *path, const fop_hooks *hooks, char **held)
{
	const char *slash = strrchr(path, '/');
	char *dir, *now = NULL;
	struct stat it;
	int r, sys;

	if (held) *held = NULL;
	if (lstat(path, &it)) return errno == ENOENT ? 0 : -1;
	if ((r = has_second(path, &it)) < 1) return r;
	if (!(dir = real_parent(path))) return -1;
	r = put_aside(hooks, path, dir, slash ? slash + 1 : path, &now);
	sys = errno;
	if (r < 0 && now) {
		fop_step_back(now, path, hooks);
	} else if (r > 0 && held) {
		*held = now;
	} else {
		free(now);
	}
	free(dir);
	errno = sys;
	return r;
}

void fop_step_back(char *held, const char *path, const fop_hooks *hooks)
{
	const int sys = errno;
	char *dir = held ? real_parent(path) : NULL;

	/* Where the card takes no rename back, it is whole under its hidden name */
	if (held && !renamed(hooks, held, path, false) && dir) (void)confirm(hooks, path, dir, NULL);
	free(dir);
	free(held);
	errno = sys;
}

int fop_remove(const char *path, const fop_hooks *hooks)
{
	const int r = fop_step_aside(path, hooks, NULL);

	return r ? r : unlink(path);
}

static int spare_each(const fop_hooks *hooks, const char *from, const char *dir);

/* fop_spare for one entry `path`, among those of `dir`: it can have landed
 * under another name, beside one of its own. 1: put aside. 0: it is no
 * entry's second name, and nothing in it is. -1 with errno. */
static int spare_one(const fop_hooks *hooks, const char *path, const char *dir)
{
	const char *slash = strrchr(path, '/'), *name = slash ? slash + 1 : path;
	char *own = NULL, *real = NULL, **names;
	struct stat it, st;
	int n, r = 0;

	if (lstat(path, &it)) return errno == ENOENT ? 0 : -1;
	if ((n = list_dir(dir, &names)) < 0) return -1;
	/* `path` can be an entry of `dir` itself: that one is not another */
	if (!(own = real_parent(path)) || !(real = realpath(dir, NULL))) r = -1;
	for (int i = 0; i < n && !r; i++) {
		char *there;

		if (is_part(names[i]) || fop_kept(names[i]) || (!strcmp(names[i], name) && !strcmp(own, real))) continue;
		if (!(there = join(dir, names[i]))) {
			errno = ENOMEM;
			r = -1;
		} else if (lstat(there, &st)) {
			r = -1;
		} else if ((r = twin(path, &it, there, &st)) == 1) {
			r = put_aside(hooks, path, dir, names[i], NULL);
		} else if (!r && S_ISREG(it.st_mode) && S_ISREG(st.st_mode) && it.st_size && !st.st_size && !strcmp(names[i], name)) {
			/* An emptied file of this entry's own name, of whatever time:
			 * the time a Repair leaves it is not known. Only what says by
			 * its name whose it is; a loose part names nobody, and an
			 * empty file beside it would keep every cut copy for good */
			r = put_aside(hooks, path, dir, names[i], NULL);
		} else if (!r && S_ISDIR(it.st_mode) && S_ISDIR(st.st_mode) && !strcmp(names[i], name)) {
			/* Put into the folder of its name, an entry at a time */
			r = spare_each(hooks, path, there);
		}
		free(there);
	}
	free(own);
	free(real);
	free_names(names, n);
	return r;
}

/* ...and for each entry of the folder `from`: 0, or -1 with errno */
static int spare_each(const fop_hooks *hooks, const char *from, const char *dir)
{
	char **names;
	const int n = list_dir(from, &names);
	int bad = n < 0 ? -1 : 0;

	for (int i = 0; i < n && !bad; i++) {
		char *path;

		if (fop_kept(names[i])) continue;
		if (!(path = join(from, names[i]))) errno = ENOMEM;
		if (!path || spare_one(hooks, path, dir) < 0) bad = -1;
		free(path);
	}
	if (n >= 0) {
		const int sys = errno;

		free_names(names, n);
		errno = sys;
	}
	return bad;
}

int fop_spare(const char *left, const char *dir, const fop_hooks *hooks)
{
	const char *slash = strrchr(left, '/');
	char **names;
	struct stat st;
	int n, bad;

	if (lstat(left, &st)) return errno == ENOENT ? 0 : -1;
	if (!S_ISDIR(st.st_mode) || !is_part(slash ? slash + 1 : left)) return spare_one(hooks, left, dir);
	/* An unpack's part folder is no entry's second name, and what is in it
	 * was going to `dir`; for a folder unpacked into the one made for it, what
	 * is in that folder */
	if (spare_each(hooks, left, dir) || (n = list_dir(left, &names)) < 0) return -1;
	bad = 0;
	for (int i = 0; i < n && !bad; i++) {
		char *path = join(left, names[i]);

		if (!path) errno = ENOMEM;
		if (!path || lstat(path, &st)) bad = -1;
		else if (S_ISDIR(st.st_mode)) bad = spare_each(hooks, path, dir);
		free(path);
	}
	free_names(names, n);
	return bad;
}

/* Whether `path` is an item of `job`, or a folder over one: the part folder
 * of the unpack that goes on, whose entries are the items. By their real
 * paths, since a folder has many names. */
static bool is_taken(const fop *job, const char *path)
{
	char *real = realpath(path, NULL);
	const size_t len = real ? strlen(real) : 0;
	bool taken = false;

	for (int k = 0; real && k < job->n && !taken; k++) {
		char *in = real_parent(job->items[k].path);

		taken = in && ((!strncmp(in, real, len) && (!in[len] || in[len] == '/')) ||
		               (!strncmp(real, in, strlen(in)) && real[strlen(in)] == '/' && !strcmp(real + strlen(in) + 1, job->items[k].name)));
		free(in);
	}
	free(real);
	return taken;
}

/* fop_spare_in, but for what `job` is told to take */
static int spare_in(const fop_hooks *hooks, const char *dir, const fop *job)
{
	char **names;
	const int n = list_dir(dir, &names);
	int bad = 0, sys;

	/* A folder that cannot be read has no leftover that is known of */
	for (int i = 0; i < n && !bad; i++) {
		char *path;

		if (!is_part(names[i])) continue;
		if (!(path = join(dir, names[i]))) errno = ENOMEM;
		if (!path || (!(job && is_taken(job, path)) && fop_spare(path, dir, hooks) < 0)) bad = -1;
		free(path);
	}
	sys = errno;
	if (n >= 0) free_names(names, n);
	errno = sys;
	return bad;
}

int fop_spare_in(const char *dir, const fop_hooks *hooks)
{
	return spare_in(hooks, dir, NULL);
}

/* ...and in each folder over `dir` on its card: a part folder further up can
 * have what is in here */
static bool spare_up(fop *job, const char *dir)
{
	char *at = realpath(dir, NULL), *slash;
	struct stat st, up;
	bool ok = true;

	if (!at || lstat(at, &st)) {
		free(at);
		return true;   /* What reads it next says why */
	}
	while (ok) {
		if (spare_in(&job->hooks, at, job)) ok = fail_sys(job, errno, at);
		if (!(slash = strrchr(at, '/')) || slash == at) break;
		*slash = '\0';
		if (lstat(at, &up) || up.st_dev != st.st_dev) break;
	}
	free(at);
	return ok;
}

/* ---- Names that are there already ---- */

static bool free_name(const char *dir, const char *name, bool folder, char *out, size_t room)
{
	const char *dot = folder ? NULL : strrchr(name, '.');
	size_t len = strlen(name), stem;
	char tail[FOP_NAME_MAX + 16];
	struct stat st;
	char *path;
	int sys;

	if (!(path = join(dir, name))) return false;
	sys = lstat(path, &st) ? errno : 0;
	free(path);
	if (sys == ENOENT) {
		if (len >= room) return false;
		memcpy(out, name, len + 1);
		return true;
	}
	if (sys) return false;

	/* The number goes before a file's ending: what follows its last dot,
	 * where that is not its first byte and has no space in it */
	if (dot == name || (dot && strchr(dot, ' '))) dot = NULL;
	stem = dot ? (size_t)(dot - name) : len;
	for (int k = 2; k < 10000; k++) {
		size_t t = (size_t)snprintf(tail, sizeof tail, " %d%s", k, dot ? dot : ""), keep = stem;

		/* A name holds FOP_NAME_MAX bytes: the stem gives way, at a whole
		 * character */
		if (t >= FOP_NAME_MAX) return false;
		if (keep + t > FOP_NAME_MAX) {
			keep = FOP_NAME_MAX - t;
			while (keep && ((unsigned char)name[keep] & 0xC0) == 0x80) keep--;
		}
		if (!keep || keep + t >= room) return false;
		memcpy(out, name, keep);
		memcpy(out + keep, tail, t + 1);
		if (!(path = join(dir, out))) return false;
		sys = lstat(path, &st) ? errno : 0;
		free(path);
		if (sys) return sys == ENOENT;
	}
	return false;
}

/* A folder that entries land in */
struct level {
	const char *dir;
	/* Where a name that is there is replaced: the names the folder had
	 * before this job put anything in it, in their order, and which of
	 * them the job has landed on. Only a name written the same, and only
	 * once: two entries of one job (two of one name from two folders, or
	 * two names that are one to this card) never land on each other. */
	char **was;
	bool  *used;
	int    n;
	bool   replace;
	bool   ask;     /* a name that is there ends the run: nobody said which way */
};

static void level_close(struct level *lv)
{
	free_names(lv->was, lv->n);
	free(lv->used);
}

static bool level_open(fop *job, struct level *lv, const char *dir, bool replace, bool ask)
{
	memset(lv, 0, sizeof *lv);
	lv->dir = dir;
	lv->replace = replace;
	lv->ask = ask;
	if (!replace) return true;
	/* Before a file here is written over */
	if (spare_in(&job->hooks, dir, job)) return fail_sys(job, errno, dir);
	if ((lv->n = list_dir(dir, &lv->was)) < 0) {
		lv->n = 0;
		return fail_sys(job, errno, dir);
	}
	if (!(lv->used = calloc((size_t)lv->n + 1, sizeof *lv->used))) return fail(job, FOP_E_MEMORY, ENOMEM, dir);
	return true;
}

enum land {
	LAND_NO,    /* nowhere: the run has failed */
	LAND_NEW,   /* under a name that is free */
	LAND_OVER,  /* a file over the file that is there */
	LAND_INTO   /* a folder's entries into the folder that is there */
};

/* Whether the entry `st` is one of the items the job was given, where it was.
 * Such a thing is never replaced: a folder that is being walked would lose a
 * file before its turn (D/X/X put into D, where what is in it is called X
 * too), and so would an item that comes later. */
static bool is_item(const fop *job, const struct stat *st)
{
	struct stat item;

	for (int i = 0; i < job->n; i++)
		if (!lstat(job->items[i].path, &item) && item.st_dev == st->st_dev && item.st_ino == st->st_ino) return true;
	return false;
}

/* Where `name` lands in a level, and how. `*out` is its path there, the
 * caller's to free. `beside`: never on a name that is there. */
static enum land where(fop *job, struct level *lv, const char *name, bool folder, bool beside, char **out)
{
	char fresh[FOP_NAME_MAX + 1], *path = join(lv->dir, name), **hit;
	struct stat st;

	*out = NULL;
	if (!path) {
		fail(job, FOP_E_MEMORY, ENOMEM, lv->dir);
		return LAND_NO;
	}
	if (lstat(path, &st)) {
		if (errno == ENOENT) {
			*out = path;
			return LAND_NEW;
		}
		fail_sys(job, errno, path);
		free(path);
		return LAND_NO;
	}
	if (!beside && lv->replace && lv->n && (folder ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode)) &&
	    (hit = bsearch(&name, lv->was, (size_t)lv->n, sizeof *lv->was, by_bytes)) && !lv->used[hit - lv->was] &&
	    !is_item(job, &st)) {
		lv->used[hit - lv->was] = true;
		*out = path;
		return folder ? LAND_INTO : LAND_OVER;
	}
	if (!beside && lv->ask) {
		fail(job, FOP_E_CLASH, 0, path);
		free(path);
		return LAND_NO;
	}
	if (!free_name(lv->dir, name, folder, fresh, sizeof fresh)) {
		fail(job, FOP_E_NAME, 0, path);
		free(path);
		return LAND_NO;
	}
	free(path);
	if (!(*out = join(lv->dir, fresh))) {
		fail(job, FOP_E_MEMORY, ENOMEM, lv->dir);
		return LAND_NO;
	}
	return LAND_NEW;
}

/* Give `from` its name `*real` in the folder `dir` with one rename. `over`:
 * the caller said replace, and the file that is there goes: written over, or
 * put aside where it can share its data (fop_step_aside). Otherwise the
 * name was free when the job looked and must be free still: where another
 * program took it meanwhile, both are kept, and `*real` becomes the name
 * beside it. `hook`: a move's rename, where a check stands in for it.
 * 0, or -1 with errno; nothing is changed then. */
static int settle(fop *job, const char *from, const char *dir, char **real, bool over, bool folder, bool hook)
{
	char fresh[FOP_NAME_MAX + 1], *next;
	const char *name;

	/* Each turn is another name, found free a moment before: it ends
	 * unless another program takes every one of them first */
	for (int turn = 0; turn < 100; turn++) {
		char *held = NULL;
		int r;

		if (over && fop_step_aside(*real, &job->hooks, &held) < 0) return -1;
		r = hook && job->hooks.rename ? job->hooks.rename(job->hooks.ctx, from, *real)
		    : over ? rename(from, *real) : rename_new(from, *real);
		if (r) fop_step_back(held, *real, &job->hooks);
		else free(held);
		if (!r || over || errno != EEXIST) return r;
		name = strrchr(*real, '/');
		name = name ? name + 1 : *real;
		if (!free_name(dir, name, folder, fresh, sizeof fresh)) {
			errno = EEXIST;
			return -1;
		}
		if (!(next = join(dir, fresh))) {
			errno = ENOMEM;
			return -1;
		}
		free(*real);
		*real = next;
	}
	errno = EEXIST;
	return -1;
}

/* ---- One file ---- */

/* A part for a file going into `dir`, made with `bits` as any new file is:
 * its open file, and its path in `*part` for free(). -1 with errno. */
static int part_open(const char *dir, mode_t bits, char **part)
{
	static atomic_uint turn;
	struct timespec now;
	char name[sizeof FOP_PART_PREFIX + 16];
	int fd;

	clock_gettime(CLOCK_REALTIME, &now);
	for (int tries = 0; tries < 100; tries++) {
		/* A name no other part has: this process, this moment, this turn */
		unsigned mix = (unsigned)now.tv_nsec ^ ((unsigned)getpid() << 12) ^ (atomic_fetch_add(&turn, 1) * 2654435761u);

		snprintf(name, sizeof name, FOP_PART_PREFIX "%06x", mix & 0xffffffu);
		if (!(*part = join(dir, name))) {
			errno = ENOMEM;
			return -1;
		}
		fd = open(*part, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, bits);
		if (fd >= 0 || errno != EEXIST) {
			if (fd < 0) {
				int sys = errno;

				free(*part);
				*part = NULL;
				errno = sys;
			}
			return fd;
		}
		free(*part);
		*part = NULL;
	}
	errno = EEXIST;
	return -1;
}

/* The bytes of `src` into the folder `dir`, where its path will be `*real`:
 * under a part's name first, on the card, and its own name with one
 * rename. Whatever fails, `*real` is the whole file, or what it was before.
 * `over`: it goes over the file of that name (settle). `move`: `src` is
 * removed, once what landed is seen to be all of it; `*stays` is set where
 * it was put aside there instead (fop_remove), which is asked where its
 * folder has a name put aside (`kept`).
 *
 * The part is made with the file's own bits, as any new file is made and
 * as cp makes its copy, and they are not set again: a card that keeps no
 * bits (FAT, exFAT) has nothing to refuse. */
static bool copy_file(fop *job, const char *src, const char *dir, char **real, bool over, bool move, bool kept, bool *stays)
{
	char *part = NULL;
	struct timespec times[2];
	struct stat st, now;
	long long done = 0;
	bool ok = false, parted = false;
	int in = -1, out = -1;
	ssize_t got, put;

	in = open(src, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (in < 0 || fstat(in, &st)) {
		fail_read(job, errno, src);
		goto end;
	}
	out = part_open(dir, st.st_mode & 0777, &part);
	if (out < 0) {
		fail_sys(job, errno, *real);
		goto end;
	}
	parted = true;

	for (;;) {
		got = read(in, job->piece, PIECE);
		if (got < 0 && errno == EINTR) continue;
		if (got < 0) {
			fail_read(job, errno, src);
			goto end;
		}
		if (!got) break;
		for (ssize_t at = 0; at < got; at += put) {
			size_t rest = (size_t)(got - at);

			put = job->hooks.write ? job->hooks.write(job->hooks.ctx, out, job->piece + at, rest)
			                       : write(out, job->piece + at, rest);
			if (put < 0 && errno == EINTR) {
				put = 0;
				continue;
			}
			/* A card that takes nothing and says nothing is no card */
			if (put <= 0) {
				fail_sys(job, put ? errno : EIO, *real);
				goto end;
			}
			done += put;
			went(job, 0, put);
			tick(job);
			if (halt(job)) goto end;
		}
	}

	/* Its time, then all of it on the card, before it has its name */
	times[0] = ST_ATIME(st);
	times[1] = ST_MTIME(st);
	if (futimens(out, times) || fsync(out) || fstat(out, &now)) {
		fail_sys(job, errno, *real);
		goto end;
	}
	/* What landed, before it has the name and before an original is
	 * removed for it: as many bytes as were sent, or it is no copy */
	if (now.st_size != done) {
		fail(job, FOP_E_IO, 0, *real);
		goto end;
	}
	if (close(out)) {
		out = -1;
		fail_sys(job, errno, *real);
		goto end;
	}
	out = -1;
	/* A file that changed while it was read is not the file that was asked for */
	if (fstat(in, &now) || now.st_size != done) {
		fail(job, FOP_E_IO, 0, src);
		goto end;
	}

	if (settle(job, part, dir, real, over, false, false)) {
		fail_sys(job, errno, *real);
		goto end;
	}
	parted = false;
	job->res.changed = true;
	if (confirm(&job->hooks, *real, dir, NULL)) {
		fail_sys(job, errno, *real);
		goto end;
	}
	if (move) {
		const int gone = kept ? fop_remove(src, &job->hooks) : unlink(src);

		if (gone < 0) {
			fail_sys(job, errno, src);
			goto end;
		}
		if (gone) *stays = true;
		tick(job);
	}
	went(job, 1, 0);
	ok = true;

end:
	if (in >= 0) close(in);
	if (out >= 0) close(out);
	if (parted) {
		/* Nothing of a file that did not get there stays. A card that is
		 * gone cannot answer this: fop_sweep_parts is for what it leaves. */
		(void)unlink(part);
		went(job, 0, -done);
	}
	free(part);
	return ok;
}

/* ---- One entry, whatever it is ---- */

/* Whether a name put aside is among a folder's `names`. Where none is, no
 * entry of it is asked about one by one (has_second): a name that is not
 * there is a walk through the whole of a FAT folder. */
static bool any_kept(char **names, int n)
{
	for (int i = 0; i < n; i++)
		if (fop_kept(names[i])) return true;
	return false;
}

/* The folder `path`, which can have a second name put aside, to a hidden name
 * itself. 0, or -1 with errno. */
static int hide(const fop_hooks *hooks, const char *path)
{
	const char *slash = strrchr(path, '/');
	char *dir = real_parent(path);
	const int r = dir ? put_aside(hooks, path, dir, slash ? slash + 1 : path, NULL) : -1, sys = errno;

	free(dir);
	errno = sys;
	return r < 0 ? -1 : 0;
}

/* One rename takes `src` to `*real` in the folder `dir`, with all that is
 * in it (settle: over the file there, or to a name that is free still). 1:
 * done. 0: this card says they are two places, and nothing was done. -1:
 * the run has failed.
 * What the rename changed is then confirmed (confirm). */
static int carry(fop *job, const char *src, const char *dir, char **real, bool over, bool folder)
{
	char *left = real_parent(src);
	long long bytes = 0;
	long files = 0;
	int r, sys;

	if (!left) {
		fail_sys(job, errno, src);
		return -1;
	}
	r = settle(job, src, dir, real, over, folder, true);
	if (!r) job->res.changed = true;
	if (!r) r = confirm(&job->hooks, *real, dir, left) ? 1 : 0;
	sys = errno;
	free(left);
	errno = sys;

	/* Two places after all: a copy, and its room is asked for before its
	 * first byte, as the plan does for the moves it knows are copies */
	if (r < 0 && errno == EXDEV) {
		if (!tally(src, &files, &bytes)) {
			fail_sys(job, errno, src);
			return -1;
		}
		if (!room_for(job, bytes)) {
			fail(job, errno ? err_of(errno) : FOP_E_ROOM, errno, job->dest);
			return -1;
		}
		return 0;
	}
	if (r) {
		fail_sys(job, errno, *real);
		return -1;
	}
	tick(job);
	return 1;
}

/* `from` is at `to` now, wholly. With no memory for it the move is not kept:
 * it is done all the same. */
static void moved(fop *job, const char *from, const char *to, bool folder)
{
	fop_moved one = { .folder = folder };

	if (!job->keeps) return;
	if (job->nmoved == job->moved_room) {
		const int room = job->moved_room ? job->moved_room * 2 : 16;
		fop_moved *more = realloc(job->moved, (size_t)room * sizeof *more);

		if (!more) return;
		job->moved = more;
		job->moved_room = room;
	}
	one.from = strdup(from);
	one.to = strdup(to);
	if (!one.from || !one.to) {
		free(one.from);
		free(one.to);
		return;
	}
	job->moved[job->nmoved++] = one;
}

/* The folder `from` went whole to `to`, by what is in it, whose entries are
 * those from `at` on: one entry for all of them. Not where one of them got
 * another name on the way: the folder's would send it to the wrong one. */
static void moved_whole(fop *job, int at, const char *from, const char *to)
{
	const size_t a = strlen(from), b = strlen(to);

	for (int i = at; i < job->nmoved; i++)
		if (strncmp(job->moved[i].from, from, a) || strncmp(job->moved[i].to, to, b) ||
		    strcmp(job->moved[i].from + a, job->moved[i].to + b))
			return;
	while (job->nmoved > at) {
		job->nmoved--;
		free(job->moved[job->nmoved].from);
		free(job->moved[job->nmoved].to);
	}
	moved(job, from, to, true);
}

/* `src` into a level as `name`: a file, or a folder with all that is in
 * it. What is neither stays where it is. `far`: a move that copies and
 * then removes. `*stays` is set where something of `src` is still where
 * it was after a move; `landed` gets where it went. `kept`: its folder has a
 * name put aside, or was not listed. */
static bool send(fop *job, const char *src, struct level *lv, const char *name, bool beside, bool far,
                 bool kept, bool *stays, char *landed, size_t room)
{
	const bool aside = fop_kept(name);
	bool move = job->kind == FOP_MOVE, ok = false, left = false, among;
	int second = 0;
	struct timespec times[2];
	char *real = NULL, **names = NULL;
	struct level in = { 0 };
	struct stat st, made;
	enum land how;
	int n = 0, before = 0;

	if (halt(job)) return false;
	if (lstat(src, &st)) return fail_sys(job, errno, src);
	/* A name put aside is not read for a copy and not removed after one; a
	 * rename takes it along, and never onto another */
	if ((!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) || (aside && (!move || far))) {
		job->res.skipped++;
		*stays = true;
		return true;
	}
	if ((how = where(job, lv, name, S_ISDIR(st.st_mode), beside || aside, &real)) == LAND_NO) return false;
	if (how == LAND_OVER) {
		struct stat there;

		/* The one that is there can be the item itself, after a move that
		 * the power cut off. Then it is not written over: a copy is there
		 * already, and a move puts that name aside. What was just unpacked
		 * into a part folder is a file of its own. */
		if (!strstr(src, "/" FOP_PART_PREFIX) && !lstat(real, &there) && there.st_dev == st.st_dev &&
		    there.st_size == st.st_size && st.st_size && same_time(&st, &there) && same_bytes(src, real, st.st_size, true)) {
			if (!move) {
				went(job, 1, st.st_size);
				ok = true;
				goto end;
			}
			if (put_aside(&job->hooks, real, lv->dir, name, NULL) < 0) {
				fail_sys(job, errno, real);
				goto end;
			}
			job->res.changed = true;
			how = LAND_NEW;
		}
	}

	/* In one card a move is one rename: a file to its name or over the one
	 * there, a folder to a name that is free */
	if (move && !far && how != LAND_INTO) {
		int did = carry(job, src, lv->dir, &real, how == LAND_OVER, S_ISDIR(st.st_mode));

		if (did < 0) goto end;
		if (did) {
			if (S_ISREG(st.st_mode)) went(job, 1, st.st_size);
			moved(job, src, real, S_ISDIR(st.st_mode));
			ok = true;
			goto end;
		}
		far = true;
		if (aside) {
			job->res.skipped++;
			*stays = ok = true;
			goto end;
		}
	}
	if (S_ISREG(st.st_mode)) {
		ok = copy_file(job, src, lv->dir, &real, how == LAND_OVER, move, kept, stays);
		if (ok && move) moved(job, src, real, false);
		goto end;
	}

	/* A new folder is made with its own bits, as any new folder is, and
	 * with the owner's with them, so that it takes what goes into it
	 * whatever the one it comes from allows: those come off last. And its
	 * name is on the card before anything goes into it. */
	if (how == LAND_NEW) {
		const bool made_it = !mkdir(real, (st.st_mode & 0777) | 0700);

		if (made_it) job->res.changed = true;
		if (!made_it || sync_dir(&job->hooks, lv->dir)) {
			fail_sys(job, errno, real);
			goto end;
		}
	}
	if (!level_open(job, &in, real, how == LAND_INTO, false)) goto end;
	/* What is copied away is removed after: a second name of it first. And
	 * whether the folder has one itself, while it lists what it did. */
	if (move && ((second = kept ? has_second(src, &st) : 0) < 0 || spare_in(&job->hooks, src, job))) {
		fail_sys(job, errno, src);
		goto end;
	}
	if ((n = list_dir(src, &names)) < 0) {
		fail_read(job, errno, src);
		goto end;
	}
	among = any_kept(names, n);
	before = job->nmoved;
	for (int i = 0; i < n; i++) {
		char *child = join(src, names[i]);
		bool sent = child && send(job, child, &in, names[i], false, far, among, &left, NULL, 0);

		if (!child) fail(job, FOP_E_MEMORY, ENOMEM, src);
		free(child);
		if (!sent) goto end;
	}
	/* Only a folder that was made with more than its own bits has them
	 * set again, to what it has less the owner's it was lent: every other
	 * one keeps what the card gave it as it was made, and a card that
	 * keeps no bits is asked nothing */
	if (how == LAND_NEW && (st.st_mode & 0700) != 0700 &&
	    (lstat(real, &made) || chmod(real, made.st_mode & 07777 & ~(0700 & ~st.st_mode)))) {
		fail_sys(job, errno, real);
		goto end;
	}
	times[0] = ST_ATIME(st);
	times[1] = ST_MTIME(st);
	if (how == LAND_NEW && utimensat(AT_FDCWD, real, times, 0)) {
		fail_sys(job, errno, real);
		goto end;
	}
	/* A folder is removed where it was only when all that was in it went */
	if (move && left) {
		*stays = true;
	} else if (move) {
		if (second ? hide(&job->hooks, src) : rmdir(src)) {
			fail_sys(job, errno, src);
			goto end;
		}
		if (second) *stays = true;
		else if (how == LAND_NEW) moved_whole(job, before, src, real);
		tick(job);
	}
	ok = true;

end:
	if (ok && landed) snprintf(landed, room, "%s", real);
	level_close(&in);
	free_names(names, n);
	free(real);
	return ok;
}

/* Remove `path`, and what is in it first. A link is removed, never gone
 * through. A name put aside stays unless it is an empty file, an entry that
 * can share its data is put aside beside it (fop_step_aside), and each folder
 * they are in stays: `*stays` is set where something is still there. `kept`:
 * the folder of `path` has a name put aside, or was not listed. */
static bool wipe(fop *job, const char *path, bool kept, bool *stays)
{
	const char *slash = strrchr(path, '/');
	char **names = NULL;
	struct stat st;
	bool ok = false, left = false, among;
	int n = 0, gone;

	if (lstat(path, &st)) return fail_sys(job, errno, path);
	/* A file with nothing in it has nothing on the card that another name
	 * could share (measured on FAT and exFAT): only one with bytes stays */
	if (fop_kept(slash ? slash + 1 : path) && !(S_ISREG(st.st_mode) && !st.st_size)) {
		job->res.skipped++;
		*stays = true;
		return true;
	}
	if (S_ISDIR(st.st_mode)) {
		const int whole = halt(job) || !kept ? 0 : fop_step_aside(path, &job->hooks, NULL);

		/* Put aside with all in it: the folder over it stays for that */
		if (whole < 0) return fail_sys(job, errno, path);
		if (whole) {
			job->res.changed = *stays = true;
			tick(job);
			return true;
		}
		/* What can be a second name of something in here, before the first
		 * of the two goes */
		if (spare_in(&job->hooks, path, job)) return fail_sys(job, errno, path);
		if ((n = list_dir(path, &names)) < 0) return fail_sys(job, errno, path);
		among = any_kept(names, n);
		for (int i = 0; i < n; i++) {
			char *child = join(path, names[i]);
			bool wiped = child && wipe(job, child, among, &left);

			if (!child) fail(job, FOP_E_MEMORY, ENOMEM, path);
			free(child);
			if (!wiped) goto end;
		}
	}
	if (halt(job)) goto end;
	if (left) {
		*stays = ok = true;
		goto end;
	}
	gone = S_ISDIR(st.st_mode) ? rmdir(path) : kept ? fop_remove(path, &job->hooks) : unlink(path);
	if (gone < 0) {
		fail_sys(job, errno, path);
		goto end;
	}
	if (gone) *stays = true;
	job->res.changed = true;
	if (S_ISREG(st.st_mode)) went(job, 1, st.st_size);
	tick(job);
	ok = true;

end:
	free_names(names, n);
	return ok;
}

/* ---- A job ---- */

/* Whether item `i` has a name that is taken where it goes: by what is
 * there, or by an item before it */
static bool clashes(const fop *job, int i, char **path)
{
	const struct item *it = &job->items[i];
	struct stat st;
	bool there;

	*path = NULL;
	if (it->beside || !(*path = join(job->dest, it->name))) return false;
	there = !lstat(*path, &st);
	for (int k = 0; k < i && !there; k++) there = !strcmp(job->items[k].name, it->name);
	return there;
}

void fop_free(fop *job)
{
	if (!job) return;
	for (int i = 0; i < job->n; i++) free(job->items[i].path);
	for (int i = 0; i < job->nmoved; i++) {
		free(job->moved[i].from);
		free(job->moved[i].to);
	}
	free(job->moved);
	free(job->items);
	free(job->dest);
	free(job->piece);
	pthread_mutex_destroy(&job->lock);
	free(job);
}

/* Whether the folder `to` is the folder `name` in the folder `in`, or a
 * folder in it at any depth. All three are real paths. */
static bool inside(const char *in, const char *name, const char *to)
{
	size_t a = strlen(in), b = strlen(name);

	if (a == 1) a = 0;   /* "/": its entries are "/name" */
	return !strncmp(to, in, a) && to[a] == '/' && !strncmp(to + a + 1, name, b) &&
	       (to[a + 1 + b] == '\0' || to[a + 1 + b] == '/');
}

fop *fop_plan(fop_kind kind, const char *const *paths, int n, const char *dest,
              const fop_hooks *hooks, fop_err *err)
{
	bool lands = kind != FOP_DELETE;
	fop_err why = FOP_E_ARGS;
	char *to = NULL, *in = NULL;
	struct stat there, st;
	fop *job = NULL;

	if (n <= 0 || !paths || (lands && (!dest || !*dest))) goto no;
	why = FOP_E_MEMORY;
	if (!(job = calloc(1, sizeof *job))) goto no;
	pthread_mutex_init(&job->lock, NULL);
	job->kind = kind;
	if (hooks) job->hooks = *hooks;
	if (!(job->items = calloc((size_t)n, sizeof *job->items))) goto no;
	if (lands) {
		if (!(job->dest = strdup(dest))) goto no;
		/* The place things go to is a folder that is there */
		if (stat(dest, &there) || !(to = realpath(dest, NULL))) {
			why = err_of(errno);
			goto no;
		}
		if (!S_ISDIR(there.st_mode)) {
			why = FOP_E_GONE;
			goto no;
		}
		/* A place the system keeps takes nothing */
		why = FOP_E_KEPT;
		if (kept(to)) goto no;
	}
	for (int i = 0; i < n; i++) {
		struct item *it = &job->items[job->n];
		size_t len;

		why = FOP_E_ARGS;
		if (!paths[i] || !*paths[i]) goto no;
		why = FOP_E_MEMORY;
		if (!(it->path = strdup(paths[i]))) goto no;
		job->n++;
		for (len = strlen(it->path); len > 1 && it->path[len - 1] == '/'; len--) it->path[len - 1] = '\0';
		it->name = strrchr(it->path, '/');
		it->name = it->name ? it->name + 1 : it->path;
		/* An entry has a name of its own: not the root, not "." or ".." */
		why = FOP_E_ARGS;
		if (!*it->name || !strcmp(it->name, ".") || !strcmp(it->name, "..")) goto no;
		if (lstat(it->path, &st) || !tally(it->path, &it->files, &it->bytes)) {
			why = err_of_read(errno);
			goto no;
		}
		job->progress.files += it->files;
		job->progress.bytes += it->bytes;

		/* Places are told by their real paths: a folder has many names */
		free(in);
		if (!(in = real_parent(it->path))) {
			why = err_of_read(errno);
			goto no;
		}
		/* ...and nothing leaves one for good: a move and a delete take
		 * the entry out of its folder. A copy only reads it. */
		why = FOP_E_KEPT;
		if (kind != FOP_COPY && kept(in)) goto no;
		if (!lands) continue;

		it->beside = !strcmp(in, to);
		why = FOP_E_INSIDE;
		if (S_ISDIR(st.st_mode) && inside(in, it->name, to)) goto no;
		why = FOP_E_SAME;
		if (kind == FOP_MOVE && it->beside) goto no;
		it->far = kind == FOP_MOVE && (job->hooks.other_card || st.st_dev != there.st_dev);
	}
	job->progress.items = n;
	if (!room_for(job, writes(job))) {
		why = errno ? err_of(errno) : FOP_E_ROOM;
		goto no;
	}
	free(to);
	free(in);
	if (err) *err = FOP_OK;
	return job;

no:
	free(to);
	free(in);
	fop_free(job);
	if (err) *err = why;
	return NULL;
}

int fop_clashes(const fop *job)
{
	int count = 0;
	char *path;

	if (!job || job->kind == FOP_DELETE) return 0;
	for (int i = 0; i < job->n; i++) {
		count += clashes(job, i, &path);
		free(path);
	}
	return count;
}

void fop_set_clash(fop *job, fop_clash way)
{
	if (job) job->way = way;
}

void fop_keep_moves(fop *job)
{
	if (job) job->keeps = true;
}

int fop_moves(const fop *job, const fop_moved **moves)
{
	*moves = job ? job->moved : NULL;
	return job ? job->nmoved : 0;
}

fop_result fop_run(fop *job)
{
	bool lands = job && job->kind != FOP_DELETE;
	struct level top = { 0 };
	long long bytes = 0;
	long files = 0;

	if (!job || job->ran) {
		fop_result none = { .state = FOP_FAILED, .err = FOP_E_ARGS };

		return none;
	}
	job->ran = true;
	job->res.state = FOP_PLANNED;
	/* Nothing starts while a name is taken and nobody said which way */
	for (int i = 0; lands && i < job->n && job->way == FOP_CLASH_ASK && job->res.state == FOP_PLANNED; i++) {
		char *path;

		if (clashes(job, i, &path)) fail(job, FOP_E_CLASH, 0, path);
		free(path);
	}
	/* The room again: the plan may be minutes old */
	if (lands && job->res.state == FOP_PLANNED && !room_for(job, writes(job)))
		fail(job, errno ? err_of(errno) : FOP_E_ROOM, errno, job->dest);
	if (lands && job->res.state == FOP_PLANNED && !(job->piece = malloc(PIECE)))
		fail(job, FOP_E_MEMORY, ENOMEM, job->dest);
	if (lands && job->res.state == FOP_PLANNED)
		level_open(job, &top, job->dest, job->way == FOP_CLASH_REPLACE, job->way == FOP_CLASH_ASK);

	/* A name is removed or written over only once no leftover can be its
	 * second one: in the folders of the items that go, and where a file is
	 * replaced, also in a folder that was never listed */
	for (int i = 0; job->kind != FOP_COPY && i < job->n && !halt(job); i++) {
		const char *path = job->items[i].path;
		char *in;

		if (i && strlen(path) - strlen(job->items[i].name) == strlen(job->items[i - 1].path) - strlen(job->items[i - 1].name) &&
		    !strncmp(path, job->items[i - 1].path, strlen(path) - strlen(job->items[i].name)))
			continue;
		if ((in = real_parent(path))) spare_up(job, in);
		free(in);
	}
	if (lands && job->way == FOP_CLASH_REPLACE && !halt(job)) spare_up(job, job->dest);

	for (int i = 0; i < job->n && !halt(job); i++) {
		struct item *it = &job->items[i];
		bool stays = false;

		pthread_mutex_lock(&job->lock);
		snprintf(job->progress.name, sizeof job->progress.name, "%s", it->name);
		pthread_mutex_unlock(&job->lock);
		if (lands ? !send(job, it->path, &top, it->name, it->beside, it->far, true, &stays, i ? NULL : job->res.first,
		                  sizeof job->res.first)
		          : !wipe(job, it->path, true, &stays))
			break;
		/* A folder that one rename took is counted here, with all in it */
		files += it->files;
		bytes += it->bytes;
		job->res.items_done++;
		pthread_mutex_lock(&job->lock);
		job->progress.items_done++;
		job->progress.files_done = files;
		job->progress.bytes_done = bytes;
		pthread_mutex_unlock(&job->lock);
	}
	level_close(&top);
	if (job->res.state == FOP_PLANNED) job->res.state = FOP_DONE;
	return job->res;
}

void fop_stop(fop *job)
{
	if (job) atomic_store(&job->stop, true);
}

void fop_progress_of(fop *job, fop_progress *out)
{
	if (!job) {
		memset(out, 0, sizeof *out);
		return;
	}
	pthread_mutex_lock(&job->lock);
	*out = job->progress;
	pthread_mutex_unlock(&job->lock);
}

/* ---- The small ones ---- */

bool fop_name_ok(const char *name)
{
	size_t len = name ? strlen(name) : 0;

	if (!len || len > FOP_NAME_MAX || !strcmp(name, ".") || !strcmp(name, "..")) return false;
	/* The signs FAT and exFAT keep for themselves, and what they drop
	 * from a name's end without a word */
	for (size_t i = 0; i < len; i++)
		if ((unsigned char)name[i] < 0x20 || name[i] == 0x7f || strchr("\\/:*?\"<>|", name[i])) return false;
	if (name[len - 1] == ' ' || name[len - 1] == '.') return false;
	/* A part's name is the sweep's to remove, and one put aside is nobody's */
	return !is_part(name) && !fop_kept(name);
}

bool fop_free_name(const char *dir, const char *name, bool folder, char *out, size_t room)
{
	return dir && name && *name && out && free_name(dir, name, folder, out, room);
}

/* Whether the folder `dir` has an entry written exactly `name`, byte for
 * byte, as the folder itself reads: 1 or 0, -1 with errno */
static int spelled(const char *dir, const char *name)
{
	char **names;
	const int n = list_dir(dir, &names);
	int has = 0;

	if (n < 0) return -1;
	for (int i = 0; i < n && !has; i++) has = !strcmp(names[i], name);
	free_names(names, n);
	return has;
}

/* The entry `from` in `dir` to its own name in another spelling, `to`, by
 * way of a name that is free. The name in between is one the player can
 * read ("name 2"), and not a part's: what stops it there leaves the entry
 * whole under a name that no sweep removes. Where the second step fails the
 * entry goes back, and the name it ends with is put on the card. */
static fop_err respell(const char *dir, const char *from, const char *to, const char *name, bool folder, const fop_hooks *hooks)
{
	char fresh[FOP_NAME_MAX + 1], *aside;
	fop_err err = FOP_OK;

	if (!free_name(dir, name, folder, fresh, sizeof fresh)) return FOP_E_NAME;
	if (!(aside = join(dir, fresh))) return FOP_E_MEMORY;
	if (renamed(hooks, from, aside, false)) {
		err = err_of(errno);
	} else if (renamed(hooks, aside, to, false)) {
		err = errno == EEXIST ? FOP_E_EXISTS : err_of(errno);
		/* Its first error is the one that is told, whatever these say */
		(void)confirm(hooks, renamed(hooks, aside, from, false) ? aside : from, dir, NULL);
	}
	free(aside);
	return err;
}

fop_err fop_rename(const char *dir, const char *old, const char *name, const fop_hooks *hooks)
{
	char *from = NULL, *to = NULL;
	fop_err err = FOP_E_MEMORY;
	struct stat was, there;
	bool given = false;

	if (!dir || !old || !*old || strchr(old, '/') || !name) return FOP_E_ARGS;
	if (!fop_name_ok(name) || fop_kept(old)) return FOP_E_NAME;
	if (!(from = join(dir, old)) || !(to = join(dir, name))) goto end;
	if (lstat(from, &was)) {
		err = err_of(errno);
		goto end;
	}
	err = FOP_OK;
	if (!strcmp(old, name)) goto end;
	/* A name that is there is taken, but for the entry's own name in
	 * other capitals, on a card that takes those as the same: the one
	 * entry, and no second name of its file */
	if (!lstat(to, &there)) {
		if (was.st_dev != there.st_dev || was.st_ino != there.st_ino || (!S_ISDIR(was.st_mode) && was.st_nlink > 1)) {
			err = FOP_E_EXISTS;
			goto end;
		}
		/* The entry itself under its other spelling: nothing is replaced.
		 * Where a card takes the two as one, Linux says done to a rename
		 * of an inode to itself and changes nothing (vfs_rename), so the
		 * folder is read for what it has. Where the old spelling stayed,
		 * the entry goes by way of another name, as the system does it at
		 * a card's top (src/carddo.c) and as Qt's QFile::rename does. */
		int has = -1;

		given = !renamed(hooks, from, to, true);
		if (given) has = spelled(dir, name);
		if (!has) {
			err = respell(dir, from, to, name, S_ISDIR(was.st_mode), hooks);
			given = err == FOP_OK;
			if (given && !(has = spelled(dir, name))) err = FOP_E_IO;
		}
		if (has < 0) err = err_of(errno);
	} else if (errno != ENOENT) {
		err = err_of(errno);
		goto end;
	} else if (!(given = !renamed(hooks, from, to, false))) {
		/* Free a moment ago, and another program's now */
		err = errno == EEXIST ? FOP_E_EXISTS : err_of(errno);
	}
	/* Also where the folder could not be read for it: the name is given */
	if (given && confirm(hooks, to, dir, NULL) && err == FOP_OK) err = err_of(errno);

end:
	free(from);
	free(to);
	return err;
}

fop_err fop_new_folder(const char *dir, const char *name)
{
	fop_err err = FOP_OK;
	char *path;

	if (!dir || !name) return FOP_E_ARGS;
	if (!fop_name_ok(name)) return FOP_E_NAME;
	if (!(path = join(dir, name))) return FOP_E_MEMORY;
	if (mkdir(path, 0777)) err = errno == EEXIST ? FOP_E_EXISTS : err_of(errno);
	else if (sync_dir(NULL, dir)) err = err_of(errno);
	free(path);
	return err;
}

int fop_sweep_parts(const char *dir)
{
	char **names;
	int n = dir ? list_dir(dir, &names) : -1, swept = 0;
	struct stat st;

	for (int i = 0; i < n; i++) {
		char *path;

		if (!is_part(names[i])) continue;
		if (!(path = join(dir, names[i]))) break;
		/* A part is a file: the engine makes no other thing of that name */
		if (!lstat(path, &st) && S_ISREG(st.st_mode) && !fop_spare(path, dir, NULL) && !fop_remove(path, NULL)) swept++;
		free(path);
	}
	if (n >= 0) free_names(names, n);
	return swept;
}

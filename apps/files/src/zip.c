/* SPDX-License-Identifier: MIT */
/* zip.c: a zip file read as a folder, and unpacked.
 *
 * The reading is miniz's (src/third_party/miniz.c, its own license in
 * licenses/miniz-LICENSE.txt), built into this one file with its reader
 * alone: no writer, none of its file calls (it reads through read_at), and
 * none of its zlib names.
 *
 * A zip file is somebody's file, and every number and every name in it is
 * its maker's, not a fact.
 *
 *   - Its list is read once, when it is opened. An entry that claims more
 *     bytes than ZIP_ENTRY_MOST, or a list of more than ZIP_MOST entries,
 *     and the whole file is refused: it is damaged or too large. What the
 *     entries claim is added up so that a sum too large for a number is
 *     the largest number, never a small one (add): the room check then
 *     fails.
 *   - Each name is held to a rule before anything is unpacked by it: a
 *     name that would leave the folder it is unpacked into (one that starts
 *     at the root or at a drive, or has a ".." in it), one with an empty
 *     part or a 0 byte in it, a name or a path a card cannot hold, a link
 *     and a file with a password are never unpacked, and are counted by the
 *     folder they are in (zip_refused). The rest of the file is.
 *   - What an entry claims is not what it unpacks to. The bytes written
 *     are counted: an entry that passes its claimed size is stopped there
 *     and removed, and the unpack ends (EILSEQ). The card's room is looked
 *     at before each entry and again every ZIP_ROOM_STEP bytes written: an
 *     unpack that would leave less than the engine keeps (FOP_ROOM_KEPT)
 *     ends before the card is full (ENOSPC).
 *   - Files makes only folders and plain files, each new, in a folder that
 *     was empty when it started. A second entry of a name, or of a name
 *     that is the same to the card (other capitals), is kept beside the
 *     first, never over it. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "files.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define MINIZ_NO_STDIO
#define MINIZ_NO_ARCHIVE_WRITING_APIS
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
#pragma GCC diagnostic ignored "-Wtype-limits"
#endif
#include "third_party/miniz.c"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

/* The entries a list may have: a zip with more is not opened */
#define ZIP_MOST 65536
/* The bytes one entry may claim to unpack to: 1 TB, more than any card
 * these handhelds take. A zip with an entry over it is not opened. */
#define ZIP_ENTRY_MOST (1LL << 40)
/* The bytes a path inside a zip may have: a longer one is refused by name */
#define ZIP_PATH_MOST 1024
/* The card's room is looked at again each time this much was written */
#define ZIP_ROOM_STEP (8LL * 1024 * 1024)

/* Two counts of bytes, neither under 0: their sum, or the largest number
 * where the sum is larger than a number holds */
static long long add(long long a, long long b)
{
	return a > LLONG_MAX - b ? LLONG_MAX : a + b;
}

struct zent {
	char      *path;      /* inside the zip: "Pack/Read Me.txt", no slash at its end */
	bool       folder;
	long long  bytes, when;
	unsigned   index;     /* miniz's */
};

struct zip {
	int            fd;
	mz_zip_archive mz;
	bool           open;
	struct zent   *e;
	int            n, refused;
	char         **no;    /* the refused entries' names as the zip has them, NULL for one that cannot be kept */
};

static size_t read_at(void *opaque, mz_uint64 at, void *buf, size_t n)
{
	const zip *z = opaque;
	size_t got = 0;

	while (got < n) {
		const ssize_t r = pread(z->fd, (char *)buf + got, n - got, (off_t)(at + got));

		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) break;
		got += (size_t)r;
	}
	return got;
}

/* The upper half of the old PC's letters (code page 437), which a zip
 * file's names are in unless it says UTF-8 */
static const unsigned short CP437[128] = {
	0x00c7, 0x00fc, 0x00e9, 0x00e2, 0x00e4, 0x00e0, 0x00e5, 0x00e7, 0x00ea, 0x00eb, 0x00e8, 0x00ef, 0x00ee, 0x00ec,
	0x00c4, 0x00c5, 0x00c9, 0x00e6, 0x00c6, 0x00f4, 0x00f6, 0x00f2, 0x00fb, 0x00f9, 0x00ff, 0x00d6, 0x00dc, 0x00a2,
	0x00a3, 0x00a5, 0x20a7, 0x0192, 0x00e1, 0x00ed, 0x00f3, 0x00fa, 0x00f1, 0x00d1, 0x00aa, 0x00ba, 0x00bf, 0x2310,
	0x00ac, 0x00bd, 0x00bc, 0x00a1, 0x00ab, 0x00bb, 0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
	0x2555, 0x2563, 0x2551, 0x2557, 0x255d, 0x255c, 0x255b, 0x2510, 0x2514, 0x2534, 0x252c, 0x251c, 0x2500, 0x253c,
	0x255e, 0x255f, 0x255a, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256c, 0x2567, 0x2568, 0x2564, 0x2565, 0x2559,
	0x2558, 0x2552, 0x2553, 0x256b, 0x256a, 0x2518, 0x250c, 0x2588, 0x2584, 0x258c, 0x2590, 0x2580, 0x03b1, 0x00df,
	0x0393, 0x03c0, 0x03a3, 0x03c3, 0x00b5, 0x03c4, 0x03a6, 0x0398, 0x03a9, 0x03b4, 0x221e, 0x03c6, 0x03b5, 0x2229,
	0x2261, 0x00b1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00f7, 0x2248, 0x00b0, 0x2219, 0x00b7, 0x221a, 0x207f, 0x00b2,
	0x25a0, 0x00a0,
};

static bool is_utf8(const char *s)
{
	const unsigned char *p = (const unsigned char *)s;

	while (*p) {
		int more = *p < 0x80 ? 0 : (*p & 0xE0) == 0xC0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : (*p & 0xF8) == 0xF0 ? 3 : -1;

		if (more < 0) return false;
		for (p++; more; more--, p++)
			if ((*p & 0xC0) != 0x80) return false;
	}
	return true;
}

/* A name as the zip has it, as UTF-8, its backslashes as slashes; NULL for
 * one that does not fit */
static char *name_utf8(const char *raw)
{
	const bool plain = is_utf8(raw);
	size_t room = strlen(raw) * 3 + 1, at = 0;
	char *out = malloc(room);

	if (!out) return NULL;
	for (const unsigned char *p = (const unsigned char *)raw; *p; p++) {
		if (*p == '\\') {
			out[at++] = '/';
		} else if (plain || *p < 0x80) {
			out[at++] = (char)*p;
		} else {
			const unsigned c = CP437[*p - 0x80];

			if (c < 0x800) {
				out[at++] = (char)(0xC0 | (c >> 6));
			} else {
				out[at++] = (char)(0xE0 | (c >> 12));
				out[at++] = (char)(0x80 | ((c >> 6) & 0x3F));
			}
			out[at++] = (char)(0x80 | (c & 0x3F));
		}
	}
	out[at] = '\0';
	return out;
}

/* Whether a path inside a zip stays inside the folder it is unpacked into
 * and is made of names a card holds. Its slashes at the end are cut. */
static bool path_ok(char *path)
{
	size_t n = strlen(path);
	char *part = path;

	while (n && path[n - 1] == '/') path[--n] = '\0';
	/* From the root, or from a drive's */
	if (!n || n > ZIP_PATH_MOST || path[0] == '/' || (n > 1 && path[1] == ':')) return false;
	while (part) {
		char *slash = strchr(part, '/'), was = slash ? *slash : '\0';
		bool ok;

		if (slash) *slash = '\0';
		/* fop_name_ok refuses "", "." and "..", a sign no card takes and
		 * a part's own name */
		ok = fop_name_ok(part);
		if (slash) *slash = was;
		if (!ok) return false;
		part = slash ? slash + 1 : NULL;
	}
	return true;
}

static int by_path(const void *a, const void *b)
{
	return strcmp(((const struct zent *)a)->path, ((const struct zent *)b)->path);
}

zip *zip_open(const char *path)
{
	zip *z = calloc(1, sizeof *z);
	struct stat st;
	unsigned count;

	if (!z) return NULL;
	z->fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (z->fd < 0 || fstat(z->fd, &st) || !S_ISREG(st.st_mode)) goto no;
	z->mz.m_pRead = read_at;
	z->mz.m_pIO_opaque = z;
	if (!mz_zip_reader_init(&z->mz, (mz_uint64)st.st_size, 0)) goto no;
	z->open = true;
	count = mz_zip_reader_get_num_files(&z->mz);
	if (count > ZIP_MOST || !(z->e = calloc(count ? count : 1, sizeof *z->e)) ||
	    !(z->no = calloc(count ? count : 1, sizeof *z->no)))
		goto no;
	for (unsigned i = 0; i < count; i++) {
		mz_zip_archive_file_stat fs = { 0 };
		struct zent *e = &z->e[z->n];
		const unsigned unix_mode_shift = 16;
		char *name;
		bool ok;

		unsigned made_on;
		mz_uint named;

		if (!mz_zip_reader_file_stat(&z->mz, i, &fs)) goto no;
		made_on = fs.m_version_made_by >> 8;
		/* What it claims to unpack to is held to a limit before it is a
		 * number here: one over it, and the file is no zip to open */
		if (fs.m_uncomp_size > (mz_uint64)ZIP_ENTRY_MOST) goto no;
		named = mz_zip_reader_get_filename(&z->mz, i, NULL, 0);
		/* A name cut to fit miniz's room, or with a 0 byte in it, is
		 * another name than the zip says: left out, as an entry with a
		 * password or packed a way miniz does not read */
		ok = named <= sizeof fs.m_filename && named == strlen(fs.m_filename) + 1 && !fs.m_is_encrypted && fs.m_is_supported &&
		     /* A link, as a zip made on Linux (3) or a Mac (19) says one */
		     !((made_on == 3 || made_on == 19) && ((fs.m_external_attr >> unix_mode_shift) & 0170000) == 0120000);
		name = name_utf8(fs.m_filename);
		if (!name || !ok || !path_ok(name)) {
			z->no[z->refused++] = name;
			continue;
		}
		e->path = name;
		e->folder = fs.m_is_directory != 0;
		e->bytes = e->folder ? 0 : (long long)fs.m_uncomp_size;
		e->when = (long long)fs.m_time;
		e->index = i;
		z->n++;
	}
	/* In the names' order, a folder before what is in it. Two entries of
	 * one name both stay: the unpack keeps the second beside the first. */
	if (z->n > 1) qsort(z->e, (size_t)z->n, sizeof *z->e, by_path);
	return z;

no:
	zip_close(z);
	return NULL;
}

void zip_close(zip *z)
{
	if (!z) return;
	for (int i = 0; i < z->n; i++) free(z->e[i].path);
	free(z->e);
	for (int i = 0; i < z->refused; i++) free(z->no[i]);
	free(z->no);
	if (z->open) mz_zip_reader_end(&z->mz);
	if (z->fd >= 0) close(z->fd);
	free(z);
}

/* What of `path` is under the folder `inner`: NULL where it is not in it */
static const char *under(const char *path, const char *inner)
{
	const size_t n = strlen(inner);

	if (!n) return path;
	if (strncmp(path, inner, n) || path[n] != '/') return NULL;
	return path + n + 1;
}

static int by_name(const void *a, const void *b)
{
	return strcmp(((const entry *)a)->name, ((const entry *)b)->name);
}

bool zip_list(files *f, zip *z, const char *inner, entries *out)
{
	int room = 0, kept = 0;

	(void)f;
	out->e = NULL;
	out->n = 0;
	if (!z) return false;
	for (int i = 0; i < z->n; i++) {
		const char *rest = under(z->e[i].path, inner), *slash;
		size_t len;
		entry *e;

		if (!rest || !*rest) continue;
		slash = strchr(rest, '/');
		len = slash ? (size_t)(slash - rest) : strlen(rest);
		if (len >= NAME_ROOM) continue;
		if (out->n == room) {
			entry *more = realloc(out->e, (size_t)(room = room ? room * 2 : 64) * sizeof *more);

			if (!more) break;
			out->e = more;
		}
		e = &out->e[out->n++];
		memset(e, 0, sizeof *e);
		memcpy(e->name, rest, len);
		/* A folder is every name with something under it, said or not */
		e->folder = slash || z->e[i].folder;
		e->bytes = e->folder ? 0 : z->e[i].bytes;
		e->when = z->e[i].when;
		e->what = kind_of(e->name);
		if (e->folder) e->what.k = K_FOLDER;
		art_wear(NULL, e, 0, NULL);
	}
	/* A folder is there once, however many entries are under it */
	if (out->n > 1) qsort(out->e, (size_t)out->n, sizeof *out->e, by_name);
	for (int i = 0; i < out->n; i++) {
		if (kept && !strcmp(out->e[kept - 1].name, out->e[i].name)) {
			if (out->e[i].folder) {
				out->e[kept - 1].folder = true;
				out->e[kept - 1].bytes = 0;
				out->e[kept - 1].what.k = K_FOLDER;
				art_wear(NULL, &out->e[kept - 1], 0, NULL);
			}
			if (out->e[i].when > out->e[kept - 1].when) out->e[kept - 1].when = out->e[i].when;
			continue;
		}
		out->e[kept++] = out->e[i];
	}
	out->n = kept;
	return true;
}

/* Whether an entry is `inner` itself or under it */
static bool within(const char *path, const char *inner)
{
	return !*inner || !strcmp(path, inner) || under(path, inner);
}

int zip_refused(zip *z, const char *inner)
{
	int n = 0;

	for (int i = 0; z && i < z->refused; i++) n += !*inner || (z->no[i] && within(z->no[i], inner));
	return n;
}

void zip_sum(zip *z, const char *inner, long *count, long long *bytes, int *top)
{
	entries at;

	if (count) *count = 0;
	if (bytes) *bytes = 0;
	if (top) *top = 0;
	if (!z) return;
	for (int i = 0; i < z->n; i++) {
		if (z->e[i].folder || !within(z->e[i].path, inner)) continue;
		if (count) ++*count;
		if (bytes) *bytes = add(*bytes, z->e[i].bytes);
	}
	if (top && zip_list(NULL, z, inner, &at)) {
		*top = at.n;
		entries_free(&at);
	}
}

/* ---- Unpacking ---- */

struct out {
	int           fd, sys;
	long long     left;       /* the bytes its entry says it has, still to come */
	long long     since;      /* written since the card's room was looked at */
	const char   *into;
	const fop_hooks *hooks;
	atomic_llong *done;
	atomic_bool  *stop;
};

/* The free bytes of the card `dir` is on; -1 with errno where it cannot say */
static long long room_of(const fop_hooks *hooks, const char *dir)
{
	struct statvfs st;

	if (hooks && hooks->free_bytes) return hooks->free_bytes(hooks->ctx, dir);
	if (statvfs(dir, &st)) return -1;
	return (long long)st.f_bavail * (long long)st.f_frsize;
}

static size_t write_out(void *opaque, mz_uint64 at, const void *buf, size_t n)
{
	struct out *o = opaque;
	size_t put = 0;

	(void)at;
	if (o->stop && atomic_load(o->stop)) {
		o->sys = ECANCELED;
		return 0;
	}
	/* More than its entry claims: the zip lied, and the entry ends here */
	if ((long long)n > o->left) {
		o->sys = EILSEQ;
		return 0;
	}
	/* The room again, a step of bytes since the last look: another
	 * program writes to the card too */
	if (o->since >= ZIP_ROOM_STEP) {
		const long long room = room_of(o->hooks, o->into);

		o->since = 0;
		if (room < FOP_ROOM_KEPT) {
			o->sys = room < 0 ? errno : ENOSPC;
			return 0;
		}
	}
	while (put < n) {
		const ssize_t w = write(o->fd, (const char *)buf + put, n - put);

		if (w < 0 && errno == EINTR) continue;
		if (w <= 0) {
			o->sys = w ? errno : EIO;
			return put;
		}
		put += (size_t)w;
	}
	o->left -= (long long)n;
	o->since += (long long)n;
	if (o->done) atomic_fetch_add(o->done, (long long)n);
	return n;
}

/* The folders of `path` under `into`, made where they are not there: only
 * a folder Files made, or one of the same unpack, is gone into */
static int make_folders(const char *into, char *rel, bool whole)
{
	char path[PATH_ROOM];
	struct stat st;

	for (char *slash = strchr(rel, '/');; slash = strchr(slash + 1, '/')) {
		if (!slash && !whole) return 0;
		if (slash) *slash = '\0';
		if (snprintf(path, sizeof path, "%s/%s", into, rel) >= (int)sizeof path) {
			if (slash) *slash = '/';
			return ENAMETOOLONG;
		}
		if (slash) *slash = '/';
		if (mkdir(path, 0777) && errno != EEXIST) return errno;
		if (lstat(path, &st)) return errno;
		if (!S_ISDIR(st.st_mode)) return EILSEQ;
		if (!slash) return 0;
	}
}

static int sync_folder(const char *path)
{
	int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC), sys = 0;

	if (fd < 0) return errno;
	if (fsync(fd)) sys = errno;
	close(fd);
	return sys;
}

int zip_unpack(zip *z, const char *inner, const char *into, atomic_llong *done, atomic_bool *stop,
               const fop_hooks *hooks)
{
	/* What is unpacked keeps its own name: the part of its path after
	 * the folder it is in */
	const char *last = strrchr(inner, '/');
	const size_t skip = !*inner ? 0 : last ? (size_t)(last - inner) + 1 : 0;
	int sys = 0;

	if (!z) return EINVAL;
	for (int i = 0; i < z->n && !sys; i++) {
		const struct zent *e = &z->e[i];
		char rel[PATH_ROOM], path[PATH_ROOM], dir[PATH_ROOM], fresh[NAME_ROOM], *name;
		struct timespec times[2];
		struct out o = { -1, 0, e->bytes, 0, into, hooks, done, stop };
		long long room;

		if (!within(e->path, inner)) continue;
		if (stop && atomic_load(stop)) return ECANCELED;
		if (snprintf(rel, sizeof rel, "%s", e->path + skip) >= (int)sizeof rel ||
		    snprintf(path, sizeof path, "%s/%s", into, rel) >= (int)sizeof path)
			return ENAMETOOLONG;
		if ((sys = make_folders(into, rel, e->folder)) || e->folder) continue;
		/* Room for what it claims, before its first byte: an unpack never
		 * takes the card under what the engine keeps */
		if ((room = room_of(hooks, into)) < 0) return errno;
		if (e->bytes > room - FOP_ROOM_KEPT) return ENOSPC;
		/* A new file, never over one: a second entry of its name, or of
		 * a name the card takes as the same, goes beside the first */
		snprintf(dir, sizeof dir, "%s", path);
		name = strrchr(dir, '/');
		*name++ = '\0';
		for (int turn = 0; turn < 100; turn++) {
			o.fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
			if (o.fd >= 0 || errno != EEXIST) break;
			if (!fop_free_name(dir, name, false, fresh, sizeof fresh) ||
			    snprintf(path, sizeof path, "%s/%s", dir, fresh) >= (int)sizeof path) {
				errno = EEXIST;
				break;
			}
		}
		if (o.fd < 0) return errno;
		if (!mz_zip_reader_extract_to_callback(&z->mz, e->index, write_out, &o, 0)) sys = o.sys ? o.sys : EILSEQ;
		else if (o.left) sys = EILSEQ;
		times[0].tv_sec = times[1].tv_sec = (time_t)e->when;
		times[0].tv_nsec = times[1].tv_nsec = 0;
		if (!sys && e->when > 0 && futimens(o.fd, times)) sys = errno;
		/* On the card before the folder it is in gets its name */
		if (!sys && fsync(o.fd)) sys = errno;
		if (close(o.fd) && !sys) sys = errno;
		/* Nothing of an entry that did not get there stays */
		if (sys) unlink(path);
	}
	/* Each folder that was made, then the one they are in */
	for (int i = 0; i < z->n && !sys; i++) {
		char path[PATH_ROOM];

		/* Only what is under `inner` is as long as `skip` for sure */
		if (!within(z->e[i].path, inner)) continue;
		if (!z->e[i].folder && !strchr(z->e[i].path + skip, '/')) continue;
		snprintf(path, sizeof path, "%s/%s", into, z->e[i].path + skip);
		if (!z->e[i].folder) *strrchr(path, '/') = '\0';
		sys = sync_folder(path);
	}
	return sys ? sys : sync_folder(into);
}

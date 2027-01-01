/* SPDX-License-Identifier: MIT */
/* What Files does to files (apps/files/src/fops.c), on real files in a
 * scratch folder: every job is run, then the folder is read back. What is
 * held is what the header says: a copy gets its name only when every byte of
 * it is on the card, a move to the other card removes the original only
 * after that, and what a job leaves out is counted. The hooks of fop_hooks
 * are the only things put in the engine's way: a full card, a write or a
 * rename that fails, a stop in the middle, a move as between two cards. */
#include "../src/fops.h"
/* The launcher's rule for a kept name, which the engine's own must equal
 * (kept_as_the_launcher). Read by this check alone: the app has none of it. */
#include "../../../src/leftover.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

static int fails;
static char root[PATH_MAX];   /* the scratch folder */
static char scene_dir[PATH_MAX]; /* the folder of the test that runs */

static void ck_(int ok, const char *what, const char *cond, int line)
{
	if (ok) {
		printf("ok   %s\n", what);
	} else {
		printf("FAILED %s: not true at line %d: %s\n", what, line, cond);
		fails++;
	}
}
#define CK(cond, what) ck_((cond) ? 1 : 0, what, #cond, __LINE__)

static void die(const char *what, const char *path)
{
	printf("FAILED the check itself: %s %s: %s\n", what, path, strerror(errno));
	exit(2);
}

/* snprintf, but a text that does not fit ends the check: a path cut short
 * is another path */
__attribute__((format(printf, 3, 4))) static void fmt(char *out, size_t room, const char *format, ...)
{
	va_list ap;
	int n;

	va_start(ap, format);
	n = vsnprintf(out, room, format, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= room) {
		errno = ENAMETOOLONG;
		die("text", format);
	}
}

/* ---- The scratch folder ---- */

/* A path in the running test's folder. The last 16 asked stay good. */
static const char *T(const char *format, ...)
{
	static char ring[16][PATH_MAX];
	static int at;
	char rel[PATH_MAX];
	va_list ap;
	char *out = ring[at++ % 16];
	int n;

	va_start(ap, format);
	n = vsnprintf(rel, sizeof rel, format, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= sizeof rel) {
		errno = ENAMETOOLONG;
		die("path", format);
	}
	if (*rel) fmt(out, PATH_MAX, "%s/%s", scene_dir, rel);
	else fmt(out, PATH_MAX, "%s", scene_dir);
	return out;
}

static void mkd(const char *path)
{
	if (mkdir(path, 0755)) die("mkdir", path);
}

/* A folder of its own for one test */
static void scene(const char *name)
{
	fmt(scene_dir, sizeof scene_dir, "%s/%s", root, name);
	mkd(scene_dir);
}

/* The bytes of a file: `n` of them, told by `seed`, so a file is known
 * whole from two numbers */
static void bytes_of(unsigned char *out, size_t n, unsigned seed)
{
	unsigned x = seed * 2654435761u + 1;
	size_t i;

	for (i = 0; i < n; i++) {
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		out[i] = (unsigned char)(x >> 11);
	}
}

static void put(const char *path, unsigned seed, size_t n)
{
	unsigned char *b = malloc(n + 1);
	int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);

	if (fd < 0 || !b) die("create", path);
	bytes_of(b, n, seed);
	if (write(fd, b, n) != (ssize_t)n) die("write", path);
	close(fd);
	free(b);
}

/* Whether `path` is a file with exactly those bytes */
static bool is(const char *path, unsigned seed, size_t n)
{
	unsigned char *want, *got;
	struct stat st;
	bool same = false;
	int fd;

	if (lstat(path, &st) || !S_ISREG(st.st_mode) || (size_t)st.st_size != n) return false;
	want = malloc(n + 1);
	got = malloc(n + 1);
	fd = open(path, O_RDONLY);
	if (fd < 0 || !want || !got) die("read", path);
	bytes_of(want, n, seed);
	same = read(fd, got, n + 1) == (ssize_t)n && !memcmp(want, got, n);
	close(fd);
	free(want);
	free(got);
	return same;
}

static bool gone(const char *path)
{
	struct stat st;

	return lstat(path, &st) && errno == ENOENT;
}

static bool is_dir(const char *path)
{
	struct stat st;

	return !lstat(path, &st) && S_ISDIR(st.st_mode);
}

/* How many entries `dir` has, itself not counted, and how many parts are
 * under it at any depth */
static void count_in(const char *dir, int *entries, int *parts)
{
	char path[PATH_MAX];
	struct dirent *e;
	DIR *d = opendir(dir);

	/* No folder: no count that a check could take for a good one */
	if (!d) {
		if (entries) *entries = -1000;
		*parts = -1000;
		return;
	}
	while ((e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (entries) (*entries)++;
		if (!strncmp(e->d_name, FOP_PART_PREFIX, strlen(FOP_PART_PREFIX))) (*parts)++;
		fmt(path, sizeof path, "%s/%s", dir, e->d_name);
		if (is_dir(path)) count_in(path, NULL, parts);
	}
	closedir(d);
}

static int parts_under(const char *dir)
{
	int parts = 0;

	count_in(dir, NULL, &parts);
	return parts;
}

static int entries_in(const char *dir)
{
	int entries = 0, parts = 0;

	count_in(dir, &entries, &parts);
	return entries;
}

/* The check's own way to remove a folder, so it leans on nothing it checks */
static void clear(const char *path)
{
	char child[PATH_MAX];
	struct dirent *e;
	struct stat st;
	DIR *d;

	if (lstat(path, &st)) return;
	if (!S_ISDIR(st.st_mode)) {
		unlink(path);
		return;
	}
	chmod(path, 0700);
	if (!(d = opendir(path))) die("opendir", path);
	while ((e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		fmt(child, sizeof child, "%s/%s", path, e->d_name);
		clear(child);
	}
	closedir(d);
	rmdir(path);
}

/* ---- A job from its plan to its result ---- */

static fop_result job_n(fop_kind kind, const char *const *paths, int n, const char *dest,
                        const fop_hooks *hooks, fop_clash way, fop_err *planned)
{
	fop_result res;
	fop_err err = FOP_OK;
	fop *job = fop_plan(kind, paths, n, dest, hooks, &err);

	if (planned) *planned = err;
	if (!job) {
		memset(&res, 0, sizeof res);
		res.state = FOP_PLANNED;
		res.err = err;
		return res;
	}
	if (way != FOP_CLASH_ASK) fop_set_clash(job, way);
	res = fop_run(job);
	fop_free(job);
	return res;
}

static fop_result job_1(fop_kind kind, const char *path, const char *dest, const fop_hooks *hooks,
                        fop_clash way)
{
	return job_n(kind, &path, 1, dest, hooks, way, NULL);
}

/* ---- Copy ---- */

static void copy_one_file(void)
{
	struct timeval old[2] = { { 1000000000, 0 }, { 1000000000, 0 } };
	struct stat st;
	fop_result r;

	scene("copy-file");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/song.mp3"), 11, 300000);
	if (chmod(T("from/song.mp3"), 0640) || utimes(T("from/song.mp3"), old)) die("set", "song.mp3");

	r = job_1(FOP_COPY, T("from/song.mp3"), T("to"), NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && r.err == FOP_OK && r.items_done == 1, "copy a file: done");
	CK(is(T("to/song.mp3"), 11, 300000), "copy a file: the same bytes where it was sent");
	CK(is(T("from/song.mp3"), 11, 300000), "copy a file: the one copied is as it was");
	CK(parts_under(T("")) == 0 && entries_in(T("to")) == 1, "copy a file: no part of it left");
	CK(!lstat(T("to/song.mp3"), &st) && st.st_mtime == 1000000000 && (st.st_mode & 0777) == 0640,
	   "copy a file: its time and its bits kept");
	CK(!strcmp(r.first, T("to/song.mp3")), "copy a file: says where it landed");
}

static void copy_a_tree(void)
{
	struct timeval old[2] = { { 1100000000, 0 }, { 1100000000, 0 } };
	const char *album;
	fop_progress at;
	fop_result r;
	struct stat st;
	fop_err err;
	fop *job;

	scene("copy-tree");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/album"));
	mkd(T("from/album/empty"));
	mkd(T("from/album/disc 2"));
	put(T("from/album/one.flac"), 1, 5000);
	put(T("from/album/disc 2/two.flac"), 2, 70000);
	put(T("from/album/nothing.txt"), 3, 0);
	if (chmod(T("from/album"), 0750) || utimes(T("from/album"), old)) die("set", "album");

	album = T("from/album");
	job = fop_plan(FOP_COPY, &album, 1, T("to"), NULL, &err);
	CK(job && err == FOP_OK, "copy a folder: planned");
	if (!job) return;
	fop_progress_of(job, &at);
	CK(at.items == 1 && at.files == 3 && at.bytes == 75000 && !at.files_done && !at.bytes_done,
	   "copy a folder: the plan counts its files and bytes");
	r = fop_run(job);
	fop_progress_of(job, &at);
	fop_free(job);
	CK(r.state == FOP_DONE && r.items_done == 1 && !r.skipped, "copy a folder: done");
	CK(at.items_done == 1 && at.files_done == 3 && at.bytes_done == 75000,
	   "copy a folder: all of it counted as done");
	CK(is(T("to/album/one.flac"), 1, 5000) && is(T("to/album/disc 2/two.flac"), 2, 70000) &&
	   is(T("to/album/nothing.txt"), 3, 0), "copy a folder: every file in it, an empty one too");
	CK(is_dir(T("to/album/empty")) && entries_in(T("to/album/empty")) == 0,
	   "copy a folder: an empty folder in it");
	CK(is(T("from/album/one.flac"), 1, 5000) && is(T("from/album/disc 2/two.flac"), 2, 70000) &&
	   is(T("from/album/nothing.txt"), 3, 0) && is_dir(T("from/album/empty")),
	   "copy a folder: the one copied is as it was");
	CK(parts_under(T("")) == 0 && entries_in(T("to/album")) == 4, "copy a folder: no part left");
	CK(!lstat(T("to/album"), &st) && st.st_mtime == 1100000000 && (st.st_mode & 0777) == 0750,
	   "copy a folder: its time and its bits kept");
}

static void copy_many(void)
{
	const char *paths[3];
	fop_result r;

	scene("copy-many");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/saves"));
	put(T("from/a.gb"), 4, 100);
	put(T("from/saves/a.sav"), 5, 200);
	put(T("from/b.gb"), 6, 300);
	paths[0] = T("from/a.gb");
	paths[1] = T("from/saves/");   /* a slash at the end is the same folder */
	paths[2] = T("from/b.gb");

	r = job_n(FOP_COPY, paths, 3, T("to"), NULL, FOP_CLASH_ASK, NULL);
	CK(r.state == FOP_DONE && r.items_done == 3, "copy three items: done");
	CK(is(T("to/a.gb"), 4, 100) && is(T("to/saves/a.sav"), 5, 200) && is(T("to/b.gb"), 6, 300) &&
	   entries_in(T("to")) == 3, "copy three items: each is there");
	CK(!strcmp(r.first, T("to/a.gb")), "copy three items: the first one's place is told");
}

/* A link is never gone through, and what is neither a file nor a folder
 * stays where it is */
static void copy_leaves_links(void)
{
	const char *paths[2];
	struct stat st;
	fop_result r;

	scene("copy-links");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/pack"));
	mkd(T("from/elsewhere"));
	put(T("from/elsewhere/secret.txt"), 7, 50);
	put(T("from/pack/real.txt"), 8, 60);
	if (symlink("../elsewhere", T("from/pack/way out")) || symlink("real.txt", T("from/pack/alias")) ||
	    mkfifo(T("from/pack/pipe"), 0644) || symlink("pack", T("from/shortcut")))
		die("link", "pack");
	paths[0] = T("from/pack");
	paths[1] = T("from/shortcut");

	r = job_n(FOP_COPY, paths, 2, T("to"), NULL, FOP_CLASH_ASK, NULL);
	CK(r.state == FOP_DONE && r.skipped == 4, "copy with links in it: done, and says what it left");
	CK(is(T("to/pack/real.txt"), 8, 60) && entries_in(T("to/pack")) == 1 && entries_in(T("to")) == 1,
	   "copy with links in it: the files went, no link and nothing from behind one");
	CK(!lstat(T("from/pack/way out"), &st) && S_ISLNK(st.st_mode) && !lstat(T("from/pack/pipe"), &st) &&
	   S_ISFIFO(st.st_mode) && !lstat(T("from/shortcut"), &st) && S_ISLNK(st.st_mode) &&
	   is(T("from/elsewhere/secret.txt"), 7, 50), "copy with links in it: they are where they were");
}

/* A folder nobody may write into is copied with what is in it, and its
 * copy is as closed as it is */
static void copy_a_closed_folder(void)
{
	struct stat st;
	fop_result r;

	scene("copy-closed");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/closed"));
	put(T("from/closed/in.txt"), 9, 70);
	if (chmod(T("from/closed"), 0555)) die("chmod", "closed");
	r = job_1(FOP_COPY, T("from/closed"), T("to"), NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("to/closed/in.txt"), 9, 70) && !lstat(T("to/closed"), &st) &&
	   (st.st_mode & 0777) == 0555, "copy a folder nobody may write into: its files are in the copy, and its bits come last");
}

/* A card that keeps no permission bits (FAT, exFAT) takes a copy: the bits
 * are asked for as the file and the folder are made, the way cp asks, and
 * never set after. The proof here is the mask, which holds what is asked
 * for at the making and nothing that is set after. */
static void copy_asks_for_bits_once(void)
{
	struct timeval old[2] = { { 1200000000, 0 }, { 1200000000, 0 } };
	fop_hooks far = { .other_card = true };
	struct stat st;
	mode_t mask;
	fop_result r, m;

	scene("copy-bits");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("far"));
	mkd(T("from/open"));
	put(T("from/open/in.txt"), 14, 900);
	put(T("from/all.sav"), 15, 70000);
	put(T("from/gone.sav"), 16, 70000);
	if (chmod(T("from/all.sav"), 0666) || chmod(T("from/gone.sav"), 0666) || chmod(T("from/open"), 0777) ||
	    utimes(T("from/all.sav"), old) || utimes(T("from/open"), old))
		die("set", "from");

	mask = umask(022);
	r = job_1(FOP_COPY, T("from/all.sav"), T("to"), NULL, FOP_CLASH_ASK);
	m = job_1(FOP_MOVE, T("from/gone.sav"), T("far"), &far, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("to/all.sav"), 15, 70000) && !lstat(T("to/all.sav"), &st) &&
	   (st.st_mode & 0777) == 0644 && st.st_mtime == 1200000000,
	   "copy a file under a mask: its bits as a new file gets them, never set after, and its time kept");
	CK(m.state == FOP_DONE && is(T("far/gone.sav"), 16, 70000) && gone(T("from/gone.sav")) &&
	   !lstat(T("far/gone.sav"), &st) && (st.st_mode & 0777) == 0644,
	   "move a file to another card under a mask: its bits as a new file gets them");
	r = job_1(FOP_COPY, T("from/open"), T("to"), NULL, FOP_CLASH_ASK);
	umask(mask);
	CK(r.state == FOP_DONE && is(T("to/open/in.txt"), 14, 900) && !lstat(T("to/open"), &st) &&
	   (st.st_mode & 0777) == 0755 && st.st_mtime == 1200000000,
	   "copy a folder under a mask: its bits as a new folder gets them, and its time kept");
	CK(parts_under(T("")) == 0, "copy under a mask: no part left");
}

/* ---- A name that is there already ---- */

static void clash_asks_first(void)
{
	const char *paths[2];
	fop_result r;
	fop_err err;
	fop *job;

	scene("clash-ask");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.txt"), 20, 400);
	put(T("from/b.txt"), 21, 500);
	put(T("to/a.txt"), 22, 600);
	paths[0] = T("from/b.txt");
	paths[1] = T("from/a.txt");

	job = fop_plan(FOP_COPY, paths, 2, T("to"), NULL, &err);
	CK(job && fop_clashes(job) == 1, "a name that is there: the plan counts it");
	if (!job) return;
	r = fop_run(job);
	fop_free(job);
	CK(r.state == FOP_FAILED && r.err == FOP_E_CLASH && !r.items_done && !r.changed && !strcmp(r.path, T("to/a.txt")),
	   "a name that is there: refused until told which way, and says the name");
	CK(is(T("to/a.txt"), 22, 600) && entries_in(T("to")) == 1 && is(T("from/a.txt"), 20, 400) &&
	   is(T("from/b.txt"), 21, 500), "a name that is there: nothing touched by the refusal");
}

static void clash_keeps_both(void)
{
	const char *paths[5];
	fop_result r;

	scene("clash-both");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.txt"), 23, 400);
	put(T("to/a.txt"), 24, 600);
	r = job_1(FOP_COPY, T("from/a.txt"), T("to"), NULL, FOP_CLASH_KEEP_BOTH);
	CK(r.state == FOP_DONE && is(T("to/a.txt"), 24, 600) && is(T("to/a 2.txt"), 23, 400),
	   "keep both: the new file is \"a 2.txt\", the one there is as it was");
	CK(!strcmp(r.first, T("to/a 2.txt")), "keep both: says the name it took");
	r = job_1(FOP_COPY, T("from/a.txt"), T("to"), NULL, FOP_CLASH_KEEP_BOTH);
	CK(r.state == FOP_DONE && is(T("to/a 3.txt"), 23, 400) && entries_in(T("to")) == 3,
	   "keep both: the next one is \"a 3.txt\"");

	/* Where the number goes: before the last dot of a file, at the end of
	 * a folder and of a name with no dot or only a first one */
	mkd(T("from/v1.2"));
	put(T("from/v1.2/in.txt"), 25, 10);
	mkd(T("to/v1.2"));
	put(T("to/v1.2/was.txt"), 26, 10);
	put(T("from/README"), 27, 10);
	put(T("to/README"), 28, 10);
	put(T("from/.config"), 29, 10);
	put(T("to/.config"), 30, 10);
	put(T("from/pack.tar.gz"), 31, 10);
	put(T("to/pack.tar.gz"), 32, 10);
	paths[0] = T("from/v1.2");
	paths[1] = T("from/README");
	paths[2] = T("from/.config");
	paths[3] = T("from/pack.tar.gz");
	r = job_n(FOP_COPY, paths, 4, T("to"), NULL, FOP_CLASH_KEEP_BOTH, NULL);
	CK(r.state == FOP_DONE && is(T("to/v1.2 2/in.txt"), 25, 10) && is(T("to/v1.2/was.txt"), 26, 10) &&
	   entries_in(T("to/v1.2")) == 1, "keep both: a folder is \"v1.2 2\", the one there untouched");
	CK(is(T("to/README 2"), 27, 10) && is(T("to/README"), 28, 10) && is(T("to/.config 2"), 29, 10) &&
	   is(T("to/.config"), 30, 10) && is(T("to/pack.tar 2.gz"), 31, 10) && is(T("to/pack.tar.gz"), 32, 10),
	   "keep both: the number goes before the last dot, or at the end");
}

static void clash_replaces_a_file(void)
{
	fop_result r;

	scene("clash-replace");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.txt"), 33, 400);
	put(T("to/a.txt"), 34, 600);
	put(T("to/other.txt"), 35, 100);
	r = job_1(FOP_COPY, T("from/a.txt"), T("to"), NULL, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && is(T("to/a.txt"), 33, 400) && is(T("to/other.txt"), 35, 100) &&
	   entries_in(T("to")) == 2 && is(T("from/a.txt"), 33, 400),
	   "replace: the new file is over the one that was there, and nothing else changed");
}

static void clash_replace_merges_folders(void)
{
	fop_result r;

	scene("clash-merge");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/game"));
	mkd(T("from/game/deep"));
	mkd(T("to/game"));
	mkd(T("to/game/deep"));
	mkd(T("to/game/only there"));
	put(T("from/game/new.sav"), 36, 100);
	put(T("from/game/both.sav"), 37, 200);
	put(T("from/game/deep/n.txt"), 38, 300);
	put(T("from/game/deep/both.txt"), 39, 310);
	put(T("to/game/old.sav"), 40, 400);
	put(T("to/game/both.sav"), 41, 500);
	put(T("to/game/deep/o.txt"), 42, 600);
	put(T("to/game/deep/both.txt"), 43, 610);
	put(T("to/game/only there/kept.txt"), 44, 700);

	r = job_1(FOP_COPY, T("from/game"), T("to"), NULL, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && entries_in(T("to")) == 1 && !strcmp(r.first, T("to/game")),
	   "replace a folder: its files go into the folder that is there");
	CK(is(T("to/game/new.sav"), 36, 100) && is(T("to/game/both.sav"), 37, 200) &&
	   is(T("to/game/deep/n.txt"), 38, 300) && is(T("to/game/deep/both.txt"), 39, 310),
	   "replace a folder: the new files are there, over the ones of the same name, at every depth");
	CK(is(T("to/game/old.sav"), 40, 400) && is(T("to/game/deep/o.txt"), 42, 600) &&
	   is(T("to/game/only there/kept.txt"), 44, 700) && entries_in(T("to/game")) == 5 &&
	   entries_in(T("to/game/deep")) == 3, "replace a folder: what was only there stays, no folder removed");
}

static void clash_replace_other_kind(void)
{
	const char *paths[2];
	fop_result r;

	scene("clash-kinds");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/thing"), 45, 100);
	mkd(T("to/thing"));
	put(T("to/thing/inside.txt"), 46, 200);
	mkd(T("from/box"));
	put(T("from/box/toy.txt"), 47, 300);
	put(T("to/box"), 48, 400);
	paths[0] = T("from/thing");
	paths[1] = T("from/box");

	r = job_n(FOP_COPY, paths, 2, T("to"), NULL, FOP_CLASH_REPLACE, NULL);
	CK(r.state == FOP_DONE && is(T("to/thing/inside.txt"), 46, 200) && is(T("to/thing 2"), 45, 100),
	   "replace, a file where a folder is: the folder stays and both are kept");
	CK(is(T("to/box"), 48, 400) && is(T("to/box 2/toy.txt"), 47, 300) && entries_in(T("to")) == 4,
	   "replace, a folder where a file is: the file stays and both are kept");
}

/* Two items of one name: the second never lands on the first */
static void clash_replace_once_a_name(void)
{
	const char *paths[2];
	fop_result r;
	fop_err err;
	fop *job;

	scene("clash-twice");
	mkd(T("one"));
	mkd(T("two"));
	mkd(T("to"));
	put(T("one/x.txt"), 49, 100);
	put(T("two/x.txt"), 50, 200);
	paths[0] = T("one/x.txt");
	paths[1] = T("two/x.txt");

	job = fop_plan(FOP_COPY, paths, 2, T("to"), NULL, &err);
	CK(job && fop_clashes(job) == 1, "two items of one name: the second counts as a name that is there");
	fop_free(job);
	r = job_n(FOP_COPY, paths, 2, T("to"), NULL, FOP_CLASH_REPLACE, NULL);
	CK(r.state == FOP_DONE && is(T("to/x.txt"), 49, 100) && is(T("to/x 2.txt"), 50, 200),
	   "two items of one name, replace, none there: both are kept");

	put(T("to/y.txt"), 51, 300);
	if (rename(T("one/x.txt"), T("one/y.txt")) || rename(T("two/x.txt"), T("two/y.txt"))) die("rename", "y.txt");
	paths[0] = T("one/y.txt");
	paths[1] = T("two/y.txt");
	r = job_n(FOP_COPY, paths, 2, T("to"), NULL, FOP_CLASH_REPLACE, NULL);
	CK(r.state == FOP_DONE && is(T("to/y.txt"), 49, 100) && is(T("to/y 2.txt"), 50, 200),
	   "two items of one name, replace, one there: the first replaces it, the second is kept beside");
}

/* Replace into the folder over the one the item is in, where the names
 * repeat: what is in the item has the item's own name where it lands. The
 * item is not a thing to replace, since it is still being taken itself. */
static void clash_replace_not_the_source(void)
{
	const char *paths[2];
	fop_result r;

	for (int pass = 0; pass < 2; pass++) {
		const bool move = pass;

		/* in/X/X/X, and in/X/X put into `in` */
		scene(move ? "clash-nested-move" : "clash-nested-copy");
		mkd(T("in"));
		mkd(T("in/X"));
		mkd(T("in/X/X"));
		mkd(T("in/X/X/X"));
		put(T("in/X/g"), 200, 100);
		put(T("in/X/X/g"), 201, 200);
		put(T("in/X/X/X/g"), 202, 300);
		r = job_1(move ? FOP_MOVE : FOP_COPY, T("in/X/X"), T("in"), NULL, FOP_CLASH_REPLACE);
		CK(r.state == FOP_DONE && is(T("in/X/g"), 201, 200),
		   move ? "move, replace, three folders of one name: the file of the one named is over the one that was there"
		        : "copy, replace, three folders of one name: the file of the one named is over the one that was there");
		CK(is(T("in/X/X 2/g"), 202, 300) &&
		   (move ? gone(T("in/X/X")) : is(T("in/X/X/g"), 201, 200) && is(T("in/X/X/X/g"), 202, 300)),
		   move ? "and the folder in it is kept beside the one that moves, never put into it"
		        : "and the folder in it is kept beside the one that is copied, which is as it was");
	}

	/* The same with a second item of the job: a file in the way of what is
	 * in the first */
	scene("clash-item");
	mkd(T("in"));
	mkd(T("in/a"));
	mkd(T("in/a/a"));
	put(T("in/a/a/g"), 203, 100);
	put(T("in/a/g"), 204, 200);
	paths[0] = T("in/a/a");
	paths[1] = T("in/a/g");
	r = job_n(FOP_MOVE, paths, 2, T("in"), NULL, FOP_CLASH_REPLACE, NULL);
	CK(r.state == FOP_DONE && is(T("in/g"), 204, 200) && is(T("in/a/g 2"), 203, 100) && entries_in(T("in/a")) == 1,
	   "move two items, replace, where what is in the first has the second's name: the second is not replaced before it moved");
}

/* A card that takes capitals as the same (a Mac's disk, FAT): replace is
 * for the name as it is written there. Another spelling could be a second
 * item on its way to the same entry, so it is kept beside. Elsewhere the
 * two spellings are two names and nothing meets. */
static void clash_other_capitals(void)
{
	const char *paths[2];
	struct stat a, b;
	fop_result r;

	scene("clash-capitals");
	mkd(T("one"));
	mkd(T("two"));
	mkd(T("to"));
	put(T("one/save.dat"), 54, 100);
	put(T("two/SAVE.DAT"), 55, 200);
	put(T("to/save.dat"), 56, 300);
	if (lstat(T("to/SAVE.DAT"), &a) || lstat(T("to/save.dat"), &b) || a.st_ino != b.st_ino) return;
	paths[0] = T("one/save.dat");
	paths[1] = T("two/SAVE.DAT");
	r = job_n(FOP_MOVE, paths, 2, T("to"), NULL, FOP_CLASH_REPLACE, NULL);
	CK(r.state == FOP_DONE && is(T("to/save.dat"), 54, 100) && is(T("to/SAVE 2.DAT"), 55, 200) && entries_in(T("to")) == 2,
	   "replace, two items whose names are one to this card: the second is kept beside, neither is lost");
}

static void copy_beside_itself(void)
{
	const char *paths[2];
	fop_result r;
	fop_err err;
	fop *job;

	scene("copy-beside");
	mkd(T("in"));
	mkd(T("in/dir"));
	put(T("in/a.txt"), 52, 100);
	put(T("in/dir/b.txt"), 53, 200);
	paths[0] = T("in/a.txt");
	paths[1] = T("in/dir");

	job = fop_plan(FOP_COPY, paths, 2, T("in"), NULL, &err);
	CK(job && fop_clashes(job) == 0, "copy into the folder it is in: no question");
	if (!job) return;
	r = fop_run(job);
	fop_free(job);
	CK(r.state == FOP_DONE && is(T("in/a 2.txt"), 52, 100) && is(T("in/dir 2/b.txt"), 53, 200) &&
	   is(T("in/a.txt"), 52, 100) && is(T("in/dir/b.txt"), 53, 200) && entries_in(T("in")) == 4,
	   "copy into the folder it is in: \"a 2.txt\" and \"dir 2\" beside them");
	/* Replace changes nothing of that: a file is never copied over itself */
	r = job_1(FOP_COPY, T("in/a.txt"), T("in"), NULL, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && is(T("in/a 3.txt"), 52, 100) && is(T("in/a.txt"), 52, 100),
	   "copy into the folder it is in, replace: still a copy beside it");
}

/* ---- Move ---- */

static ino_t ino_of(const char *path)
{
	struct stat st;

	return lstat(path, &st) ? 0 : st.st_ino;
}

static void move_in_one_card(void)
{
	const char *paths[2];
	fop_progress at;
	ino_t file, dir;
	fop_result r;
	fop_err err;
	fop *job;

	scene("move-near");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	mkd(T("from/dir/sub"));
	put(T("from/a.bin"), 60, 1000);
	put(T("from/dir/x"), 61, 2000);
	put(T("from/dir/sub/y"), 62, 3000);
	if (symlink("x", T("from/dir/alias"))) die("link", "alias");
	file = ino_of(T("from/a.bin"));
	dir = ino_of(T("from/dir"));
	paths[0] = T("from/a.bin");
	paths[1] = T("from/dir");

	job = fop_plan(FOP_MOVE, paths, 2, T("to"), NULL, &err);
	CK(job && err == FOP_OK, "move in one card: planned");
	if (!job) return;
	r = fop_run(job);
	fop_progress_of(job, &at);
	fop_free(job);
	CK(r.state == FOP_DONE && r.items_done == 2 && !r.skipped && !strcmp(r.first, T("to/a.bin")),
	   "move in one card: done");
	CK(is(T("to/a.bin"), 60, 1000) && is(T("to/dir/x"), 61, 2000) && is(T("to/dir/sub/y"), 62, 3000) &&
	   entries_in(T("from")) == 0, "move in one card: all of it is there and none of it where it was");
	CK(file && ino_of(T("to/a.bin")) == file && dir && ino_of(T("to/dir")) == dir &&
	   ino_of(T("to/dir/alias")), "move in one card: one rename each, a folder with all that is in it");
	CK(at.items_done == 2 && at.files_done == 3 && at.bytes_done == 6000, "move in one card: counted as done");
}

/* What a move between two cards is watched for, at every piece written and
 * every entry removed: each file whole in one place at least, and never a
 * piece of one under its name */
struct watch {
	const char *from[4], *to[4];
	unsigned    seed[4];
	size_t      size[4];
	int         n, looks, lost, torn;
};

static void watch_tick(void *ctx)
{
	struct watch *w = ctx;

	w->looks++;
	for (int i = 0; i < w->n; i++) {
		bool there = is(w->to[i], w->seed[i], w->size[i]);

		if (!there && !is(w->from[i], w->seed[i], w->size[i])) w->lost++;
		if (!there && !gone(w->to[i])) w->torn++;
	}
}

static void move_to_another_card(void)
{
	struct timeval old[2] = { { 1200000000, 0 }, { 1200000000, 0 } };
	struct watch w = { .n = 3 };
	fop_hooks hooks = { .tick = watch_tick, .ctx = &w, .other_card = true };
	const char *paths[2];
	struct stat st;
	fop_result r;
	ino_t file;

	scene("move-far");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	mkd(T("from/dir/empty"));
	put(T("from/a.bin"), 63, 600000);
	put(T("from/dir/x"), 64, 2000);
	put(T("from/dir/y"), 65, 300000);
	if (utimes(T("from/a.bin"), old)) die("set", "a.bin");
	file = ino_of(T("from/a.bin"));
	w.from[0] = paths[0] = strdup(T("from/a.bin"));
	w.to[0] = strdup(T("to/a.bin"));
	w.from[1] = strdup(T("from/dir/x"));
	w.to[1] = strdup(T("to/dir/x"));
	w.from[2] = strdup(T("from/dir/y"));
	w.to[2] = strdup(T("to/dir/y"));
	w.seed[0] = 63, w.size[0] = 600000;
	w.seed[1] = 64, w.size[1] = 2000;
	w.seed[2] = 65, w.size[2] = 300000;
	paths[1] = T("from/dir");

	r = job_n(FOP_MOVE, paths, 2, T("to"), &hooks, FOP_CLASH_ASK, NULL);
	CK(r.state == FOP_DONE && r.items_done == 2, "move to another card: done");
	CK(is(T("to/a.bin"), 63, 600000) && is(T("to/dir/x"), 64, 2000) && is(T("to/dir/y"), 65, 300000) &&
	   is_dir(T("to/dir/empty")), "move to another card: all of it is there");
	CK(entries_in(T("from")) == 0 && parts_under(T("")) == 0,
	   "move to another card: none of it where it was, its folders too, and no part left");
	CK(w.looks >= 6 && !w.lost && !w.torn,
	   "move to another card: at every piece, each file was whole where it was or where it went");
	CK(file && ino_of(T("to/a.bin")) != file && !lstat(T("to/a.bin"), &st) && st.st_mtime == 1200000000,
	   "move to another card: a copy, with the file's time");
	for (int i = 0; i < w.n; i++) {
		free((char *)w.from[i]);
		free((char *)w.to[i]);
	}
}

/* A folder with something that cannot go stays, with that in it */
static void move_far_leaves_links(void)
{
	fop_hooks hooks = { .other_card = true };
	struct stat st;
	fop_result r;

	scene("move-far-links");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	mkd(T("from/dir/sub"));
	put(T("from/dir/x"), 66, 100);
	put(T("from/dir/sub/y"), 67, 100);
	if (symlink("x", T("from/dir/sub/alias"))) die("link", "alias");

	r = job_1(FOP_MOVE, T("from/dir"), T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && r.skipped == 1 && is(T("to/dir/x"), 66, 100) && is(T("to/dir/sub/y"), 67, 100),
	   "move to another card with a link in it: the files went");
	CK(entries_in(T("from/dir")) == 1 && entries_in(T("from/dir/sub")) == 1 &&
	   !lstat(T("from/dir/sub/alias"), &st) && S_ISLNK(st.st_mode) && entries_in(T("to/dir/sub")) == 1,
	   "move to another card with a link in it: the link stays, in the folders it needs");
}

static fop_err plan_says(fop_kind kind, const char *path, const char *dest)
{
	fop_err err = FOP_OK;
	fop *job = fop_plan(kind, path ? &path : NULL, path ? 1 : 0, dest, NULL, &err);

	if (job && err == FOP_OK) err = FOP_OK;
	else if (job) err = FOP_E_IO;   /* a job and an error: never */
	fop_free(job);
	return err;
}

static void plan_refuses(void)
{
	char caps[PATH_MAX];
	struct stat a, b;

	scene("plan-no");
	mkd(T("from"));
	mkd(T("from/dir"));
	mkd(T("from/dir/sub"));
	mkd(T("from/dir-more"));
	put(T("from/a.txt"), 68, 10);
	if (symlink("from", T("alias"))) die("link", "alias");

	CK(plan_says(FOP_MOVE, T("from/a.txt"), T("from")) == FOP_E_SAME, "a move into the folder it is in: refused");
	CK(plan_says(FOP_MOVE, T("alias/a.txt"), T("from")) == FOP_E_SAME &&
	   plan_says(FOP_MOVE, T("from/a.txt"), T("alias/")) == FOP_E_SAME &&
	   plan_says(FOP_MOVE, T("from/dir/../a.txt"), T("from")) == FOP_E_SAME,
	   "a move into the folder it is in, by another name of the folder: refused");
	CK(plan_says(FOP_MOVE, T("from/dir"), T("from/dir")) == FOP_E_INSIDE &&
	   plan_says(FOP_COPY, T("from/dir"), T("from/dir")) == FOP_E_INSIDE, "a folder into itself: refused");
	CK(plan_says(FOP_MOVE, T("from/dir"), T("from/dir/sub")) == FOP_E_INSIDE &&
	   plan_says(FOP_COPY, T("from/dir"), T("from/dir/sub")) == FOP_E_INSIDE &&
	   plan_says(FOP_COPY, T("alias/dir"), T("from/dir/sub")) == FOP_E_INSIDE,
	   "a folder into a folder inside it: refused");
	CK(plan_says(FOP_MOVE, T("from/dir"), T("from/dir-more")) == FOP_OK &&
	   plan_says(FOP_MOVE, T("from/dir/sub"), T("from")) == FOP_OK,
	   "a folder into one whose name only starts the same, and out to the folder above: planned");
	CK(plan_says(FOP_COPY, T("from/a.txt"), T("from/a.txt")) == FOP_E_GONE &&
	   plan_says(FOP_COPY, T("from/a.txt"), T("nowhere")) == FOP_E_GONE,
	   "a place that is no folder, or is not there: refused");
	CK(plan_says(FOP_COPY, T("from/none.txt"), T("from/dir")) == FOP_E_GONE &&
	   plan_says(FOP_DELETE, T("from/none.txt"), NULL) == FOP_E_GONE, "an item that is not there: refused");
	CK(plan_says(FOP_COPY, NULL, T("from")) == FOP_E_ARGS && plan_says(FOP_COPY, T("from/a.txt"), NULL) == FOP_E_ARGS &&
	   plan_says(FOP_COPY, "", T("from")) == FOP_E_ARGS && plan_says(FOP_DELETE, "/", NULL) == FOP_E_ARGS &&
	   plan_says(FOP_DELETE, T("from/dir/.."), NULL) == FOP_E_ARGS && plan_says(FOP_DELETE, T("from/."), NULL) == FOP_E_ARGS,
	   "nothing to do, no place, and a path that is no entry: refused");

	/* A card that takes capitals as the same (a Mac's disk, FAT): the same
	 * folder under other capitals is the same folder. Elsewhere those are
	 * two names and there is nothing to ask. */
	fmt(caps, sizeof caps, "%s/FROM/DIR/sub", scene_dir);
	if (!stat(caps, &a) && !stat(T("from/dir/sub"), &b) && a.st_ino == b.st_ino) {
		CK(plan_says(FOP_MOVE, T("from/dir"), caps) == FOP_E_INSIDE,
		   "a folder into a folder inside it, written with other capitals: refused");
		fmt(caps, sizeof caps, "%s/FROM", scene_dir);
		CK(plan_says(FOP_MOVE, T("from/a.txt"), caps) == FOP_E_SAME,
		   "a move into the folder it is in, written with other capitals: refused");
	}
}

static void move_with_names_there(void)
{
	fop_hooks far = { .other_card = true };
	const char *paths[2];
	fop_result r;

	for (int pass = 0; pass < 2; pass++) {
		const fop_hooks *hooks = pass ? &far : NULL;
		const char *card = pass ? "to another card" : "in one card";
		char what[160];

		scene(pass ? "move-names-far" : "move-names-near");
		mkd(T("from"));
		mkd(T("to"));
		put(T("from/a.txt"), 70, 400);
		put(T("to/a.txt"), 71, 600);
		r = job_1(FOP_MOVE, T("from/a.txt"), T("to"), hooks, FOP_CLASH_ASK);
		fmt(what, sizeof what, "move %s, a name that is there: refused until told, nothing touched", card);
		CK(r.state == FOP_FAILED && r.err == FOP_E_CLASH && is(T("from/a.txt"), 70, 400) && is(T("to/a.txt"), 71, 600), what);
		r = job_1(FOP_MOVE, T("from/a.txt"), T("to"), hooks, FOP_CLASH_KEEP_BOTH);
		fmt(what, sizeof what, "move %s, keep both: it is \"a 2.txt\" there", card);
		CK(r.state == FOP_DONE && gone(T("from/a.txt")) && is(T("to/a 2.txt"), 70, 400) && is(T("to/a.txt"), 71, 600), what);

		put(T("from/a.txt"), 72, 500);
		r = job_1(FOP_MOVE, T("from/a.txt"), T("to"), hooks, FOP_CLASH_REPLACE);
		fmt(what, sizeof what, "move %s, replace: over the file that was there", card);
		CK(r.state == FOP_DONE && gone(T("from/a.txt")) && is(T("to/a.txt"), 72, 500) && entries_in(T("to")) == 2, what);

		mkd(T("from/game"));
		mkd(T("from/game/deep"));
		mkd(T("to/game"));
		mkd(T("to/game/deep"));
		put(T("from/game/new.sav"), 73, 100);
		put(T("from/game/both.sav"), 74, 200);
		put(T("from/game/deep/n.txt"), 75, 300);
		put(T("to/game/old.sav"), 76, 400);
		put(T("to/game/both.sav"), 77, 500);
		put(T("to/game/deep/o.txt"), 78, 600);
		r = job_1(FOP_MOVE, T("from/game"), T("to"), hooks, FOP_CLASH_REPLACE);
		fmt(what, sizeof what, "move %s, replace a folder: its files are in the folder that is there", card);
		CK(r.state == FOP_DONE && is(T("to/game/new.sav"), 73, 100) && is(T("to/game/both.sav"), 74, 200) &&
		   is(T("to/game/deep/n.txt"), 75, 300) && is(T("to/game/old.sav"), 76, 400) &&
		   is(T("to/game/deep/o.txt"), 78, 600), what);
		fmt(what, sizeof what, "move %s, replace a folder: the one moved is gone, no part left", card);
		CK(entries_in(T("from")) == 0 && parts_under(T("")) == 0, what);

		/* The one way a replace could lose a file: two of one name, where
		 * the second would land on the first, which is nowhere else now */
		mkd(T("one"));
		mkd(T("two"));
		put(T("one/x.txt"), 79, 100);
		put(T("two/x.txt"), 80, 200);
		put(T("to/x.txt"), 81, 300);
		paths[0] = T("one/x.txt");
		paths[1] = T("two/x.txt");
		r = job_n(FOP_MOVE, paths, 2, T("to"), hooks, FOP_CLASH_REPLACE, NULL);
		fmt(what, sizeof what, "move %s, replace, two items of one name: neither is lost", card);
		CK(r.state == FOP_DONE && is(T("to/x.txt"), 79, 100) && is(T("to/x 2.txt"), 80, 200) &&
		   entries_in(T("one")) == 0 && entries_in(T("two")) == 0, what);
	}
}

/* A card that says a rename is between two places (a card mounted at two
 * places says so of itself): the move is a copy and a removal then */
static int two_places(void *ctx, const char *from, const char *to)
{
	(void)from; (void)to;
	++*(int *)ctx;
	errno = EXDEV;
	return -1;
}

static void move_where_rename_cannot(void)
{
	int asked = 0;
	fop_hooks hooks = { .rename = two_places, .ctx = &asked };
	const char *paths[2];
	fop_result r;

	scene("move-exdev");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	put(T("from/a.bin"), 82, 1000);
	put(T("from/dir/x"), 83, 2000);
	paths[0] = T("from/a.bin");
	paths[1] = T("from/dir");

	r = job_n(FOP_MOVE, paths, 2, T("to"), &hooks, FOP_CLASH_ASK, NULL);
	CK(r.state == FOP_DONE && asked == 2 && is(T("to/a.bin"), 82, 1000) && is(T("to/dir/x"), 83, 2000) &&
	   entries_in(T("from")) == 0 && parts_under(T("")) == 0,
	   "move where one rename cannot do it: copied, checked, then removed");
}

/* ---- What follows a rename ----
 *
 * A rename changes three things, and each is on the card once it is synced
 * itself: the entry, whose new name FAT writes empty until the file or the
 * folder is written, the folder it went to, and the folder it left. The order
 * is what is held here, since no check can cut the power: the entry first,
 * so that its new name is never the empty one, the folder it left last, so
 * that the old name goes only when the new one is whole, and nothing removed
 * or said to be done before all of them. */

struct confirm {
	char path[16][PATH_MAX];   /* what the job asked the card to confirm, in its order */
	int  n, fail_at;           /* the one of this number, from 1, is not confirmed */
	const char *watch;         /* something that is to be there at each of them, or NULL */
	bool early;                /* it was not */
	int  renames, refuse;      /* confirm_rename: the one of this number is refused */
};

static int confirm_sync(void *ctx, const char *path)
{
	struct confirm *c = ctx;

	if (c->n < 16) fmt(c->path[c->n], sizeof c->path[0], "%s", path);
	if (gone(path) || (c->watch && gone(c->watch))) c->early = true;
	if (++c->n != c->fail_at) return 0;
	errno = EIO;
	return -1;
}

/* Whether these and no others were confirmed, in this order. NULL for no more. */
static bool confirmed(const struct confirm *c, const char *one, const char *two, const char *three)
{
	const char *want[3] = { one, two, three };
	int n = 0;

	while (n < 3 && want[n]) n++;
	if (c->n != n || c->early) return false;
	for (int i = 0; i < n; i++)
		if (strcmp(c->path[i], want[i])) return false;
	return true;
}

static void a_rename_is_confirmed(void)
{
	struct confirm c = { .n = 0 };
	fop_hooks hooks = { .sync = confirm_sync, .sync_entry = confirm_sync, .ctx = &c }, far = hooks;
	bool told = true, whole = true, ends = true;
	fop_result r;

	far.other_card = true;
	scene("move-confirm");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 84, 1000);
	r = job_1(FOP_MOVE, T("from/a.bin"), T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("to/a.bin"), 84, 1000) && confirmed(&c, T("to/a.bin"), T("to"), T("from")),
	   "move in one card: the file is put on the card by its new name, then the folder it went to, then the folder it left");
	put(T("from/a.bin"), 85, 2000);
	memset(&c, 0, sizeof c);
	r = job_1(FOP_MOVE, T("from/a.bin"), T("to"), &hooks, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && is(T("to/a.bin"), 85, 2000) && confirmed(&c, T("to/a.bin"), T("to"), T("from")),
	   "move in one card, over the file that is there: the same three, in the same order");
	mkd(T("from/dir"));
	put(T("from/dir/x"), 86, 1000);
	memset(&c, 0, sizeof c);
	r = job_1(FOP_MOVE, T("from/dir"), T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("to/dir/x"), 86, 1000) && confirmed(&c, T("to/dir"), T("to"), T("from")),
	   "move a folder in one card: the folder itself, then the two it went between");

	/* Each of the three not confirmed: nothing after it is asked for, so
	 * the old name is on the card for as long as the new one is not whole */
	for (int at = 1; at <= 3; at++) {
		put(T("from/b%d", at), 87, 1000);
		memset(&c, 0, sizeof c);
		c.fail_at = at;
		r = job_1(FOP_MOVE, T("from/b%d", at), T("to"), &hooks, FOP_CLASH_ASK);
		told = told && r.state == FOP_FAILED && r.err == FOP_E_IO && !r.items_done && r.changed;
		whole = whole && is(T("to/b%d", at), 87, 1000);
		ends = ends && c.n == at;
	}
	CK(told && whole, "move in one card, each of the three not confirmed: not said to be done, nor that nothing was changed, the file whole");
	CK(ends, "and what comes after the one that is not confirmed is not asked for");

	/* A folder put into the one that is there goes by what is in it, and
	 * is removed only once the card confirmed that it is empty */
	mkd(T("from/game"));
	mkd(T("to/game"));
	put(T("from/game/x.sav"), 88, 1000);
	memset(&c, 0, sizeof c);
	c.fail_at = 3;
	r = job_1(FOP_MOVE, T("from/game"), T("to"), &hooks, FOP_CLASH_REPLACE);
	CK(r.state == FOP_FAILED && is(T("to/game/x.sav"), 88, 1000) && is_dir(T("from/game")),
	   "a folder moved into the one there, its emptied self not confirmed: it is not removed");
	mkd(T("from/saves"));
	mkd(T("to/saves"));
	put(T("from/saves/y.sav"), 89, 1000);
	memset(&c, 0, sizeof c);
	r = job_1(FOP_MOVE, T("from/saves"), T("to"), &hooks, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && confirmed(&c, T("to/saves/y.sav"), T("to/saves"), T("from/saves")) && is(T("to/saves/y.sav"), 89, 1000) &&
	   gone(T("from/saves")),
	   "a folder moved into the one there: what left it is confirmed, and then it is removed");

	/* A copy: its part gets its name inside one folder, and that is a
	 * rename too */
	put(T("from/c.bin"), 90, 1000);
	memset(&c, 0, sizeof c);
	r = job_1(FOP_COPY, T("from/c.bin"), T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && confirmed(&c, T("to/c.bin"), T("to"), NULL), "copy a file: the copy is put on the card by its own name, then its folder");
	/* Another file of that name: the same one again is there already, and
	 * nothing of it is written (replace_and_move_put_a_twin_aside) */
	if (unlink(T("from/c.bin"))) die("remove", T("from/c.bin"));
	put(T("from/c.bin"), 92, 1200);
	memset(&c, 0, sizeof c);
	r = job_1(FOP_COPY, T("from/c.bin"), T("to"), &hooks, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && is(T("to/c.bin"), 92, 1200) && confirmed(&c, T("to/c.bin"), T("to"), NULL), "copy a file over one that is there: the same two");
	told = true;
	for (int at = 1; at <= 2; at++) {
		put(T("from/d%d", at), 91, 1000);
		memset(&c, 0, sizeof c);
		c.fail_at = at;
		c.watch = T("from/d%d", at);
		r = job_1(FOP_MOVE, c.watch, T("to"), &far, FOP_CLASH_ASK);
		told = told && r.state == FOP_FAILED && r.changed && !c.early && c.n == at && is(T("from/d%d", at), 91, 1000) && is(T("to/d%d", at), 91, 1000);
	}
	CK(told, "move to another card, either of the two not confirmed: not done, and the original is not removed");
	put(T("from/e.bin"), 92, 1000);
	memset(&c, 0, sizeof c);
	c.watch = T("from/e.bin");
	r = job_1(FOP_MOVE, c.watch, T("to"), &far, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && confirmed(&c, T("to/e.bin"), T("to"), NULL) && gone(T("from/e.bin")),
	   "move to another card: the original is removed after both");
}

/* ---- A name another program makes while a job runs ----
 *
 * The job looked, the name was free, and before its file has the name
 * another program makes one there. The last rename never lands on it: both
 * are kept, as for a name that was there from the start. */

struct late {
	char path[PATH_MAX];   /* the name the other program takes */
	unsigned seed;
	int  made, renames;
};

static void late_make(struct late *l)
{
	if (l->made++) return;
	put(l->path, l->seed, 400);
}

static ssize_t late_write(void *ctx, int fd, const void *buf, size_t n)
{
	late_make(ctx);
	return write(fd, buf, n);
}

/* The system's own answer for a name that must be free and is not, as the
 * other program has just made it; the next try is the rename itself */
static int late_rename(void *ctx, const char *from, const char *to)
{
	struct late *l = ctx;

	if (!l->renames++) {
		fmt(l->path, sizeof l->path, "%s", to);
		late_make(l);
		errno = EEXIST;
		return -1;
	}
	return rename(from, to);
}

static void a_name_made_meanwhile(void)
{
	struct late l = { .seed = 91 };
	fop_hooks hooks = { .write = late_write, .ctx = &l };
	fop_result r;

	scene("late-name");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("far"));
	mkd(T("near"));
	put(T("from/song.mp3"), 90, 300000);
	fmt(l.path, sizeof l.path, "%s", T("to/song.mp3"));
	r = job_1(FOP_COPY, T("from/song.mp3"), T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && l.made && is(T("to/song.mp3"), 91, 400),
	   "a name made while a file is copied: the other program's file is as it made it");
	CK(is(T("to/song 2.mp3"), 90, 300000) && !strcmp(r.first, T("to/song 2.mp3")) && entries_in(T("to")) == 2 &&
	   parts_under(T("")) == 0,
	   "a name made while a file is copied: the copy is kept beside it, and says where it landed");

	memset(&l, 0, sizeof l);
	l.seed = 93;
	hooks.other_card = true;
	put(T("from/save.srm"), 92, 300000);
	fmt(l.path, sizeof l.path, "%s", T("far/save.srm"));
	r = job_1(FOP_MOVE, T("from/save.srm"), T("far"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("far/save.srm"), 93, 400) && is(T("far/save 2.srm"), 92, 300000) &&
	   gone(T("from/save.srm")) && !strcmp(r.first, T("far/save 2.srm")) && parts_under(T("")) == 0,
	   "a name made while a file moves to another card: both kept, and the original goes only then");

	memset(&l, 0, sizeof l);
	l.seed = 95;
	memset(&hooks, 0, sizeof hooks);
	hooks.rename = late_rename;
	hooks.ctx = &l;
	put(T("from/a.bin"), 94, 5000);
	r = job_1(FOP_MOVE, T("from/a.bin"), T("near"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && l.renames == 2 && is(T("near/a.bin"), 95, 400) && is(T("near/a 2.bin"), 94, 5000) &&
	   gone(T("from/a.bin")) && !strcmp(r.first, T("near/a 2.bin")),
	   "a name made while a file moves in one card: the rename that must find it free is told, and both are kept");

	memset(&l, 0, sizeof l);
	l.seed = 97;
	mkd(T("from/dir"));
	put(T("from/dir/x"), 96, 2000);
	r = job_1(FOP_MOVE, T("from/dir"), T("near"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("near/dir"), 97, 400) && is(T("near/dir 2/x"), 96, 2000) && gone(T("from/dir")) &&
	   !strcmp(r.first, T("near/dir 2")),
	   "a name made while a folder moves in one card: the folder is kept beside it, whole");
}

/* ---- A place the system keeps ----
 *
 * The folders the system runs files from are read only to an app. A folder
 * nobody may write into stands for one here (root may write anywhere, so
 * as root these are not run). */

static void a_kept_place(void)
{
	const char *paths[2];
	fop_result r;
	fop_err err;
	fop *job;

	scene("kept");
	mkd(T("free"));
	mkd(T("kept"));
	mkd(T("out"));
	mkd(T("later"));
	mkd(T("kept/dir"));
	put(T("free/new.gba"), 70, 9000);
	put(T("kept/run.sh"), 71, 3000);
	put(T("kept/dir/in.txt"), 72, 400);
	if (chmod(T("kept/dir"), 0555) || chmod(T("kept"), 0555)) die("chmod", "kept");
	if (!geteuid()) {
		printf("skip a place the system keeps: root writes anywhere\n");
		return;
	}

	CK(plan_says(FOP_COPY, T("free/new.gba"), T("kept")) == FOP_E_KEPT && entries_in(T("kept")) == 2,
	   "a place the system keeps: a copy into it is refused by the plan, in its own word, and nothing is written");
	CK(plan_says(FOP_MOVE, T("free/new.gba"), T("kept")) == FOP_E_KEPT && is(T("free/new.gba"), 70, 9000),
	   "a place the system keeps: a move into it is refused by the plan");
	CK(plan_says(FOP_MOVE, T("kept/run.sh"), T("out")) == FOP_E_KEPT && is(T("kept/run.sh"), 71, 3000) &&
	   entries_in(T("out")) == 0,
	   "a place the system keeps: a move out of it is refused by the plan, and nothing was copied first");
	CK(plan_says(FOP_DELETE, T("kept/run.sh"), NULL) == FOP_E_KEPT && is(T("kept/run.sh"), 71, 3000),
	   "a place the system keeps: a delete in it is refused by the plan");
	CK(fop_rename(T("kept"), "run.sh", "other.sh", NULL) == FOP_E_KEPT && fop_new_folder(T("kept"), "New") == FOP_E_KEPT &&
	   is(T("kept/run.sh"), 71, 3000) && entries_in(T("kept")) == 2,
	   "a place the system keeps: a rename and a new folder in it are refused in the same word");

	paths[0] = T("kept/run.sh");
	paths[1] = T("kept/dir");
	r = job_n(FOP_COPY, paths, 2, T("out"), NULL, FOP_CLASH_ASK, &err);
	CK(err == FOP_OK && r.state == FOP_DONE && is(T("out/run.sh"), 71, 3000) && is(T("out/dir/in.txt"), 72, 400) &&
	   is(T("kept/run.sh"), 71, 3000) && is(T("kept/dir/in.txt"), 72, 400),
	   "a place the system keeps: a copy out of it works, a file and a folder");

	/* Kept only after the plan looked: the first write is refused */
	paths[0] = T("free/new.gba");
	job = fop_plan(FOP_COPY, paths, 1, T("later"), NULL, &err);
	if (chmod(T("later"), 0555)) die("chmod", "later");
	r = job ? fop_run(job) : (fop_result){ .state = FOP_PLANNED };
	fop_free(job);
	CK(job && r.state == FOP_FAILED && r.err == FOP_E_KEPT && entries_in(T("later")) == 0 && is(T("free/new.gba"), 70, 9000),
	   "a place kept after the plan looked: the first write is refused in the same word, and nothing is left");
	/* A file that may not be read is no kept place: another failure */
	if (chmod(T("free/new.gba"), 0)) die("chmod", "new.gba");
	r = job_1(FOP_COPY, T("free/new.gba"), T("out"), NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_FAILED && r.err == FOP_E_IO && entries_in(T("out")) == 2 && parts_under(T("out")) == 0,
	   "a file that may not be read: a failure, and not the word for a kept place");
}

/* ---- A card that is full, a card that fails ---- */

/* The card a check puts under a job */
struct card {
	long long room, room_later;   /* what it says is free: at the first ask, and after it */
	int       room_asks;
	char      room_of[PATH_MAX];  /* the folder the last ask was about */
	long long fail_at;            /* the byte from which every write fails; -1: none does */
	int       fail_sys;
	bool      failed;
	long long stop_at;            /* the byte from which the job is told to stop; -1: never */
	bool      stopped;
	int       stop_tick, ticks;   /* or the tick at which it is; 0: never */
	size_t    piece;              /* the most one write takes; 0: all it is given */
	long long written;
	int       renames;
	fop      *job;
};

static long long card_room(void *ctx, const char *dir)
{
	struct card *c = ctx;

	fmt(c->room_of, sizeof c->room_of, "%s", dir);
	return c->room_asks++ ? c->room_later : c->room;
}

static ssize_t card_write(void *ctx, int fd, const void *buf, size_t n)
{
	struct card *c = ctx;
	ssize_t put;

	if (c->fail_at >= 0 && c->written >= c->fail_at) {
		c->failed = true;
		errno = c->fail_sys;
		return -1;
	}
	if (c->fail_at >= 0 && c->written + (long long)n > c->fail_at) n = (size_t)(c->fail_at - c->written);
	if (c->piece && n > c->piece) n = c->piece;
	put = write(fd, buf, n);
	if (put > 0) c->written += put;
	return put;
}

static void card_tick(void *ctx)
{
	struct card *c = ctx;

	c->ticks++;
	if ((c->stop_at >= 0 && c->written >= c->stop_at) || (c->stop_tick && c->ticks >= c->stop_tick)) {
		c->stopped = true;
		fop_stop(c->job);
	}
}

static void card_init(struct card *c, fop_hooks *hooks)
{
	memset(c, 0, sizeof *c);
	c->fail_at = c->stop_at = -1;
	memset(hooks, 0, sizeof *hooks);
	hooks->write = card_write;
	hooks->tick = card_tick;
	hooks->ctx = c;
}

static void room_before_the_start(void)
{
	const char *paths[2];
	struct card c;
	fop_hooks hooks;
	fop_result r;
	fop_err err;
	fop *job;

	scene("room");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	mkd(T("from/hollow"));
	put(T("from/a.bin"), 90, 1000);
	put(T("from/dir/b.bin"), 91, 2000);
	put(T("from/hollow/nothing"), 92, 0);
	paths[0] = T("from/a.bin");
	paths[1] = T("from/dir");

	card_init(&c, &hooks);
	hooks.free_bytes = card_room;
	c.room = FOP_ROOM_KEPT + 2999;
	job = fop_plan(FOP_COPY, paths, 2, T("to"), &hooks, &err);
	CK(!job && err == FOP_E_ROOM && entries_in(T("to")) == 0 && !strcmp(c.room_of, T("to")),
	   "a card with a byte too few: the copy is refused before it starts, nothing made");
	fop_free(job);

	/* And a card that fills up between the plan and the run */
	c.room = FOP_ROOM_KEPT + 3000;
	c.room_later = FOP_ROOM_KEPT + 2999;
	c.room_asks = 0;
	job = fop_plan(FOP_COPY, paths, 2, T("to"), &hooks, &err);
	CK(job && err == FOP_OK, "a card with just the room, and the room that is kept: planned");
	r = job ? fop_run(job) : (fop_result){ 0 };
	fop_free(job);
	CK(r.state == FOP_FAILED && r.err == FOP_E_ROOM && !r.items_done && !strcmp(r.path, T("to")) &&
	   entries_in(T("to")) == 0, "a card that filled up since the plan: the run is refused, nothing made");

	c.room = c.room_later = 0;
	c.room_asks = 0;
	job = fop_plan(FOP_MOVE, paths, 2, T("to"), &hooks, &err);
	CK(job && err == FOP_OK, "a full card, a move inside it: planned, it writes no byte");
	fop_free(job);
	hooks.other_card = true;
	job = fop_plan(FOP_MOVE, paths, 2, T("to"), &hooks, &err);
	CK(!job && err == FOP_E_ROOM, "a full card, a move from another card: refused");
	fop_free(job);
	hooks.other_card = false;
	r = job_1(FOP_COPY, T("from/hollow"), T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("to/hollow/nothing"), 92, 0), "a full card, a copy of no bytes: done");

	/* No hook: the card's own word (statvfs), and a scratch folder has
	 * room for a kilobyte */
	r = job_1(FOP_COPY, T("from/a.bin"), T("to"), NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("to/a.bin"), 90, 1000), "the card's own word for its room: a small copy has it");
}

static int card_rename(void *ctx, const char *from, const char *to)
{
	struct card *c = ctx;

	(void)from; (void)to;
	c->renames++;
	errno = EXDEV;
	return -1;
}

/* A move planned as one rename asks for no room. Where the rename cannot
 * do it, the room is asked for before the first byte. */
static void room_where_rename_cannot(void)
{
	struct card c;
	fop_hooks hooks;
	fop_result r;
	fop_err err;
	fop *job;

	scene("room-exdev");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 93, 1000);
	card_init(&c, &hooks);
	hooks.free_bytes = card_room;
	hooks.rename = card_rename;
	c.room = c.room_later = FOP_ROOM_KEPT + 999;

	job = fop_plan(FOP_MOVE, &(const char *){ T("from/a.bin") }, 1, T("to"), &hooks, &err);
	CK(job && !c.room_asks, "a move planned as one rename: no room asked for");
	r = job ? fop_run(job) : (fop_result){ 0 };
	fop_free(job);
	CK(r.state == FOP_FAILED && r.err == FOP_E_ROOM && c.renames == 1 && c.room_asks == 1 &&
	   is(T("from/a.bin"), 93, 1000) && entries_in(T("to")) == 0,
	   "a move that turns out to be a copy, a byte too few: refused before the first byte");
	c.room = c.room_later = FOP_ROOM_KEPT + 1000;
	r = job_1(FOP_MOVE, T("from/a.bin"), T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("to/a.bin"), 93, 1000) && gone(T("from/a.bin")),
	   "a move that turns out to be a copy, with the room: done");
}

static void full_in_the_middle(void)
{
	const char *paths[3];
	fop_progress at;
	struct card c;
	fop_hooks hooks;
	fop_result r;
	fop_err err;
	fop *job;

	scene("full-middle");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 94, 5000);
	put(T("from/b.bin"), 95, 700000);
	put(T("from/c.bin"), 96, 5000);
	paths[0] = T("from/a.bin");
	paths[1] = T("from/b.bin");
	paths[2] = T("from/c.bin");
	card_init(&c, &hooks);
	c.fail_at = 5000 + 300000;
	c.fail_sys = ENOSPC;

	job = fop_plan(FOP_COPY, paths, 3, T("to"), &hooks, &err);
	CK(job != NULL, "a card that fills in the middle: planned");
	if (!job) return;
	r = fop_run(job);
	fop_progress_of(job, &at);
	fop_free(job);
	CK(c.failed && r.state == FOP_FAILED && r.err == FOP_E_ROOM && r.sys == ENOSPC && r.items_done == 1 &&
	   !strcmp(r.path, T("to/b.bin")), "a card that fills in the middle of the second of three: says so, and of which");
	CK(is(T("to/a.bin"), 94, 5000) && entries_in(T("to")) == 1 && parts_under(T("")) == 0,
	   "a card that fills in the middle: the first is whole, the part of the second is gone, the third not begun");
	CK(is(T("from/a.bin"), 94, 5000) && is(T("from/b.bin"), 95, 700000) && is(T("from/c.bin"), 96, 5000),
	   "a card that fills in the middle: the ones copied are all as they were");
	CK(at.items_done == 1 && at.files_done == 1 && at.bytes_done == 5000,
	   "a card that fills in the middle: what is counted is what is there");
}

/* The card pulled out while a move writes to it: every write fails from a
 * byte on. Each file is whole where it was or where it went. */
static void pulled_in_a_move(void)
{
	static const struct { const char *name; unsigned seed; size_t size; } f[] = {
		{ "a.bin", 100, 4000 }, { "dir/b.bin", 101, 300000 }, { "dir/c.bin", 102, 500000 },
		{ "dir/sub/d.bin", 103, 9000 }, { "e.bin", 104, 100 },
	};
	const char *paths[3];
	int there = 0, here = 0, neither = 0;
	struct card c;
	fop_hooks hooks;
	fop_result r;

	scene("pulled");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	mkd(T("from/dir/sub"));
	for (int i = 0; i < 5; i++) put(T("from/%s", f[i].name), f[i].seed, f[i].size);
	paths[0] = T("from/a.bin");
	paths[1] = T("from/dir");
	paths[2] = T("from/e.bin");
	card_init(&c, &hooks);
	hooks.other_card = true;
	c.fail_at = 4000 + 300000 + 123457;
	c.fail_sys = EIO;

	r = job_n(FOP_MOVE, paths, 3, T("to"), &hooks, FOP_CLASH_ASK, NULL);
	for (int i = 0; i < 5; i++) {
		bool from = is(T("from/%s", f[i].name), f[i].seed, f[i].size);
		bool to = is(T("to/%s", f[i].name), f[i].seed, f[i].size);

		there += to;
		here += from;
		neither += !from && !to;
		/* And never a piece of one under its name */
		neither += !to && !gone(T("to/%s", f[i].name));
	}
	CK(c.failed && r.state == FOP_FAILED && r.err == FOP_E_IO && r.sys == EIO && r.items_done == 1 &&
	   !strcmp(r.path, T("to/dir/c.bin")), "a card pulled in the middle of a move: says so, and of which file");
	CK(!neither && there == 2 && here == 3,
	   "a card pulled in the middle of a move: each file is whole where it was or where it went");
	CK(is_dir(T("from/dir")) && is_dir(T("from/dir/sub")) && gone(T("from/a.bin")),
	   "a card pulled in the middle of a move: a folder is not removed while files of it did not go");
}

static void fails_over_a_file_there(void)
{
	struct card c;
	fop_hooks hooks;
	fop_result r;

	scene("fail-replace");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 105, 400000);
	put(T("to/a.bin"), 106, 300);
	card_init(&c, &hooks);
	c.fail_at = 200000;
	c.fail_sys = EIO;
	c.piece = 7001;
	r = job_1(FOP_COPY, T("from/a.bin"), T("to"), &hooks, FOP_CLASH_REPLACE);
	CK(r.state == FOP_FAILED && r.err == FOP_E_IO && is(T("to/a.bin"), 106, 300) && entries_in(T("to")) == 1 &&
	   is(T("from/a.bin"), 105, 400000), "a replace that fails in the middle: the file that was there is as it was");
}

static ssize_t writes_nothing(void *ctx, int fd, const void *buf, size_t n)
{
	(void)ctx; (void)fd; (void)buf; (void)n;
	return 0;
}

static void card_takes_no_byte(void)
{
	fop_hooks hooks = { .write = writes_nothing };
	fop_result r;

	scene("no-byte");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 107, 4000);
	r = job_1(FOP_COPY, T("from/a.bin"), T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_FAILED && r.err == FOP_E_IO && entries_in(T("to")) == 0,
	   "a card that takes no byte and says no error: the copy fails, it does not wait for ever");
}

/* A card that says it took the bytes and kept half of them (the cards sold
 * as larger than they are do that) */
static ssize_t drops_bytes(void *ctx, int fd, const void *buf, size_t n)
{
	(void)ctx;
	return write(fd, buf, n / 2) < 0 ? -1 : (ssize_t)n;
}

static void card_drops_bytes(void)
{
	fop_hooks hooks = { .write = drops_bytes, .other_card = true };
	fop_result r;

	scene("drops");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 108, 4000);
	r = job_1(FOP_MOVE, T("from/a.bin"), T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_FAILED && r.err == FOP_E_IO && !strcmp(r.path, T("to/a.bin")),
	   "a card that keeps fewer bytes than it says: what landed is checked, and the move fails");
	CK(is(T("from/a.bin"), 108, 4000) && entries_in(T("to")) == 0,
	   "a card that keeps fewer bytes than it says: the original is not removed, and no short file has its name");
}

/* A file cut short by another program while it is copied */
static ssize_t cuts_the_source(void *ctx, int fd, const void *buf, size_t n)
{
	if (truncate(ctx, 1000)) return -1;
	return write(fd, buf, n);
}

static void file_changes_under_the_copy(void)
{
	char source[PATH_MAX];
	fop_hooks hooks = { .write = cuts_the_source, .ctx = source };
	fop_result r;

	scene("changes");
	mkd(T("from"));
	mkd(T("to"));
	fmt(source, sizeof source, "%s", T("from/a.bin"));
	put(source, 109, 600000);
	r = job_1(FOP_COPY, source, T("to"), &hooks, FOP_CLASH_ASK);
	CK(r.state == FOP_FAILED && r.err == FOP_E_IO && !strcmp(r.path, source) && entries_in(T("to")) == 0,
	   "a file cut short while it is copied: the copy fails, and no file that never was has its name");
}

static void no_job(void)
{
	fop_progress at;
	fop_result r = fop_run(NULL);

	memset(&at, 1, sizeof at);
	fop_progress_of(NULL, &at);
	fop_stop(NULL);
	fop_set_clash(NULL, FOP_CLASH_REPLACE);
	fop_free(NULL);
	CK(r.state == FOP_FAILED && r.err == FOP_E_ARGS && !at.items && !at.bytes && !*at.name && !fop_clashes(NULL),
	   "no job: nothing to run, to stop or to read");
}

/* ---- Stop ---- */

static void stop_in_a_copy(void)
{
	const char *paths[3];
	fop_progress at;
	struct card c;
	fop_hooks hooks;
	fop_result r;
	fop_err err;

	scene("stop-copy");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 110, 5000);
	put(T("from/b.bin"), 111, 700000);
	put(T("from/c.bin"), 112, 5000);
	paths[0] = T("from/a.bin");
	paths[1] = T("from/b.bin");
	paths[2] = T("from/c.bin");
	card_init(&c, &hooks);
	c.stop_at = 5000 + 300000;
	c.piece = 50000;

	c.job = fop_plan(FOP_COPY, paths, 3, T("to"), &hooks, &err);
	CK(c.job != NULL, "stop in the middle of a copy: planned");
	if (!c.job) return;
	r = fop_run(c.job);
	fop_progress_of(c.job, &at);
	CK(c.stopped && r.state == FOP_STOPPED && r.err == FOP_OK && r.items_done == 1,
	   "stop in the middle of a copy: it ends at its next piece and says stopped");
	CK(c.written < 5000 + 300000 + 2 * 50000, "stop in the middle of a copy: no more than a piece after it");
	CK(is(T("to/a.bin"), 110, 5000) && entries_in(T("to")) == 1 && parts_under(T("")) == 0,
	   "stop in the middle of a copy: what was done stays, the file in hand is as if never started");
	CK(is(T("from/a.bin"), 110, 5000) && is(T("from/b.bin"), 111, 700000) && is(T("from/c.bin"), 112, 5000),
	   "stop in the middle of a copy: the ones copied are all as they were");
	CK(at.items_done == 1 && at.files_done == 1 && at.bytes_done == 5000 && !strcmp(at.name, "b.bin"),
	   "stop in the middle of a copy: what is counted is what is there, and the item in hand is named");
	r = fop_run(c.job);
	CK(r.state == FOP_FAILED && r.err == FOP_E_ARGS && entries_in(T("to")) == 1, "a job is run once: a second run does nothing");
	fop_free(c.job);
}

static void stop_in_a_move(void)
{
	static const struct { const char *name; unsigned seed; size_t size; } f[] = {
		{ "a.bin", 113, 4000 }, { "dir/b.bin", 114, 300000 }, { "dir/c.bin", 115, 500000 },
		{ "dir/sub/d.bin", 116, 9000 }, { "e.bin", 117, 100 },
	};
	const char *paths[3];
	int there = 0, here = 0, bad = 0;
	struct card c;
	fop_hooks hooks;
	fop_result r;
	fop_err err;

	scene("stop-move");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	mkd(T("from/dir/sub"));
	for (int i = 0; i < 5; i++) put(T("from/%s", f[i].name), f[i].seed, f[i].size);
	paths[0] = T("from/a.bin");
	paths[1] = T("from/dir");
	paths[2] = T("from/e.bin");
	card_init(&c, &hooks);
	hooks.other_card = true;
	c.stop_at = 4000 + 300000 + 123457;
	c.piece = 30000;

	c.job = fop_plan(FOP_MOVE, paths, 3, T("to"), &hooks, &err);
	CK(c.job != NULL, "stop in the middle of a move to another card: planned");
	if (!c.job) return;
	r = fop_run(c.job);
	fop_free(c.job);
	for (int i = 0; i < 5; i++) {
		bool from = is(T("from/%s", f[i].name), f[i].seed, f[i].size);
		bool to = is(T("to/%s", f[i].name), f[i].seed, f[i].size);

		there += to;
		here += from;
		bad += from == to;                               /* in neither, or in both */
		bad += !to && !gone(T("to/%s", f[i].name));     /* a piece of one under its name */
	}
	CK(c.stopped && r.state == FOP_STOPPED && r.err == FOP_OK && r.items_done == 1,
	   "stop in the middle of a move to another card: says stopped");
	CK(!bad && there == 2 && here == 3 && parts_under(T("")) == 0,
	   "stop in the middle of a move to another card: each file is whole in one place, and no part left");
	CK(is_dir(T("from/dir/sub")) && is_dir(T("to/dir")), "stop in the middle of a move: the folder is in both places, each with its files");

	/* The rest goes with a second move: replace puts a folder's files
	 * into the folder that is there */
	paths[0] = T("from/dir");
	paths[1] = T("from/e.bin");
	r = job_n(FOP_MOVE, paths, 2, T("to"), &(fop_hooks){ .other_card = true }, FOP_CLASH_REPLACE, NULL);
	there = 0;
	for (int i = 0; i < 5; i++) there += is(T("to/%s", f[i].name), f[i].seed, f[i].size);
	CK(r.state == FOP_DONE && there == 5 && entries_in(T("from")) == 0, "a stopped move, moved again: all of it is there");
}

static void stop_in_one_card(void)
{
	const char *paths[4];
	struct card c;
	fop_hooks hooks;
	fop_result r;
	fop_err err;

	scene("stop-near");
	mkd(T("from"));
	mkd(T("to"));
	for (int i = 0; i < 4; i++) {
		put(T("from/%d.bin", i), 120 + (unsigned)i, 1000);
		paths[i] = strdup(T("from/%d.bin", i));
	}
	card_init(&c, &hooks);
	c.stop_tick = 2;
	c.job = fop_plan(FOP_MOVE, paths, 4, T("to"), &hooks, &err);
	r = c.job ? fop_run(c.job) : (fop_result){ 0 };
	fop_free(c.job);
	CK(r.state == FOP_STOPPED && r.items_done == 2 && is(T("to/0.bin"), 120, 1000) && is(T("to/1.bin"), 121, 1000) &&
	   is(T("from/2.bin"), 122, 1000) && is(T("from/3.bin"), 123, 1000) && entries_in(T("to")) == 2 &&
	   entries_in(T("from")) == 2, "stop in a move inside a card: the items moved stay moved, the rest are where they were");
	for (int i = 0; i < 4; i++) free((char *)paths[i]);
}

/* A folder whose files go into the folder that is there, one rename each:
 * a stop ends it between two of them */
static void stop_in_a_merge(void)
{
	int went = 0, stayed = 0;
	struct card c;
	fop_hooks hooks;
	fop_result r;
	fop_err err;

	scene("stop-merge");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	mkd(T("to/dir"));
	for (int i = 0; i < 4; i++) put(T("from/dir/%d.bin", i), 126 + (unsigned)i, 1000);
	card_init(&c, &hooks);
	c.stop_tick = 2;
	c.job = fop_plan(FOP_MOVE, &(const char *){ T("from/dir") }, 1, T("to"), &hooks, &err);
	if (c.job) fop_set_clash(c.job, FOP_CLASH_REPLACE);
	r = c.job ? fop_run(c.job) : (fop_result){ 0 };
	fop_free(c.job);
	for (int i = 0; i < 4; i++) {
		went += is(T("to/dir/%d.bin", i), 126 + (unsigned)i, 1000);
		stayed += is(T("from/dir/%d.bin", i), 126 + (unsigned)i, 1000);
	}
	CK(r.state == FOP_STOPPED && !r.items_done && went == 2 && stayed == 2,
	   "stop while a folder's files go into the folder that is there: it ends between two of them");
}

/* Whether `job` kept a move of `from` to `to`, both in the scene's folder */
static bool kept_move(const fop *job, const char *from, const char *to, bool folder)
{
	const fop_moved *m;
	const int n = fop_moves(job, &m);

	for (int i = 0; i < n; i++)
		if (!strcmp(m[i].from, T("%s", from)) && !strcmp(m[i].to, T("%s", to))) return m[i].folder == folder;
	return false;
}

/* `n` items of the scene's folder "from" moved to its folder "to", with the
 * moves kept: the job after its run */
static fop *move_and_keep(const char *const *names, int n, const fop_hooks *hooks, fop_clash way, fop_result *res)
{
	const char *paths[4];
	fop_err err;
	fop *job;

	for (int i = 0; i < n; i++) paths[i] = T("from/%s", names[i]);
	if (!(job = fop_plan(FOP_MOVE, paths, n, T("to"), hooks, &err))) die("plan", names[0]);
	if (way != FOP_CLASH_ASK) fop_set_clash(job, way);
	fop_keep_moves(job);
	*res = fop_run(job);
	return job;
}

/* What a move says it moved: what the system is told, so that a playlist
 * follows. Only what is wholly done, and a folder that went whole once. */
static void a_move_says_what_moved(void)
{
	static const char *const BOTH[] = { "a.bin", "dir" }, *const DIR_[] = { "dir" };
	const fop_moved *m;
	struct card c;
	fop_hooks hooks, far = { .other_card = true };
	fop_result r;
	fop *job;
	int n;

	for (int apart = 0; apart < 2; apart++) {
		scene(apart ? "says-far" : "says-near");
		mkd(T("from"));
		mkd(T("to"));
		mkd(T("from/dir"));
		mkd(T("from/dir/sub"));
		put(T("from/a.bin"), 140, 1000);
		put(T("from/dir/x"), 141, 2000);
		put(T("from/dir/sub/y"), 142, 3000);
		job = move_and_keep(BOTH, 2, apart ? &far : NULL, FOP_CLASH_ASK, &r);
		CK(r.state == FOP_DONE && fop_moves(job, &m) == 2 && kept_move(job, "from/a.bin", "to/a.bin", false) &&
		   kept_move(job, "from/dir", "to/dir", true),
		   apart ? "what a move to another card says it moved: a file, and a folder once for all in it"
		         : "what a move in one card says it moved: a file, and a folder once for all in it");
		fop_free(job);
	}

	/* The name it got, not the one it had */
	scene("says-both");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	mkd(T("to/dir"));
	put(T("from/dir/x"), 143, 100);
	put(T("to/dir/x"), 144, 100);
	job = move_and_keep(DIR_, 1, &far, FOP_CLASH_KEEP_BOTH, &r);
	CK(r.state == FOP_DONE && fop_moves(job, &m) == 1 && kept_move(job, "from/dir", "to/dir 2", true),
	   "a name that is there, both kept: the move says the name it got");
	fop_free(job);

	/* Into the folder of its name: that one was there, so each file */
	mkd(T("from/dir"));
	put(T("from/dir/x"), 145, 100);
	put(T("from/dir/z"), 146, 100);
	job = move_and_keep(DIR_, 1, NULL, FOP_CLASH_REPLACE, &r);
	CK(r.state == FOP_DONE && fop_moves(job, &m) == 2 && kept_move(job, "from/dir/x", "to/dir/x", false) &&
	   kept_move(job, "from/dir/z", "to/dir/z", false), "a folder into the one of its name: each file that went");
	fop_free(job);

	/* A link stays, and its folder with it: the folder did not move */
	scene("says-left");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	put(T("from/dir/x"), 147, 100);
	if (symlink("x", T("from/dir/alias"))) die("link", "alias");
	job = move_and_keep(DIR_, 1, &far, FOP_CLASH_ASK, &r);
	CK(r.state == FOP_DONE && r.skipped == 1 && fop_moves(job, &m) == 1 && kept_move(job, "from/dir/x", "to/dir/x", false),
	   "a folder that something is left in: the file that went, and never the folder");
	fop_free(job);

	/* A card that fails in the second file: the first went */
	scene("says-failed");
	mkd(T("from"));
	mkd(T("to"));
	mkd(T("from/dir"));
	put(T("from/dir/b.bin"), 148, 300000);
	put(T("from/dir/c.bin"), 149, 300000);
	card_init(&c, &hooks);
	hooks.other_card = true;
	c.fail_at = 300000 + 123457;
	c.fail_sys = EIO;
	job = move_and_keep(DIR_, 1, &hooks, FOP_CLASH_ASK, &r);
	n = fop_moves(job, &m);
	CK(c.failed && r.state == FOP_FAILED && n == 1 && !m[0].folder && gone(m[0].from) && !gone(m[0].to),
	   "a card that fails in the middle of a folder: the one file that went, not the one in hand and not the folder");
	fop_free(job);

	/* ...and in the one file there is: nothing moved, nothing is said */
	scene("says-nothing");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 150, 300000);
	card_init(&c, &hooks);
	hooks.other_card = true;
	c.fail_at = 123457;
	c.fail_sys = EIO;
	job = move_and_keep(BOTH, 1, &hooks, FOP_CLASH_ASK, &r);
	CK(c.failed && r.state == FOP_FAILED && !fop_moves(job, &m), "a move that failed says that nothing moved");
	fop_free(job);

	/* Not asked for: an unpack's own move */
	if (!(job = fop_plan(FOP_MOVE, &(const char *){ T("from/a.bin") }, 1, T("to"), NULL, NULL))) die("plan", "a.bin");
	r = fop_run(job);
	CK(r.state == FOP_DONE && !fop_moves(job, &m), "a move that nobody asked to keep keeps nothing");
	fop_free(job);
}

static void stop_before_the_start(void)
{
	fop_result r;
	fop_err err;
	fop *job;

	scene("stop-first");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 124, 1000);
	job = fop_plan(FOP_COPY, &(const char *){ T("from/a.bin") }, 1, T("to"), NULL, &err);
	if (job) fop_stop(job);
	r = job ? fop_run(job) : (fop_result){ 0 };
	fop_free(job);
	CK(r.state == FOP_STOPPED && !r.items_done && entries_in(T("to")) == 0, "stop before the run: nothing is done");
}

/* Files runs a job on a thread of its own, and reads how far it is and
 * stops it from the one that draws. The gate holds the job inside its
 * first write until this thread has done both. */
struct gate {
	pthread_mutex_t lock;
	pthread_cond_t  turn;
	int             writes;
	bool            open;
	fop            *job;
	fop_result      res;
};

static ssize_t gate_write(void *ctx, int fd, const void *buf, size_t n)
{
	struct gate *g = ctx;

	pthread_mutex_lock(&g->lock);
	g->writes++;
	pthread_cond_broadcast(&g->turn);
	while (!g->open) pthread_cond_wait(&g->turn, &g->lock);
	pthread_mutex_unlock(&g->lock);
	return write(fd, buf, n);
}

static void *gate_run(void *ctx)
{
	struct gate *g = ctx;

	g->res = fop_run(g->job);
	return NULL;
}

static void stop_from_another_thread(void)
{
	struct gate g = { .lock = PTHREAD_MUTEX_INITIALIZER, .turn = PTHREAD_COND_INITIALIZER };
	fop_hooks hooks = { .write = gate_write, .ctx = &g };
	fop_progress at;
	pthread_t thread;
	fop_err err;

	scene("stop-thread");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/big.bin"), 125, 900000);
	g.job = fop_plan(FOP_COPY, &(const char *){ T("from/big.bin") }, 1, T("to"), &hooks, &err);
	CK(g.job != NULL, "a job on a thread of its own: planned");
	if (!g.job) return;
	if (pthread_create(&thread, NULL, gate_run, &g)) die("thread", "gate_run");
	pthread_mutex_lock(&g.lock);
	while (!g.writes) pthread_cond_wait(&g.turn, &g.lock);
	pthread_mutex_unlock(&g.lock);
	fop_progress_of(g.job, &at);
	fop_stop(g.job);
	pthread_mutex_lock(&g.lock);
	g.open = true;
	pthread_cond_broadcast(&g.turn);
	pthread_mutex_unlock(&g.lock);
	pthread_join(thread, NULL);
	fop_free(g.job);
	CK(at.items == 1 && at.bytes == 900000 && !at.items_done && !strcmp(at.name, "big.bin"),
	   "a job on a thread of its own: how far it is, read from another thread while it writes");
	CK(g.res.state == FOP_STOPPED && entries_in(T("to")) == 0 && is(T("from/big.bin"), 125, 900000),
	   "a job on a thread of its own: stopped from another thread, the file in hand as if never started");
}

/* ---- Delete ---- */

static void delete_a_tree(void)
{
	const char *paths[3];
	fop_progress at;
	fop_result r;
	fop_err err;
	fop *job;

	scene("delete");
	mkd(T("keep"));
	mkd(T("in"));
	mkd(T("in/dir"));
	mkd(T("in/dir/sub"));
	mkd(T("in/dir/sub/empty"));
	put(T("keep/k.txt"), 130, 100);
	put(T("in/a.txt"), 131, 100);
	put(T("in/stays.txt"), 132, 100);
	put(T("in/dir/b.txt"), 133, 200);
	put(T("in/dir/sub/c.txt"), 134, 300);
	if (symlink("../../keep", T("in/dir/way out")) || symlink("../keep/k.txt", T("in/alias")) ||
	    mkfifo(T("in/dir/pipe"), 0644))
		die("link", "in");
	paths[0] = T("in/dir");
	paths[1] = T("in/a.txt");
	paths[2] = T("in/alias");

	job = fop_plan(FOP_DELETE, paths, 3, NULL, NULL, &err);
	CK(job && err == FOP_OK && fop_clashes(job) == 0, "delete: planned");
	if (!job) return;
	r = fop_run(job);
	fop_progress_of(job, &at);
	fop_free(job);
	CK(r.state == FOP_DONE && r.items_done == 3 && !r.skipped && !*r.first, "delete: done");
	CK(entries_in(T("in")) == 1 && is(T("in/stays.txt"), 132, 100), "delete: a folder with all in it, a file and a link are gone, the rest stays");
	CK(is(T("keep/k.txt"), 130, 100) && entries_in(T("keep")) == 1, "delete: a link is removed, what it led to is not");
	CK(at.items_done == 3 && at.files == 3 && at.files_done == 3 && at.bytes_done == 600, "delete: counted as done");
}

static void stop_in_a_delete(void)
{
	int left = 0;
	struct card c;
	fop_hooks hooks;
	fop_result r;
	fop_err err;

	scene("stop-delete");
	mkd(T("in"));
	mkd(T("in/dir"));
	for (int i = 0; i < 6; i++) put(T("in/dir/%d.bin", i), 140 + (unsigned)i, 1000);
	card_init(&c, &hooks);
	c.stop_tick = 3;
	c.job = fop_plan(FOP_DELETE, &(const char *){ T("in/dir") }, 1, NULL, &hooks, &err);
	r = c.job ? fop_run(c.job) : (fop_result){ 0 };
	fop_free(c.job);
	for (int i = 0; i < 6; i++) left += is(T("in/dir/%d.bin", i), 140 + (unsigned)i, 1000);
	CK(r.state == FOP_STOPPED && !r.items_done && left == 3 && entries_in(T("in/dir")) == 3,
	   "stop in the middle of a delete: it ends between two entries, the rest are whole");
}

/* ---- The small ones ---- */

/* Whether `dir` has an entry written exactly `name`, byte for byte */
static bool has_name(const char *dir, const char *name)
{
	struct dirent *e;
	bool has = false;
	DIR *d = opendir(dir);

	if (!d) return false;
	while (!has && (e = readdir(d))) has = !strcmp(e->d_name, name);
	closedir(d);
	return has;
}

static void names_a_card_holds(void)
{
	static const char *const good[] = { "a", "a.txt", ".hidden", "two words.txt", "caf\xc3\xa9", "v1.2.3", "a..b" };
	static const char *const bad[] = {
		"", ".", "..", "a/b", "a\\b", "a:b", "a*b", "a?b", "a\"b", "a<b", "a>b", "a|b", "a\nb", "a\tb",
		"a\x7f", "a\x01", "name ", "name.", " ", FOP_PART_PREFIX "abc",
	};
	char long_name[300];
	int wrong = 0;

	for (size_t i = 0; i < sizeof good / sizeof *good; i++) wrong += !fop_name_ok(good[i]);
	memset(long_name, 'x', sizeof long_name);
	long_name[255] = '\0';
	wrong += !fop_name_ok(long_name);
	CK(!wrong, "names: a plain one, one with a dot first, with spaces, with an accent, of 255 bytes are taken");
	wrong = 0;
	for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) wrong += fop_name_ok(bad[i]);
	long_name[255] = 'x';
	long_name[256] = '\0';
	wrong += fop_name_ok(long_name) + fop_name_ok(NULL);
	CK(!wrong, "names: none, \".\" and \"..\", a sign no card takes, a space or dot at the end, 256 bytes, a part's name are refused");
}

static void rename_an_entry(void)
{
	struct stat a, b;

	scene("rename");
	mkd(T("dir"));
	put(T("a.txt"), 150, 100);
	put(T("b.txt"), 151, 200);
	put(T("dir/in.txt"), 152, 300);

	CK(fop_rename(T(""), "a.txt", "first.txt", NULL) == FOP_OK && is(T("first.txt"), 150, 100) && gone(T("a.txt")),
	   "rename a file: it has the new name, with its bytes");
	CK(fop_rename(T(""), "dir", "folder", NULL) == FOP_OK && is(T("folder/in.txt"), 152, 300) && gone(T("dir")),
	   "rename a folder: it has the new name, with what is in it");
	CK(fop_rename(T(""), "first.txt", "b.txt", NULL) == FOP_E_EXISTS && fop_rename(T(""), "first.txt", "folder", NULL) == FOP_E_EXISTS &&
	   is(T("first.txt"), 150, 100) && is(T("b.txt"), 151, 200) && entries_in(T("")) == 3,
	   "rename to a name that is taken: refused, nothing touched");
	CK(fop_rename(T(""), "first.txt", "a/b", NULL) == FOP_E_NAME && fop_rename(T(""), "first.txt", "what?", NULL) == FOP_E_NAME &&
	   fop_rename(T(""), "first.txt", "", NULL) == FOP_E_NAME && fop_rename(T(""), "first.txt", "..", NULL) == FOP_E_NAME &&
	   fop_rename(T(""), "first.txt", "end.", NULL) == FOP_E_NAME && is(T("first.txt"), 150, 100),
	   "rename to a name no card takes: refused, nothing touched");
	CK(fop_rename(T(""), "none.txt", "some.txt", NULL) == FOP_E_GONE && fop_rename(T("nowhere"), "a", "b", NULL) == FOP_E_GONE,
	   "rename what is not there: refused");
	CK(fop_rename(T(""), "folder/in.txt", "out.txt", NULL) == FOP_E_ARGS && fop_rename(T(""), "", "x", NULL) == FOP_E_ARGS &&
	   fop_rename(NULL, "a", "b", NULL) == FOP_E_ARGS && is(T("folder/in.txt"), 152, 300), "rename with a path for a name: refused");
	CK(fop_rename(T(""), "first.txt", "first.txt", NULL) == FOP_OK && is(T("first.txt"), 150, 100), "rename to the name it has: nothing to do");

	CK(fop_rename(T(""), "first.txt", "FIRST.txt", NULL) == FOP_OK && has_name(T(""), "FIRST.txt") &&
	   !has_name(T(""), "first.txt") && is(T("FIRST.txt"), 150, 100) && entries_in(T("")) == 3,
	   "rename to other capitals of its own name: taken, and the folder reads back the new ones");
	/* On a card that takes capitals as the same, another entry's name in
	 * other capitals is that entry: taken. Elsewhere it is a free name. */
	if (!lstat(T("B.TXT"), &a) && !lstat(T("b.txt"), &b) && a.st_ino == b.st_ino)
		CK(fop_rename(T(""), "FIRST.txt", "B.TXT", NULL) == FOP_E_EXISTS && is(T("FIRST.txt"), 150, 100) && is(T("b.txt"), 151, 200),
		   "rename to another entry's name in other capitals: refused");
	/* Two names of one file are two entries: the one is not the other in
	 * other capitals */
	if (link(T("b.txt"), T("twin.txt"))) die("link", "twin.txt");
	CK(fop_rename(T(""), "b.txt", "twin.txt", NULL) == FOP_E_EXISTS && is(T("b.txt"), 151, 200) && is(T("twin.txt"), 151, 200),
	   "rename to the other name of the same file: refused, both stay");
}

/* Linux's rename where a card takes capitals as the same: an entry and its
 * other spelling are one inode, and vfs_rename (fs/namei.c) answers a rename
 * of an inode to itself with success and changes nothing. A Mac's own does
 * change the spelling. And the rename of number `refuse`, from 1, fails, with
 * `on` each one after it too. */
struct linux_card {
	int  renames, refuse;
	bool on;
};

static int linux_rename(void *ctx, const char *from, const char *to)
{
	struct linux_card *c = ctx;
	struct stat a, b;

	c->renames++;
	if (c->refuse && (c->on ? c->renames >= c->refuse : c->renames == c->refuse)) {
		errno = EIO;
		return -1;
	}
	if (!lstat(from, &a) && !lstat(to, &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino) return 0;
	return rename(from, to);
}

static void rename_capitals_as_linux(void)
{
	struct linux_card c = { 0 };
	const fop_hooks hooks = { .rename = linux_rename, .ctx = &c };
	bool told = true, whole = true;
	int steps = 0, files = 2;
	struct stat a, b;

	scene("rename-capitals");
	put(T("first.txt"), 154, 100);
	mkd(T("dir"));
	put(T("dir/in.txt"), 155, 300);
	if (lstat(T("FIRST.TXT"), &a) || lstat(T("first.txt"), &b) || a.st_ino != b.st_ino) {
		printf("skip a rename to other capitals as Linux answers it: this disk takes them as two names\n");
		return;
	}
	CK(fop_rename(T(""), "first.txt", "First.txt", &hooks) == FOP_OK && has_name(T(""), "First.txt") && !has_name(T(""), "first.txt") &&
	   is(T("First.txt"), 154, 100) && entries_in(T("")) == 2,
	   "rename a file to other capitals where the kernel says done and changes nothing: the folder reads back the new ones");
	CK(fop_rename(T(""), "dir", "Dir", &hooks) == FOP_OK && has_name(T(""), "Dir") && !has_name(T(""), "dir") &&
	   is(T("Dir/in.txt"), 155, 300) && entries_in(T("")) == 2,
	   "and a folder, with what is in it");

	/* Each rename it takes refused: done with the new spelling, or not done
	 * with the old one */
	for (int at = 1; at < 10; at++, files++) {
		char old[32], name[32];
		fop_err err;

		fmt(old, sizeof old, "game %d.sav", at);
		fmt(name, sizeof name, "Game %d.sav", at);
		put(T("%s", old), 160 + (unsigned)at, 500);
		c = (struct linux_card){ .refuse = at };
		err = fop_rename(T(""), old, name, &hooks);
		if (c.renames < at) {
			steps = at - 1;
			told = told && err == FOP_OK && has_name(T(""), name);
			break;
		}
		told = told && (err == FOP_OK ? has_name(T(""), name) : has_name(T(""), old));
		whole = whole && is(T("%s", old), 160 + (unsigned)at, 500) && entries_in(T("")) == files + 1;
	}
	CK(steps >= 1 && told, "each rename of it refused: the new spelling where it says done, the old one where it says not");
	CK(whole, "and the file is whole, with nothing beside it");

	/* A card that goes bad in the middle: neither spelling can be given */
	put(T("bad.sav"), 180, 500);
	c = (struct linux_card){ .refuse = 3, .on = true };
	CK(fop_rename(T(""), "bad.sav", "Bad.sav", &hooks) != FOP_OK && (is(T("bad.sav"), 180, 500) || is(T("Bad 2.sav"), 180, 500)) && parts_under(T("")) == 0,
	   "a card that refuses each rename from the third on: said, and the file is whole under a name that no sweep takes");
}

/* confirm_sync's rename, which answers as linux_rename does and refuses one */
static int confirm_rename(void *ctx, const char *from, const char *to)
{
	struct confirm *c = ctx;
	struct linux_card card = { 0 };

	if (++c->renames != c->refuse) return linux_rename(&card, from, to);
	errno = EIO;
	return -1;
}

static void a_new_name_is_confirmed(void)
{
	struct confirm c = { .n = 0 };
	const fop_hooks hooks = { .rename = confirm_rename, .sync = confirm_sync, .sync_entry = confirm_sync, .ctx = &c };
	struct stat a, b;
	bool told = true;

	scene("rename-confirm");
	mkd(T("in"));
	put(T("in/a.txt"), 156, 100);
	CK(fop_rename(T("in"), "a.txt", "b.txt", &hooks) == FOP_OK && confirmed(&c, T("in/b.txt"), T("in"), NULL),
	   "rename: the file is put on the card by its new name, then its folder");
	mkd(T("in/dir"));
	memset(&c, 0, sizeof c);
	CK(fop_rename(T("in"), "dir", "other", &hooks) == FOP_OK && confirmed(&c, T("in/other"), T("in"), NULL), "rename a folder: the same");
	for (int at = 1; at <= 2; at++) {
		memset(&c, 0, sizeof c);
		c.fail_at = at;
		told = told && fop_rename(T("in"), at == 1 ? "b.txt" : "c.txt", at == 1 ? "c.txt" : "d.txt", &hooks) == FOP_E_IO && c.n == at;
	}
	CK(told && is(T("in/d.txt"), 156, 100), "either of the two not confirmed: the rename is not said to be done, and the file is whole");
	memset(&c, 0, sizeof c);
	CK(fop_rename(T("in"), "d.txt", "D.txt", &hooks) == FOP_OK && confirmed(&c, T("in/D.txt"), T("in"), NULL),
	   "rename to other capitals: the same, by the new spelling");
	if (lstat(T("in/d.TXT"), &a) || lstat(T("in/D.txt"), &b) || a.st_ino != b.st_ino) return;
	/* By way of a free name, and the second step refused: the entry goes
	 * back, and that is a rename too */
	memset(&c, 0, sizeof c);
	c.refuse = 3;
	CK(fop_rename(T("in"), "D.txt", "d.txt", &hooks) != FOP_OK && confirmed(&c, T("in/D.txt"), T("in"), NULL) && is(T("in/D.txt"), 156, 100),
	   "rename to other capitals that fails half way: the name it went back to is confirmed, entry and folder");
}

static void make_a_folder(void)
{
	scene("new-folder");
	put(T("taken"), 153, 10);
	CK(fop_new_folder(T(""), "New Folder") == FOP_OK && is_dir(T("New Folder")) && entries_in(T("New Folder")) == 0,
	   "new folder: made, and empty");
	CK(fop_new_folder(T(""), "New Folder") == FOP_E_EXISTS && fop_new_folder(T(""), "taken") == FOP_E_EXISTS &&
	   is(T("taken"), 153, 10), "new folder with a name that is taken: refused");
	CK(fop_new_folder(T(""), "a/b") == FOP_E_NAME && fop_new_folder(T(""), "") == FOP_E_NAME &&
	   fop_new_folder(T(""), "tail ") == FOP_E_NAME && entries_in(T("")) == 2, "new folder with a name no card takes: refused");
	CK(fop_new_folder(T("nowhere"), "x") == FOP_E_GONE && fop_new_folder(NULL, "x") == FOP_E_ARGS,
	   "new folder where there is no folder: refused");
}

static void a_name_that_is_free(void)
{
	char out[FOP_NAME_MAX + 1], small[8], name[300], path[PATH_MAX];
	size_t len;

	scene("free-name");
	put(T("a.txt"), 154, 1);
	CK(fop_free_name(T(""), "b.txt", false, out, sizeof out) && !strcmp(out, "b.txt"), "a free name: the name itself where it is free");
	CK(fop_free_name(T(""), "a.txt", false, out, sizeof out) && !strcmp(out, "a 2.txt"), "a free name: \"a 2.txt\" where \"a.txt\" is taken");
	put(T("a 2.txt"), 155, 1);
	put(T("a 3.txt"), 156, 1);
	CK(fop_free_name(T(""), "a.txt", false, out, sizeof out) && !strcmp(out, "a 4.txt"), "a free name: the first number that is free");
	mkd(T("v1.2"));
	mkd(T("Mr. Smith"));
	put(T("Vol. 1"), 157, 1);
	CK(fop_free_name(T(""), "v1.2", true, out, sizeof out) && !strcmp(out, "v1.2 2"), "a free name for a folder: the number at its end, a dot in it is no ending");
	CK(fop_free_name(T(""), "Vol. 1", false, out, sizeof out) && !strcmp(out, "Vol. 1 2") &&
	   fop_free_name(T(""), "Mr. Smith", false, out, sizeof out) && !strcmp(out, "Mr. Smith 2"),
	   "a free name: what follows a dot and has a space in it is no ending");
	CK(!fop_free_name(T(""), "a.txt", false, small, 7) && fop_free_name(T(""), "a.txt", false, small, 8) && !fop_free_name(T(""), "b.txt", false, small, 5) &&
	   fop_free_name(T(""), "b.txt", false, small, 6), "a free name that does not fit the caller's room: said, not cut");

	/* A name as long as a name can be: 84 times a character of three
	 * bytes, and ".md". The number takes the room of whole characters. */
	for (len = 0; len < 252; len += 3) memcpy(name + len, "\xe3\x81\x82", 3);
	memcpy(name + len, ".md", 4);
	fmt(path, sizeof path, "%s/%s", scene_dir, name);
	put(path, 158, 1);
	CK(strlen(name) == 255 && fop_free_name(T(""), name, false, out, sizeof out) && strlen(out) == 254 &&
	   !strncmp(out, name, 249) && !strcmp(out + 249, " 2.md") && fop_name_ok(out),
	   "a free name for a name of 255 bytes: the stem gives way at a whole character");
}

static void sweep_the_parts(void)
{
	scene("sweep");
	mkd(T("sub"));
	mkd(T(FOP_PART_PREFIX "folder"));
	put(T(FOP_PART_PREFIX "abc123"), 160, 5000);
	put(T(FOP_PART_PREFIX "zzzzzz"), 161, 0);
	put(T("keep.txt"), 162, 100);
	put(T(".files-party"), 163, 100);
	put(T("sub/" FOP_PART_PREFIX "deep"), 164, 100);

	CK(fop_sweep_parts(T("")) == 2, "sweep: says how many parts it removed");
	CK(gone(T(FOP_PART_PREFIX "abc123")) && gone(T(FOP_PART_PREFIX "zzzzzz")) && is(T("keep.txt"), 162, 100) &&
	   is(T(".files-party"), 163, 100), "sweep: the parts are gone, every other file stays");
	CK(is_dir(T(FOP_PART_PREFIX "folder")) && is(T("sub/" FOP_PART_PREFIX "deep"), 164, 100) && entries_in(T("")) == 4,
	   "sweep: a folder is no part, and the folders in it are not gone into");
	CK(fop_sweep_parts(T("")) == 0 && fop_sweep_parts(T("nowhere")) == 0, "sweep: nothing to remove, or no folder: none");
}

/* ---- One file under two names ----
 *
 * The power gone between the syncs of a rename leaves both names on one
 * file's clusters, on FAT and exFAT. Removing either, or writing over it,
 * frees the other's, and the card goes read-only; to rename one is safe.
 * So a leftover that can be a file's second name is put aside under a name
 * of that file's, .<name>.zyperos-kept, and nothing removes one of those. And
 * the file itself has that data still: where it is to go, or to be written
 * over, it is put aside too, beside the first. One file under two names is a
 * link here. */

#define ASIDE(name) "." name ".zyperos-kept"

static void twin(const char *of, const char *name)
{
	if (link(of, name)) die("link", name);
}

/* The engine's test of a kept name (fop_kept) and the launcher's
 * (leftover_kept_of) say the same of every name here: each number from 0 to
 * past the highest one the launcher gives, after three names, and endings
 * that are no number of that kind. A name one of them takes for a kept file
 * and the other for a plain one is a file the other would list and remove. */
static void kept_as_the_launcher(void)
{
	static const char *const BASE[] = { ".a", ".a.txt", ".b.zyperos-kept.srm", ".", "a", "" };
	static const char *const END[] = { "", "00", "01", "02", "010", "2x", "x2", " 2", "-2", "2 ", "99999999999", ".zyperos-kept", ".zyperos-kept3" };
	char name[96], of[96], first[96] = "";
	int differ = 0;

	for (size_t b = 0; b < sizeof BASE / sizeof *BASE; b++) {
		for (int n = -1; n < LEFTOVER_KEPT_MAX + 60 + (int)(sizeof END / sizeof *END); n++) {
			if (n < 0) snprintf(name, sizeof name, "%s", BASE[b]);
			else if (n < LEFTOVER_KEPT_MAX + 60) snprintf(name, sizeof name, "%s.zyperos-kept%d", BASE[b], n);
			else snprintf(name, sizeof name, "%s.zyperos-kept%s", BASE[b], END[n - LEFTOVER_KEPT_MAX - 60]);
			if (fop_kept(name) == (leftover_kept_of(name, of, sizeof of) != 0)) continue;
			if (!differ++) snprintf(first, sizeof first, "%s", name);
		}
	}
	if (differ) printf("     the first of %d: \"%s\"\n", differ, first);
	CK(differ == 0, "a kept name is one to the engine exactly where it is one to the launcher (src/leftover.h)");
}

/* As it was at a time: a file made in the check has the time of now */
static void at_time(const char *path, long when)
{
	const struct timeval t[2] = { { when, 0 }, { when, 0 } };

	if (utimes(path, t)) die("time", path);
}

static void sweep_puts_a_twin_aside(void)
{
	scene("twin-sweep");
	put(T("song.mp3"), 165, 5000);
	put(T("empty.txt"), 0, 0);
	twin(T("song.mp3"), T(FOP_PART_PREFIX "111111"));
	/* As large, and of another time; as large and of its time, with other
	 * bytes; and one with nothing in it */
	put(T(FOP_PART_PREFIX "222222"), 166, 5000);
	put(T(FOP_PART_PREFIX "333333"), 0, 0);
	put(T(FOP_PART_PREFIX "444444"), 167, 5000);
	at_time(T("song.mp3"), 1500000000);
	at_time(T("empty.txt"), 1400000000);
	at_time(T(FOP_PART_PREFIX "444444"), 1500000000);
	CK(fop_sweep_parts(T("")) == 3 && is(T("song.mp3"), 165, 5000) && gone(T(FOP_PART_PREFIX "111111")) && is(T(ASIDE("song.mp3")), 165, 5000),
	   "sweep: a part that can be a file's second name is put aside, under a hidden name of that file's");
	CK(gone(T(FOP_PART_PREFIX "222222")) && gone(T(FOP_PART_PREFIX "333333")) && gone(T(FOP_PART_PREFIX "444444")),
	   "sweep: a part of another time, one with nothing in it and one with other bytes go");
	/* The file goes, and nothing says any more what the other name is */
	if (unlink(T("song.mp3"))) die("unlink", "song.mp3");
	CK(fop_sweep_parts(T("")) == 0 && is(T(ASIDE("song.mp3")), 165, 5000), "and no later sweep removes it, with the file gone too");
	put(T("song.mp3"), 165, 5000);
	at_time(T("song.mp3"), 1500000000);
	twin(T("song.mp3"), T(FOP_PART_PREFIX "555555"));
	CK(fop_sweep_parts(T("")) == 0 && is(T(ASIDE("song.mp3")), 165, 5000) && is(T(ASIDE("song.mp3") "2"), 165, 5000),
	   "a second one of that file's has the next name, and is never put over the first");
	/* A card check with Repair empties one of the two names: the bytes can
	 * be under the part's */
	put(T("save.srm"), 0, 0);
	put(T(FOP_PART_PREFIX "666666"), 168, 700);
	at_time(T("save.srm"), 1500000000);
	at_time(T(FOP_PART_PREFIX "666666"), 1500000000);
	CK(fop_sweep_parts(T("")) == 0 && is(T(ASIDE("save.srm")), 168, 700), "a part of an empty file's time has that file's bytes, and is put aside for it");
	/* What is in an unpack's part folder says by its name whose it is: an
	 * emptied file of that name counts whatever its time, which nobody
	 * measured after a Repair. A loose part names nobody, and keeps the time */
	mkd(T(FOP_PART_PREFIX "stage"));
	put(T(FOP_PART_PREFIX "stage/disc.bin"), 169, 900);
	put(T("disc.bin"), 0, 0);
	/* A time no other file of the scene has, the emptied save.srm above too */
	at_time(T(FOP_PART_PREFIX "stage/disc.bin"), 1300000000);
	at_time(T("disc.bin"), 1400000000);
	CK(fop_spare(T(FOP_PART_PREFIX "stage"), T(""), NULL) == 0 && is(T(ASIDE("disc.bin")), 169, 900) && gone(T(FOP_PART_PREFIX "stage/disc.bin")),
	   "an entry of a part folder is put aside for an emptied file of its name, of whatever time");
	CK(!fop_name_ok(ASIDE("a.txt")) && !fop_name_ok(ASIDE("a.txt") "9") && fop_name_ok(ASIDE("a.txt") "1") &&
	   fop_name_ok(".zyperos-kept") && fop_name_ok("a.zyperos-kept"),
	   "no name of that kind is given to anything by hand, and every other name is as good as before");
	/* The system gives numbers past nine, to 9999 (src/leftover.h) */
	CK(fop_kept(ASIDE("a.txt") "10") && fop_kept(ASIDE("a.txt") "9999") && !fop_name_ok(ASIDE("a.txt") "10") && !fop_name_ok(ASIDE("a.txt") "480"),
	   "a kept name with a number past nine is one too, as the system makes them, and is given to nothing by hand");
	CK(!fop_kept(ASIDE("a.txt") "0") && !fop_kept(ASIDE("a.txt") "02") && !fop_kept(ASIDE("a.txt") "10000") && !fop_kept(ASIDE("a.txt") "2x") &&
	   fop_name_ok(ASIDE("a.txt") "10000"),
	   "and a number the system gives no kept file makes a name as any other");
	kept_as_the_launcher();
}

static void delete_puts_a_twin_aside(void)
{
	const char *path;
	fop_result r;

	/* A folder nobody listed: a part in it, one in a folder of it, a name
	 * that was put aside before, and what is a leftover and no more */
	scene("twin-delete");
	mkd(T("in"));
	mkd(T("in/D"));
	mkd(T("in/D/sub"));
	put(T("in/D/a.bin"), 170, 3000);
	twin(T("in/D/a.bin"), T("in/D/" FOP_PART_PREFIX "111111"));
	put(T("in/D/b.bin"), 171, 2000);
	put(T("in/D/" FOP_PART_PREFIX "222222"), 172, 100);
	put(T("in/D/sub/" ASIDE("old.bin")), 173, 400);
	put(T("in/D/sub/c.bin"), 174, 400);
	mkd(T("in/D/gone"));
	put(T("in/D/gone/d.bin"), 175, 400);
	r = job_1(FOP_DELETE, T("in/D"), NULL, NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && r.skipped == 2 && is(T("in/D/" ASIDE("a.bin")), 170, 3000) && is(T("in/D/" ASIDE("a.bin") "2"), 170, 3000) &&
	   is(T("in/D/sub/" ASIDE("old.bin")), 173, 400),
	   "delete a folder with a file under two names in it: both names are put aside and stay, as one put aside before does, and what was put aside is counted");
	CK(entries_in(T("in/D")) == 3 && gone(T("in/D/a.bin")) && entries_in(T("in/D/sub")) == 1 && entries_in(T("in")) == 1, "and all the rest of it is gone, leftovers too");

	/* A name put aside that a card check emptied owns nothing on the card
	 * any more: it goes with its folder */
	mkd(T("in/E"));
	put(T("in/E/e.bin"), 179, 300);
	put(T("in/E/" ASIDE("old.bin")), 0, 0);
	r = job_1(FOP_DELETE, T("in/E"), NULL, NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && !r.skipped && gone(T("in/E")), "delete a folder with an emptied name put aside in it: nothing of it is the card's to lose, and the folder goes whole");

	/* One file, in a folder nobody listed; and one whose second name is in
	 * the part folder of an unpack, a folder up */
	put(T("in/one.bin"), 176, 3000);
	twin(T("in/one.bin"), T("in/" FOP_PART_PREFIX "333333"));
	path = T("in/one.bin");
	r = job_1(FOP_DELETE, path, NULL, NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && !r.skipped && gone(T("in/one.bin")) && gone(T("in/" FOP_PART_PREFIX "333333")) && is(T("in/" ASIDE("one.bin")), 176, 3000) &&
	   is(T("in/" ASIDE("one.bin") "2"), 176, 3000),
	   "delete one file with a part that can be its second name beside it: the part is put aside, and then the file itself, and nothing is removed");
	mkd(T("in/M"));
	put(T("in/M/deep.bin"), 177, 3000);
	put(T("in/M/more.bin"), 178, 100);
	mkd(T("in/" FOP_PART_PREFIX "444444"));
	mkd(T("in/" FOP_PART_PREFIX "444444/M"));
	twin(T("in/M/deep.bin"), T("in/" FOP_PART_PREFIX "444444/M/deep.bin"));
	r = job_1(FOP_DELETE, T("in/M/deep.bin"), NULL, NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && gone(T("in/M/deep.bin")) && is(T("in/M/" ASIDE("deep.bin")), 177, 3000) && is(T("in/M/" ASIDE("deep.bin") "2"), 177, 3000) &&
	   gone(T("in/" FOP_PART_PREFIX "444444/M/deep.bin")),
	   "and one whose second name is in a part folder further up: the same, in the file's own folder");
}

static void replace_and_move_put_a_twin_aside(void)
{
	fop_hooks far = { .other_card = true };
	fop_result r;
	ino_t was;

	scene("twin-replace");
	mkd(T("from"));
	mkd(T("to"));
	put(T("from/a.bin"), 180, 900);
	put(T("to/a.bin"), 181, 3000);
	twin(T("to/a.bin"), T("to/" FOP_PART_PREFIX "111111"));
	r = job_1(FOP_COPY, T("from/a.bin"), T("to"), NULL, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && is(T("to/a.bin"), 180, 900) && is(T("to/" ASIDE("a.bin")), 181, 3000) &&
	   is(T("to/" ASIDE("a.bin") "2"), 181, 3000) && parts_under(T("to")) == 0,
	   "replace a file with a part that can be its second name beside it: the part and then the file are put aside, and the new one has the name");
	mkd(T("from/G"));
	mkd(T("to/G"));
	put(T("from/G/b.bin"), 182, 900);
	put(T("to/G/b.bin"), 183, 3000);
	twin(T("to/G/b.bin"), T("to/G/" FOP_PART_PREFIX "222222"));
	r = job_1(FOP_MOVE, T("from/G"), T("to"), NULL, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && is(T("to/G/b.bin"), 182, 900) && is(T("to/G/" ASIDE("b.bin")), 183, 3000) && is(T("to/G/" ASIDE("b.bin") "2"), 183, 3000),
	   "and in a folder that is put into the one there");

	/* A file moved, and the move cut off: the item and the one that is there
	 * can be one file. The same job again, with Replace. */
	/* The same bytes, size and time under two numbers, as the card has them
	 * after a mount: a link is one number, which the engine knows */
	put(T("from/c.bin"), 184, 3000);
	put(T("to/c.bin"), 184, 3000);
	at_time(T("from/c.bin"), 1500000000);
	at_time(T("to/c.bin"), 1500000000);
	was = ino_of(T("to/c.bin"));
	r = job_1(FOP_COPY, T("from/c.bin"), T("to"), NULL, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && r.items_done == 1 && ino_of(T("to/c.bin")) == was && is(T("from/c.bin"), 184, 3000) && gone(T("to/" ASIDE("c.bin"))),
	   "copy over a file that can be the item itself, byte for byte: it is there already, and nothing is written over it");
	r = job_1(FOP_MOVE, T("from/c.bin"), T("to"), NULL, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && gone(T("from/c.bin")) && is(T("to/c.bin"), 184, 3000) && is(T("to/" ASIDE("c.bin")), 184, 3000),
	   "move over such a file: that name is put aside, and never written over");

	/* To another card: a copy, and then a removal */
	mkd(T("from/H"));
	put(T("from/H/d.bin"), 185, 3000);
	twin(T("from/H/d.bin"), T("from/H/" FOP_PART_PREFIX "333333"));
	r = job_1(FOP_MOVE, T("from/H"), T("to"), &far, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && r.skipped == 1 && is(T("to/H/d.bin"), 185, 3000) && entries_in(T("to/H")) == 1 && entries_in(T("from/H")) == 2 &&
	   is(T("from/H/" ASIDE("d.bin")), 185, 3000) && is(T("from/H/" ASIDE("d.bin") "2"), 185, 3000),
	   "move such a pair to another card: the file is copied and then put aside beside its second name, neither is removed, and the first is counted");
	/* In one card the folder goes with all in it, by one rename */
	r = job_1(FOP_MOVE, T("from/H"), T("to/G"), NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && !r.skipped && is(T("to/G/H/" ASIDE("d.bin")), 185, 3000) && gone(T("from/H")), "and in one card a rename takes it along");
	r = job_1(FOP_COPY, T("to/G/H"), T("from"), NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && r.skipped == 2 && entries_in(T("from/H")) == 0, "a copy of a folder leaves them out");
}

/* The rename of a job's that is refused, counted from 1; 0 refuses none */
static int refuse_at, refuse_seen;

static int refuse_one(void *ctx, const char *from, const char *to)
{
	(void)ctx;
	if (++refuse_seen == refuse_at) {
		errno = EIO;
		return -1;
	}
	return rename(from, to);
}

/* A file whose second name was put aside before: the two have one data, with
 * no leftover beside them any more to say so. To remove the file, or to write
 * over it, frees what the kept name points at. So it goes to a hidden name
 * itself, and only a file that shares nothing is removed. */
static void an_entry_with_a_kept_name(void)
{
	fop_hooks far = { .other_card = true }, refuse = { .rename = refuse_one };
	fop_result r;

	scene("kept-pair");
	mkd(T("in"));
	mkd(T("from"));
	mkd(T("to"));
	put(T("in/a.txt"), 210, 3000);
	twin(T("in/a.txt"), T("in/" ASIDE("a.txt")));
	r = job_1(FOP_DELETE, T("in/a.txt"), NULL, NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && gone(T("in/a.txt")) && is(T("in/" ASIDE("a.txt")), 210, 3000) && is(T("in/" ASIDE("a.txt") "2"), 210, 3000),
	   "delete a file whose second name was put aside before: it is put aside itself, and nothing of the two is freed");

	put(T("in/b.txt"), 211, 3000);
	twin(T("in/b.txt"), T("in/" ASIDE("b.txt")));
	put(T("from/b.txt"), 212, 900);
	r = job_1(FOP_COPY, T("from/b.txt"), T("in"), NULL, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && is(T("in/b.txt"), 212, 900) && is(T("in/" ASIDE("b.txt")), 211, 3000) && is(T("in/" ASIDE("b.txt") "2"), 211, 3000),
	   "a copy that replaces such a file: it is put aside and not written over");
	put(T("in/c.txt"), 213, 3000);
	twin(T("in/c.txt"), T("in/" ASIDE("c.txt")));
	put(T("from/c.txt"), 214, 900);
	r = job_1(FOP_MOVE, T("from/c.txt"), T("in"), NULL, FOP_CLASH_REPLACE);
	CK(r.state == FOP_DONE && gone(T("from/c.txt")) && is(T("in/c.txt"), 214, 900) && is(T("in/" ASIDE("c.txt")), 213, 3000) &&
	   is(T("in/" ASIDE("c.txt") "2"), 213, 3000), "and a move in one card that replaces it, by one rename");

	put(T("in/d.txt"), 215, 3000);
	twin(T("in/d.txt"), T("in/" ASIDE("d.txt")));
	r = job_1(FOP_MOVE, T("in/d.txt"), T("to"), &far, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("to/d.txt"), 215, 3000) && gone(T("in/d.txt")) && is(T("in/" ASIDE("d.txt")), 215, 3000) &&
	   is(T("in/" ASIDE("d.txt") "2"), 215, 3000), "such a file moved to another card: a copy there, and here it is put aside and not removed");
	mkd(T("in/D"));
	put(T("in/D/e.txt"), 216, 3000);
	twin(T("in/D/e.txt"), T("in/D/" ASIDE("e.txt")));
	r = job_1(FOP_MOVE, T("in/D"), T("to"), &far, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && r.skipped == 1 && is(T("to/D/e.txt"), 216, 3000) && entries_in(T("to/D")) == 1 && entries_in(T("in/D")) == 2 &&
	   is(T("in/D/" ASIDE("e.txt")), 216, 3000) && is(T("in/D/" ASIDE("e.txt") "2"), 216, 3000),
	   "and in a folder that is moved to another card: the folder stays with the two, and the one that was put aside is counted");

	/* The second name is not always the first one put aside */
	mkd(T("in/N"));
	put(T("in/N/f.txt"), 217, 3000);
	put(T("in/N/" ASIDE("f.txt")), 218, 700);
	twin(T("in/N/f.txt"), T("in/N/" ASIDE("f.txt") "2"));
	r = job_1(FOP_DELETE, T("in/N/f.txt"), NULL, NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && gone(T("in/N/f.txt")) && is(T("in/N/" ASIDE("f.txt")), 218, 700) && is(T("in/N/" ASIDE("f.txt") "2"), 217, 3000) &&
	   is(T("in/N/" ASIDE("f.txt") "3"), 217, 3000), "the second of two kept names is the one with its data: found too");

	/* What shares nothing is removed, as ever */
	put(T("in/N/g.txt"), 219, 3000);
	put(T("in/N/" ASIDE("g.txt")), 220, 700);
	put(T("in/N/h.txt"), 221, 3000);
	put(T("in/N/" ASIDE("h.txt")), 222, 3000);
	at_time(T("in/N/h.txt"), 1500000000);
	at_time(T("in/N/" ASIDE("h.txt")), 1400000000);
	put(T("in/N/i.txt"), 0, 0);
	put(T("in/N/" ASIDE("i.txt")), 0, 0);
	job_1(FOP_DELETE, T("in/N/g.txt"), NULL, NULL, FOP_CLASH_ASK);
	job_1(FOP_DELETE, T("in/N/h.txt"), NULL, NULL, FOP_CLASH_ASK);
	job_1(FOP_DELETE, T("in/N/i.txt"), NULL, NULL, FOP_CLASH_ASK);
	CK(gone(T("in/N/g.txt")) && gone(T("in/N/h.txt")) && gone(T("in/N/i.txt")) && entries_in(T("in/N")) == 6,
	   "a kept name of another size or another time, and an empty file: the file shares nothing with it and is removed");

	/* A replace that the card refuses, once the file has stepped aside: it
	 * has its name again, and nothing else changed */
	mkd(T("in/R"));
	put(T("in/R/j.txt"), 223, 3000);
	twin(T("in/R/j.txt"), T("in/R/" ASIDE("j.txt")));
	put(T("from/j.txt"), 224, 900);
	refuse_seen = 0;
	refuse_at = 2;
	r = job_1(FOP_MOVE, T("from/j.txt"), T("in/R"), &refuse, FOP_CLASH_REPLACE);
	CK(r.state == FOP_FAILED && refuse_seen >= 2 && is(T("in/R/j.txt"), 223, 3000) && is(T("in/R/" ASIDE("j.txt")), 223, 3000) &&
	   entries_in(T("in/R")) == 2 && is(T("from/j.txt"), 224, 900), "a replace that is refused after the file stepped aside: the file has its name again");
	refuse_seen = 0;
	refuse_at = 1;
	r = job_1(FOP_DELETE, T("in/R/j.txt"), NULL, &refuse, FOP_CLASH_ASK);
	CK(r.state == FOP_FAILED && is(T("in/R/j.txt"), 223, 3000) && entries_in(T("in/R")) == 2,
	   "and a delete whose rename is refused: the file is still there, and is not removed instead");
	refuse_at = 0;

	/* A folder that one rename took is under two names as a whole: its own
	 * entries are one, and to remove the folder frees them */
	mkd(T("in/F"));
	put(T("in/F/k.txt"), 225, 3000);
	mkd(T("in/" ASIDE("F")));
	twin(T("in/F/k.txt"), T("in/" ASIDE("F") "/k.txt"));
	r = job_1(FOP_DELETE, T("in/F"), NULL, NULL, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && gone(T("in/F")) && is(T("in/" ASIDE("F") "/k.txt"), 225, 3000) && is(T("in/" ASIDE("F") "2/k.txt"), 225, 3000),
	   "delete a folder whose second name was put aside before: it is put aside whole, with nothing in it touched");
	mkd(T("in/P"));
	put(T("in/P/l.txt"), 226, 3000);
	mkd(T("in/" ASIDE("P")));
	twin(T("in/P/l.txt"), T("in/" ASIDE("P") "/l.txt"));
	r = job_1(FOP_MOVE, T("in/P"), T("to"), &far, FOP_CLASH_ASK);
	CK(r.state == FOP_DONE && is(T("to/P/l.txt"), 226, 3000) && gone(T("in/P")) && is(T("in/" ASIDE("P") "/l.txt"), 226, 3000) &&
	   !gone(T("in/" ASIDE("P") "2")), "and moved to another card: the folder itself is put aside there, and not removed");

	/* No kept name is given another by hand */
	CK(fop_rename(T("in"), ASIDE("a.txt"), "a.txt", NULL) == FOP_E_NAME && gone(T("in/a.txt")) && is(T("in/" ASIDE("a.txt")), 210, 3000),
	   "a kept name is not renamed by hand");
}

/* ---- Names in every language ZyperOS speaks ---- */

/* The bytes of each name are compared with what the folder reads back
 * (readdir), exactly: the engine passes a name on as it got it, and the
 * disks this runs on (APFS on a Mac, ext4 on Linux) keep the bytes they
 * are given, so nothing here is compared by its normal form. */
static void names_in_every_language(void)
{
	static const char *const names[] = {
		"Save Game (final).sav",                               /* English */
		"\xe6\xb8\xb8\xe6\x88\x8f\xe5\xad\x98\xe6\xa1\xa3 \xe7\xae\x80\xe4\xbd\x93\xe4\xb8\xad\xe6\x96\x87.sav", /* 简体中文 */
		"Partida guardada se\xc3\xb1or \xc2\xa1Ol\xc3\xa9!.sav",    /* Español */
		"Grava\xc3\xa7\xc3\xa3o cora\xc3\xa7\xc3\xa3o p\xc3\xa3o.sav", /* Português */
		"\xc3\x89l\xc3\xa8ve \xc3\xa0 l'\xc5\x93uvre No\xc3\xabl.sav",    /* Français */
		"Gr\xc3\xb6\xc3\x9f" "e Stra\xc3\x9f" "e \xc3\x84pfel \xc3\x9c" "bung.sav", /* Deutsch */
		"\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x81\xae\xe3\x82\xbb\xe3\x83\xbc\xe3\x83\x96 \xe3\x82\xb2\xe3\x83\xbc\xe3\x83\xa0.sav", /* 日本語 */
		"Citt\xc3\xa0 perch\xc3\xa9 pi\xc3\xb9 cos\xc3\xac.sav",      /* Italiano */
		/* Tiếng Việt, marks stacked on one letter, each letter one code: Ấ Ể Ỗ ữ ượ */
		"Ti\xe1\xba\xbfng Vi\xe1\xbb\x87t \xe1\xba\xa4 \xe1\xbb\x82 \xe1\xbb\x96 \xe1\xbb\xaf \xc6\xb0\xe1\xbb\xa3.sav",
		/* The same kind of letter as a plain one and its marks after it: e, circumflex, dot below */
		"Ve\xcc\x82\xcc\xa3t roi\xcc\x80.sav",
		"\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4 \xec\xa0\x80\xec\x9e\xa5 \xed\x8c\x8c\xec\x9d\xbc.sav", /* 한국어 */
		/* A game pad, and a family of three joined into one sign */
		"\xf0\x9f\x8e\xae game \xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa7.sav",
		NULL, NULL,                                            /* two of 250 bytes, made below */
	};
	enum { COUNT = sizeof names / sizeof *names };
	fop_hooks far = { .other_card = true };
	char longest[256], widest[256], other[300], kept[300];
	int copied = 0, moved = 0, sent = 0, renamed = 0, beside = 0, folders = 0;
	size_t len;

	scene("languages");
	mkd(T("from"));
	mkd(T("copy"));
	mkd(T("near"));
	mkd(T("far"));
	mkd(T("folders"));
	/* 250 bytes as 82 signs of three bytes, and as 246 letters: a disk
	 * counts a name's room in bytes (ext4) or in signs (APFS), and the
	 * second is near the end of both */
	for (len = 0; len < 246; len += 3) memcpy(longest + len, "\xe3\x81\x82", 3);
	memcpy(longest + len, ".sav", 5);
	memset(widest, 'W', 246);
	memcpy(widest + 246, ".sav", 5);

	for (int i = 0; i < COUNT; i++) {
		const char *name = names[i] ? names[i] : i == COUNT - 1 ? widest : longest;
		unsigned seed = 200 + (unsigned)i;
		const char *dot = strrchr(name, '.');
		fop_result r;

		put(T("from/%s", name), seed, 3000);
		r = job_1(FOP_COPY, T("from/%s", name), T("copy"), NULL, FOP_CLASH_ASK);
		copied += r.state == FOP_DONE && has_name(T("copy"), name) && is(T("copy/%s", name), seed, 3000);
		/* Beside the first: the number before the ending, the rest of the name as it was */
		fmt(kept, sizeof kept, "%.*s 2%s", (int)(dot - name), name, dot);
		r = job_1(FOP_COPY, T("from/%s", name), T("copy"), NULL, FOP_CLASH_KEEP_BOTH);
		beside += r.state == FOP_DONE && has_name(T("copy"), kept) && is(T("copy/%s", kept), seed, 3000);
		r = job_1(FOP_MOVE, T("from/%s", name), T("near"), NULL, FOP_CLASH_ASK);
		moved += r.state == FOP_DONE && has_name(T("near"), name) && is(T("near/%s", name), seed, 3000);
		r = job_1(FOP_MOVE, T("near/%s", name), T("far"), &far, FOP_CLASH_ASK);
		sent += r.state == FOP_DONE && has_name(T("far"), name) && is(T("far/%s", name), seed, 3000) &&
		        !has_name(T("near"), name);
		/* To another of the names, and back to its own */
		fmt(other, sizeof other, "x %s", name);
		renamed += fop_rename(T("far"), name, other, NULL) == FOP_OK && has_name(T("far"), other) &&
		           !has_name(T("far"), name) && fop_rename(T("far"), other, name, NULL) == FOP_OK &&
		           has_name(T("far"), name) && is(T("far/%s", name), seed, 3000);
		/* A folder of that name, with a file of that name in it */
		folders += fop_new_folder(T("from"), name) == FOP_OK && has_name(T("from"), name);
		put(T("from/%s/%s", name, name), seed, 10);
		r = job_1(FOP_COPY, T("from/%s", name), T("folders"), &far, FOP_CLASH_ASK);
		folders += r.state == FOP_DONE && has_name(T("folders"), name) && has_name(T("folders/%s", name), name) &&
		           is(T("folders/%s/%s", name, name), seed, 10);
	}
	CK(strlen(longest) == 250 && strlen(widest) == 250, "names: the two longest here have 250 bytes");
	CK(copied == COUNT, "names in every language, an emoji and 250 bytes: copied, each reads back byte for byte");
	CK(beside == COUNT, "names in every language: kept beside, the number goes before the ending and the rest is as it was");
	CK(moved == COUNT, "names in every language: moved in one card, each reads back byte for byte");
	CK(sent == COUNT, "names in every language: moved to another card, each reads back byte for byte");
	CK(renamed == COUNT, "names in every language: renamed to another and back, each reads back byte for byte");
	CK(folders == 2 * COUNT, "names in every language: a folder of each name made and copied, with a file of that name in it");
	CK(parts_under(T("")) == 0, "names in every language: no part left");
}

/* ---- Random jobs ---- */

static unsigned long long dice_state;

static unsigned dice(unsigned sides)
{
	dice_state ^= dice_state << 13;
	dice_state ^= dice_state >> 7;
	dice_state ^= dice_state << 17;
	return (unsigned)((dice_state >> 16) % sides);
}

/* A file a round made, on the side things are taken from or the side
 * they go to */
struct made {
	char     path[PATH_MAX];
	unsigned seed;
	size_t   size;
	bool     dest;
};

static struct made made[256];
static int made_n;
static unsigned made_seed;
static long long made_bytes;   /* of the side things are taken from */

/* A small tree: files, folders two deep at most, and on the side things
 * are taken from a link now and then. The few names are the same on both
 * sides, so names meet. */
static void grow(const char *dir, int depth, bool dest)
{
	static const char *const pool[] = { "a.txt", "b", "c.bin", "d d.dat", "caf\xc3\xa9.sav", "f.tar.gz" };
	int n = (int)dice(4) + (depth == 0);
	char path[PATH_MAX];
	struct stat st;

	for (int i = 0; i < n && made_n < 250; i++) {
		unsigned kind = dice(10);

		fmt(path, sizeof path, "%s/%s", dir, pool[dice(6)]);
		if (!lstat(path, &st)) continue;
		if (kind < 6) {
			struct made *m = &made[made_n++];
			unsigned how = dice(10);

			/* Empty now and then on the side taken from; over one piece
			 * of the engine now and then */
			m->size = how == 0 && !dest ? 0 : how < 7 ? 1 + dice(3000) : how < 9 ? 1 + dice(40000) : 250000 + dice(40000);
			m->seed = ++made_seed;
			m->dest = dest;
			fmt(m->path, sizeof m->path, "%s", path);
			put(path, m->seed, m->size);
			if (!dest) made_bytes += (long long)m->size;
		} else if (kind < 9 && depth < 2) {
			mkd(path);
			grow(path, depth + 1, dest);
		} else if (!dest) {
			if (symlink("a.txt", path)) die("link", path);
		}
	}
}

/* The files under a folder, at any depth */
struct found {
	char (*path)[PATH_MAX];
	int    n, room;
};

static void find_files(const char *dir, struct found *f)
{
	char path[PATH_MAX];
	struct dirent *e;
	struct stat st;
	DIR *d = opendir(dir);

	if (!d) die("opendir", dir);
	while ((e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		fmt(path, sizeof path, "%s/%s", dir, e->d_name);
		if (lstat(path, &st)) die("lstat", path);
		if (S_ISDIR(st.st_mode)) {
			find_files(path, f);
		} else if (S_ISREG(st.st_mode)) {
			if (f->n == f->room) {
				f->room = f->room ? f->room * 2 : 64;
				f->path = realloc(f->path, (size_t)f->room * sizeof *f->path);
				if (!f->path) die("memory", path);
			}
			fmt(f->path[f->n++], PATH_MAX, "%s", path);
		}
	}
	closedir(d);
}

/* Whether the file at `path` is, whole, one of the files the round made
 * on the given side (or on either: side < 0) */
static bool is_one_made(const char *path, int side)
{
	for (int i = 0; i < made_n; i++)
		if ((side < 0 || made[i].dest == (side == 1)) && is(path, made[i].seed, made[i].size)) return true;
	return false;
}

static bool is_among(const struct found *f, const struct made *m)
{
	for (int i = 0; i < f->n; i++)
		if (is(f->path[i], m->seed, m->size)) return true;
	return false;
}

/* One random job on one random tree with one random fault, and what must
 * hold after it. NULL, or what did not. */
static const char *random_round(int round, int *met)
{
	static char why[PATH_MAX + 200];
	char src[PATH_MAX], dst[PATH_MAX], two[PATH_MAX], **names = NULL;
	struct found in_src = { 0 }, in_dst = { 0 };
	const char *paths[16], *wrong = NULL;
	fop_kind kind = dice(2) ? FOP_COPY : FOP_MOVE;
	fop_clash way = dice(2) ? FOP_CLASH_KEEP_BOTH : FOP_CLASH_REPLACE;
	unsigned fault = dice(4);
	bool beside;
	struct dirent *e;
	struct card c;
	fop_hooks hooks;
	fop_result r;
	fop_err err;
	int n = 0;
	DIR *d;

	fmt(src, sizeof src, "%s/r%d-from", scene_dir, round);
	fmt(dst, sizeof dst, "%s/r%d-to", scene_dir, round);
	fmt(two, sizeof two, "%s/r%d-from/two", scene_dir, round);
	mkd(src);
	mkd(dst);
	made_n = 0;
	made_bytes = 0;
	grow(src, 0, false);
	grow(dst, 0, true);
	/* A copy into the folder the items are in, one round in eight */
	beside = kind == FOP_COPY && !dice(8);
	/* Items from a second folder too, one round in three: two of one name
	 * meet where they go */
	if (!beside && !dice(3)) {
		mkd(two);
		grow(two, 1, false);
	}

	/* The items: what the folders have, in the order they give them */
	names = calloc(16, sizeof *names);
	for (int pass = 0; pass < 2; pass++) {
		const char *dir = pass ? two : src;

		if (!(d = opendir(dir))) continue;
		while ((e = readdir(d)) && n < 8 * (pass + 1)) {
			if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (!pass && !strcmp(e->d_name, "two"))) continue;
			if (asprintf(&names[n], "%s/%s", dir, e->d_name) < 0) die("memory", dir);
			paths[n] = names[n];
			n++;
		}
		closedir(d);
	}

	card_init(&c, &hooks);
	hooks.other_card = dice(2);
	if (!dice(8)) hooks.rename = card_rename;
	c.piece = (size_t[]){ 0, 900, 7000, 100000 }[dice(4)];
	if (fault == 1 || fault == 2) {
		c.fail_at = dice((unsigned)made_bytes + 1);
		c.fail_sys = fault == 1 ? ENOSPC : EIO;
	} else if (fault == 3 && dice(2)) {
		c.stop_at = dice((unsigned)made_bytes + 1);
	} else if (fault == 3) {
		c.stop_tick = 1 + (int)dice(8);
	}

	if (n) {
		c.job = fop_plan(kind, paths, n, beside ? src : dst, &hooks, &err);
		if (!c.job) {
			fmt(why, sizeof why, "not planned: error %d", (int)err);
			wrong = why;
			goto end;
		}
		fop_set_clash(c.job, way);
		r = fop_run(c.job);
		fop_free(c.job);
	} else {
		memset(&r, 0, sizeof r);
		r.state = FOP_DONE;
	}
	find_files(src, &in_src);
	find_files(dst, &in_dst);
	met[c.failed ? (int)fault : c.stopped ? 3 : 0]++;

	/* How it says it ended */
	if (c.failed && (r.state != FOP_FAILED || r.err != (fault == 1 ? FOP_E_ROOM : FOP_E_IO) || r.sys != c.fail_sys))
		wrong = "a write failed and the result does not say so";
	else if (!c.failed && !c.stopped && r.state != FOP_DONE)
		wrong = "nothing was put in its way and it is not done";
	else if (!c.failed && r.state != FOP_DONE && r.state != FOP_STOPPED)
		wrong = "it was stopped and says neither stopped nor done";
	else if (parts_under(src) || parts_under(dst))
		wrong = "a part is left";

	/* Nothing lost: each file that was given is whole where it was, or
	 * where things went */
	for (int i = 0; i < made_n && !wrong; i++) {
		const struct made *m = &made[i];
		bool here = is(m->path, m->seed, m->size);

		if (m->dest) {
			/* One that was there: as it was, or, where replace was
			 * said, a whole file that was given is in its place */
			if (!here && !(way == FOP_CLASH_REPLACE && !beside && is_one_made(m->path, 0))) {
				fmt(why, sizeof why, "a file that was there is neither as it was nor replaced: %s", m->path);
				wrong = why;
			}
			continue;
		}
		if (!here && (kind == FOP_COPY || !is_among(&in_dst, m))) {
			fmt(why, sizeof why, "a file that was given is whole nowhere: %s", m->path);
			wrong = why;
		} else if (r.state == FOP_DONE && kind == FOP_COPY && !is_among(beside ? &in_src : &in_dst, m)) {
			fmt(why, sizeof why, "done, and a copy is missing: %s", m->path);
			wrong = why;
		} else if (r.state == FOP_DONE && kind == FOP_MOVE && here) {
			fmt(why, sizeof why, "done, and a file is still where it was: %s", m->path);
			wrong = why;
		} else if (kind == FOP_MOVE && m->size && here && is_among(&in_dst, m)) {
			fmt(why, sizeof why, "a moved file is in both places: %s", m->path);
			wrong = why;
		}
	}
	/* And never a piece of a file under a name: every file on either side
	 * is one of the files that were made, whole */
	for (int i = 0; i < in_src.n && !wrong; i++)
		if (!is_one_made(in_src.path[i], 0)) {
			fmt(why, sizeof why, "a file where things were is no whole file: %s", in_src.path[i]);
			wrong = why;
		}
	for (int i = 0; i < in_dst.n && !wrong; i++)
		if (!is_one_made(in_dst.path[i], -1)) {
			fmt(why, sizeof why, "a file where things went is no whole file: %s", in_dst.path[i]);
			wrong = why;
		}

end:
	if (wrong)
		printf("     round %d: %s %s%s%s, %s, fault %u at byte %lld or tick %d, pieces of %zu: %s\n", round,
		       kind == FOP_COPY ? "copy" : "move", beside ? "beside " : "", hooks.other_card ? "to another card" : "in one card",
		       hooks.rename ? " (rename says two places)" : "", way == FOP_CLASH_REPLACE ? "replace" : "keep both", fault,
		       c.fail_at >= 0 ? c.fail_at : c.stop_at, c.stop_tick, c.piece, wrong);
	for (int i = 0; i < n; i++) free(names[i]);
	free(names);
	free(in_src.path);
	free(in_dst.path);
	if (!wrong) {
		clear(src);
		clear(dst);
	}
	return wrong;
}

static void random_jobs(void)
{
	enum { ROUNDS = 300 };
	int met[4] = { 0 }, round;
	const char *wrong = NULL;
	char what[200];

	scene("random");
	dice_state = 0x5eed2026122201ULL;
	for (round = 0; round < ROUNDS && !wrong; round++) wrong = random_round(round, met);
	fmt(what, sizeof what, "%d random jobs on random trees, with a full card, a pulled card or a stop at a random byte: "
	         "every file whole where it was or where it went, no part left", ROUNDS);
	CK(!wrong, what);
	/* Which round meets what follows the order a folder gives its entries
	 * in, the one thing here that is the disk's own: far under what a Mac
	 * and Linux each meet */
	CK(met[0] >= 20 && met[1] >= 20 && met[2] >= 20 && met[3] >= 20,
	   "the random jobs: each of the four ways to end was met many times");
}

int main(void)
{
	const char *tmp = getenv("TMPDIR");
	char tmpl[PATH_MAX];

	setvbuf(stdout, NULL, _IOLBF, 0);
	/* A check that waits for ever says nothing: this one ends */
	alarm(120);
	/* The scratch folder's real path: the engine tells places by theirs */
	fmt(tmpl, sizeof tmpl, "%s/files-check-XXXXXX", tmp && *tmp ? tmp : "/tmp");
	if (!mkdtemp(tmpl) || !realpath(tmpl, root)) die("mkdtemp", tmpl);
	/* The bits a copy has are the ones asked for as it is made, so whoever
	 * runs this decides them with a mask: none here, and the checks that
	 * look at bits see the original's */
	umask(0);

	copy_one_file();
	copy_a_tree();
	copy_many();
	copy_leaves_links();
	copy_a_closed_folder();
	copy_asks_for_bits_once();

	clash_asks_first();
	clash_keeps_both();
	clash_replaces_a_file();
	clash_replace_merges_folders();
	clash_replace_other_kind();
	clash_replace_once_a_name();
	clash_replace_not_the_source();
	clash_other_capitals();
	copy_beside_itself();

	move_in_one_card();
	move_to_another_card();
	move_far_leaves_links();
	plan_refuses();
	move_with_names_there();
	move_where_rename_cannot();
	a_rename_is_confirmed();
	a_name_made_meanwhile();
	a_kept_place();

	room_before_the_start();
	room_where_rename_cannot();
	full_in_the_middle();
	pulled_in_a_move();
	fails_over_a_file_there();
	card_takes_no_byte();
	card_drops_bytes();
	file_changes_under_the_copy();
	no_job();

	stop_in_a_copy();
	stop_in_a_move();
	stop_in_one_card();
	stop_in_a_merge();
	a_move_says_what_moved();
	stop_before_the_start();
	stop_from_another_thread();

	delete_a_tree();
	stop_in_a_delete();

	names_a_card_holds();
	rename_an_entry();
	rename_capitals_as_linux();
	a_new_name_is_confirmed();
	make_a_folder();
	a_name_that_is_free();
	sweep_the_parts();
	sweep_puts_a_twin_aside();
	delete_puts_a_twin_aside();
	replace_and_move_put_a_twin_aside();
	an_entry_with_a_kept_name();

	names_in_every_language();
	random_jobs();

	clear(root);
	if (fails) {
		printf("check-files: %d failed\n", fails);
		return 1;
	}
	printf("check-files: passed\n");
	return 0;
}

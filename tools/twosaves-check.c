/* SPDX-License-Identifier: GPL-3.0-only */
/* A pick on Two Saves, the program ended at every step of it (src/syncconfl.c,
 * src/syncolder.c). A step is a call that changes a name on the card or waits
 * for it (tools/twosaves-steps.h), and it can end in more than one way:
 *
 *   a wait for a file   all of its bytes there, half of them, all of its
 *                       length with zeros in the second half, or none
 *   a rename            not made, or made; and as exFAT and FAT32 can leave
 *                       it, as they write a new entry and take the old one
 *                       away in no order: neither name, or both on one data.
 *                       To a shorter name in the folder it is in, exFAT
 *                       writes over the entry: then the name it replaces can
 *                       be away, and nothing else
 *   a removal           not made, or made
 *
 * After each: the game has a whole save, one of the two; both are whole
 * somewhere; no older copy that is listed is a part of one; no two names are
 * one data. Then the same pick again ends it, with nothing left over.
 *
 * And with the program going on: no removal and no rename gives back the place
 * of a file that another name has too, a save that Sync or a game writes
 * meanwhile is never lost, and a card that refuses one call loses nothing. */
#include <dirent.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>

#undef fsync
#undef rename
#undef renameat
#undef unlink
#undef unlinkat
#undef read
#undef write
#include "../src/syncconfl.h"
#include "../src/syncolder.h"
#include "../src/safemove.h"

#define ENDED 7       /* ended at the step asked for */
#define NO_SUCH 8     /* that step has no such end */
#define ENDS 4

static int bad, seen;
#define CHECK(c, ...) do { seen++; if (!(c)) { bad++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); putchar('\n'); } } while (0)

/* ---- the steps ------------------------------------------------------------ */

static int g_at = -1, g_how, g_step;   /* which step ends it, and how */

static bool here(void) { return g_step++ == g_at; }

/* The place of a file given back while another name has it: a link here still
 * has the bytes, on FAT32 and exFAT they are anybody's, and the second removal
 * makes a FAT32 card read-only */
static int g_freed;
static void freed(int dir, const char *name)
{
	struct stat st;

	if (!fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode) && st.st_nlink > 1) g_freed++;
}

/* What happens at the nth wait for the card from now, once */
static int g_mid_at;
static void (*g_mid)(void);
static void meanwhile(void)
{
	if (g_mid && !--g_mid_at) g_mid();
}

/* What the card refuses: the writes past so many (-1: none), the next removal,
 * the next piece of a file read */
static int g_writes = -1;
static bool g_no_removal, g_no_read;
/* and a file with a place that can never be read */
static ino_t g_bad;

ssize_t step_write(int fd, const void *b, size_t n)
{
	if (!g_writes) {
		errno = ENOSPC;
		return -1;
	}
	if (g_writes > 0) g_writes--;
	return write(fd, b, n);
}

ssize_t step_read(int fd, void *b, size_t n)
{
	/* a note is read in one smaller piece */
	if (g_no_read && n >= 16384) {
		g_no_read = false;
		errno = EIO;
		return -1;
	}
	if (g_bad) {
		struct stat st;

		if (!fstat(fd, &st) && st.st_ino == g_bad) {
			errno = EIO;
			return -1;
		}
	}
	return read(fd, b, n);
}

int step_fsync(int fd)
{
	struct stat st;

	meanwhile();
	if (!here()) return fsync(fd);
	if (fstat(fd, &st)) _exit(3);
	if (!g_how) _exit(ENDED);
	if (!S_ISREG(st.st_mode) || (fcntl(fd, F_GETFL) & O_ACCMODE) == O_RDONLY || !st.st_size) _exit(NO_SUCH);
	if (ftruncate(fd, g_how == 3 ? 0 : st.st_size / 2)) _exit(3);
	if (g_how == 2 && ftruncate(fd, st.st_size)) _exit(3);
	_exit(ENDED);
}

static int name_step(int from_dir, const char *from, int to_dir, const char *to, bool fresh)
{
	struct stat a, b, t;
	bool in_place, there;

	if (g_at < 0 && !fresh) freed(to_dir, to);
	if (!here()) return fresh ? safemove_no_replace(from_dir, from, to_dir, to) : renameat(from_dir, from, to_dir, to);
	if (!g_how) _exit(ENDED);
	there = !fstatat(to_dir, to, &t, AT_SYMLINK_NOFOLLOW);
	if ((there && fresh) || fstatat(from_dir, from, &a, AT_SYMLINK_NOFOLLOW)) _exit(NO_SUCH);
	if (g_how == 1) _exit(renameat(from_dir, from, to_dir, to) ? 3 : ENDED);
	if (fstat(from_dir, &a) || fstat(to_dir, &b)) _exit(3);
	in_place = a.st_ino == b.st_ino && strlen(to) <= strlen(from);
	if (in_place) {
		if (g_how != 2 || !there) _exit(NO_SUCH);
		_exit(unlinkat(to_dir, to, 0) ? 3 : ENDED);
	}
	if (g_how == 2) _exit(unlinkat(from_dir, from, 0) ? 3 : ENDED);
	if (there && unlinkat(to_dir, to, 0)) _exit(3);
	_exit(linkat(from_dir, from, to_dir, to, 0) ? 3 : ENDED);
}

int step_renameat(int fd, const char *from, int td, const char *to) { return name_step(fd, from, td, to, false); }
int step_rename_new(int fd, const char *from, int td, const char *to) { return name_step(fd, from, td, to, true); }

int step_rename(const char *from, const char *to)
{
	const char *lf, *lt;
	int fd = safemove_folder(from, &lf), td = safemove_folder(to, &lt), r = -1;

	if (fd >= 0 && td >= 0) r = name_step(fd, lf, td, lt, false);
	safemove_close(fd);
	safemove_close(td);
	return r;
}

int step_unlinkat(int dir, const char *name, int flags)
{
	if (g_no_removal) {
		g_no_removal = false;
		errno = EIO;
		return -1;
	}
	if (g_at < 0) freed(dir, name);
	if (!here()) return unlinkat(dir, name, flags);
	if (g_how > 1) _exit(NO_SUCH);
	if (g_how && unlinkat(dir, name, flags)) _exit(NO_SUCH);
	_exit(ENDED);
}
int step_unlink(const char *path) { return step_unlinkat(AT_FDCWD, path, 0); }

/* ---- the card ------------------------------------------------------------- */

#define F "Moss Knight.srm"
#define C1 "Moss Knight.sync-conflict-20261211-143012-PX27F2A.srm"

static char top[200], dir[300], vdir[400];
static int ndir;
static time_t born;

/* A save is one letter, as often as its letter says */
static size_t len_of(char c) { return 5000 + (size_t)(c - 'a') * 100; }

static void put(const char *d, const char *name, char c, time_t t)
{
	static char b[8192];
	struct timeval tv[2] = { { t, 0 }, { t, 0 } };
	char p[1200];
	FILE *f;

	memset(b, c, sizeof b);
	snprintf(p, sizeof p, "%s/%s", d, name);
	if (!(f = fopen(p, "w")) || fwrite(b, 1, len_of(c), f) != len_of(c) || fclose(f)) { perror(p); exit(2); }
	utimes(p, tv);
}

/* Which save a file is, whole: its letter; '?' it is none, 0 there is no file */
static char which(const char *d, const char *name)
{
	static char b[8192];
	char p[1200], c;
	size_t n, i;
	FILE *f;

	snprintf(p, sizeof p, "%s/%s", d, name);
	if (!(f = fopen(p, "r"))) return 0;
	n = fread(b, 1, sizeof b, f);
	fclose(f);
	c = n ? b[0] : '?';
	if (c < 'a' || c > 'z' || n != len_of(c)) return '?';
	for (i = 1; i < n; i++) if (b[i] != c) return '?';
	return c;
}

static void older_one(char c, long ago)
{
	char name[SYNCCONFL_NAME];

	syncolder_name(F, born - ago, name, sizeof name);
	put(vdir, name, c, 1000);
}

static void fresh(void)
{
	snprintf(dir, sizeof dir, "%s/%d", top, ndir++);
	snprintf(vdir, sizeof vdir, "%s/.stversions", dir);
	if (mkdir(dir, 0755) || mkdir(vdir, 0755)) { perror(dir); exit(2); }
	born = time(NULL);
}

/* How many of the older copies the list shows are `c` */
static int listed(char c)
{
	syncconfl_file v[SYNCCONFL_MAX];
	int n = syncconfl_versions(dir, F, v, SYNCCONFL_MAX), i, k = 0;

	for (i = 0; i < n; i++) k += which(vdir, v[i].name) == c;
	return k;
}

/* The kept names a file has, in both folders (src/leftover.h) */
static nlink_t kept_names(ino_t ino)
{
	const char *const D[] = { dir, vdir };
	struct dirent *e;
	struct stat st;
	nlink_t n = 0;
	int i;

	for (i = 0; i < 2; i++) {
		DIR *d = opendir(D[i]);

		while (d && (e = readdir(d)))
			if (strstr(e->d_name, ".zyperos-kept") && !fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) && st.st_ino == ino) n++;
		if (d) closedir(d);
	}
	return n;
}

/* Names that share one data with another, in both folders. A kept one is never
 * removed, so it may, and an older copy with a kept one: the game's own save
 * may not */
static int shared(void)
{
	const char *const D[] = { dir, vdir };
	struct dirent *e;
	struct stat st;
	int i, n = 0;

	for (i = 0; i < 2; i++) {
		DIR *d = opendir(D[i]);

		while (d && (e = readdir(d)))
			if (!fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode) && st.st_nlink > 1 &&
			    !strstr(e->d_name, ".zyperos-kept") && (!i || st.st_nlink > 1 + kept_names(st.st_ino))) n++;
		if (d) closedir(d);
	}
	return n;
}

/* Files that are no whole save, in both folders: a part, a note. One the
 * launcher keeps under a kept name is not (src/leftover.h) */
static int left_over(void)
{
	const char *const D[] = { dir, vdir };
	struct dirent *e;
	int i, n = 0;

	for (i = 0; i < 2; i++) {
		DIR *d = opendir(D[i]);

		while (d && (e = readdir(d)))
			if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && strcmp(e->d_name, ".stversions") &&
			    !strstr(e->d_name, ".zyperos-kept") && which(D[i], e->d_name) == '?')
				n++;
		if (d) closedir(d);
	}
	return n + (which(dir, F ".tmp") != 0);
}

static bool whole_somewhere(char c) { return which(dir, F) == c || which(dir, C1) == c || listed(c) > 0; }

/* The game's next start, before anything else asks: a save written whole that
 * has not got its name yet gets it (diatom/src/save.c). True: it was so */
static bool writer(void)
{
	char a[700], b[700];

	if (which(dir, F) || !which(dir, F ".tmp")) return false;
	snprintf(a, sizeof a, "%s/%s.tmp", dir, F);
	snprintf(b, sizeof b, "%s/%s", dir, F);
	return !rename(a, b);
}

/* ---- the picks ------------------------------------------------------------ */

/* Each: 'a' the save in use, 'b' the other one, 'c' an older copy from before */
static void two(void)
{
	fresh();
	put(dir, F, 'a', 2000);
	put(dir, C1, 'b', 1900);
	older_one('c', 600);
}
static bool theirs(void) { return which(dir, C1) ? syncconfl_resolve(dir, F, C1) : which(dir, F) == 'b'; }
static bool mine(void) { return which(dir, C1) ? syncconfl_resolve(dir, F, F) : true; }

static void one(void)
{
	fresh();
	put(dir, F, 'a', 2000);
	older_one('b', 600);
}
static bool back(void)
{
	syncconfl_file v[SYNCCONFL_MAX];
	int n = syncconfl_versions(dir, F, v, SYNCCONFL_MAX), i;

	if (which(dir, F) == 'b') return true;
	for (i = 0; i < n && which(vdir, v[i].name) != 'b'; i++) { }
	return i < n && syncconfl_put_back(dir, F, v[i].name);
}

/* No save under the game's name, and a conflict copy: that one is the game's */
static void alone(void)
{
	fresh();
	put(dir, C1, 'b', 1900);
	older_one('c', 600);
}

/* No save at all, and an older copy of it */
static void none_left(void)
{
	fresh();
	older_one('b', 600);
}

static const struct { const char *what; void (*make)(void); bool (*pick)(void); char gets, other; } PICK[] = {
	{ "the other one picked", two, theirs, 'b', 'a' },
	{ "this one kept", two, mine, 'a', 'b' },
	{ "an older copy put back", one, back, 'b', 'a' },
	{ "the only one there is", alone, theirs, 'b', 0 },
	{ "an older copy put back, no save there", none_left, back, 'b', 0 },
};
#define PICKS (int)(sizeof PICK / sizeof *PICK)

/* The pick in a program of its own, ended at step `at` in the way `how` */
static int run(int p, int at, int how)
{
	int st;
	pid_t pid;

	fflush(stdout);
	if (!(pid = fork())) {
		g_at = at;
		g_how = how;
		g_step = 0;
		_exit(PICK[p].pick() ? 0 : 1);
	}
	if (pid < 0 || waitpid(pid, &st, 0) != pid || !WIFEXITED(st)) return 3;
	return WEXITSTATUS(st);
}

static void ended(int p, const char *when)
{
	CHECK(which(dir, F) == PICK[p].gets && !which(dir, C1), "%s: the game has it, and no copy beside", when);
	CHECK(!PICK[p].other || listed(PICK[p].other) >= 1, "%s: the other one is in the older copies", when);
	CHECK((PICK[p].make != two && PICK[p].make != alone) || listed('c') == 1, "%s: and the one from before", when);
	CHECK(!left_over() && !shared(), "%s: left over %d, two names on one data %d", when, left_over(), shared());
}

static void every_step(int p)
{
	char when[200];
	int at, how, r = ENDED, n = 0;

	for (at = 0; at < 300 && r; at++)
		for (how = 0; how < ENDS; how++) {
			char live;

			PICK[p].make();
			r = run(p, at, how);
			snprintf(when, sizeof when, "%s, ended at step %d, way %d", PICK[p].what, at, how);
			if (!r) {
				CHECK(!how, "%s: not the same steps each time", when);
				ended(p, PICK[p].what);
				break;
			}
			if (r == NO_SUCH) continue;
			CHECK(r == ENDED, "%s: %d", when, r);
			n++;
			writer();
			live = which(dir, F);
			/* With no other one the next start, or the player, takes the
			 * copy again; and no part is there as the save */
			CHECK(live == 'a' || live == 'b' || (!live && !PICK[p].other && whole_somewhere('b')),
			      "%s: the game has no whole save: %c", when, live ? live : '-');
			CHECK((!PICK[p].other || whole_somewhere('a')) && whole_somewhere('b'), "%s: one of the two is whole nowhere", when);
			CHECK(!listed('?'), "%s: a part of a save is listed as an older copy", when);
			CHECK(!shared(), "%s: two names on one data", when);
			if (bad > 40) return;
			CHECK(PICK[p].pick(), "%s: the pick again", when);
			ended(p, when);
		}
	CHECK(!r && n > 6, "%s: %d ends of it seen", PICK[p].what, n);
	printf("%s: %d steps, ended in %d ways\n", PICK[p].what, at - 1, n);
}

/* ---- what the steps alone do not ask --------------------------------------- */

#define NOTE ".older-copy.zyperos-new"

static void note(const char *text, size_t n)
{
	char p[700];
	FILE *f;

	snprintf(p, sizeof p, "%s/" NOTE, vdir);
	if (!(f = fopen(p, "w")) || fwrite(text, 1, n, f) != n || fclose(f)) { perror(p); exit(2); }
}

/* The note a copy of the save `c` has as it is made */
static size_t note_of(char *out, size_t n, char c, const char *name)
{
	unsigned long long h = 0xcbf29ce484222325u;
	size_t i;

	for (i = 0; i < len_of(c); i++) h = (h ^ (unsigned char)c) * 0x100000001b3u;
	return (size_t)snprintf(out, n, "zyperos-older-copy\t1\t%zu\t%016llx\t%s\nend\n", len_of(c), h, name);
}

static void notes(void)
{
	char name[SYNCCONFL_NAME], text[900], part[SYNCCONFL_NAME];
	size_t n;

	/* A note whose copy is a part: both go. The one from before stays */
	two();
	syncolder_name(F, born, name, sizeof name);
	put(vdir, name, 'a', 1000);
	n = note_of(text, sizeof text, 'b', name);
	note(text, n);
	CHECK(syncolder_end(vdir, part, sizeof part) && !part[0], "ended");
	CHECK(!which(vdir, name) && !which(vdir, NOTE) && listed('c') == 1, "the part and its note are gone, no other");

	/* A copy that is whole stays, whatever its note is there for: one that
	 * shows an earlier copy's bytes names a save that is nowhere else */
	put(vdir, name, 'b', 1000);
	note(text, n);
	CHECK(syncolder_end(vdir, NULL, 0) && which(vdir, name) == 'b' && !which(vdir, NOTE), "a whole copy stays");

	/* Its last line not there, or nothing in it: no note, and nothing goes */
	put(vdir, name, 'a', 1000);
	note(text, n - 1);
	CHECK(syncolder_end(vdir, NULL, 0) && which(vdir, name) == 'a' && !which(vdir, NOTE), "a note cut short takes nothing");
	note(text, 0);
	CHECK(syncolder_end(vdir, NULL, 0) && which(vdir, name) == 'a' && !which(vdir, NOTE), "nor an empty one");
	/* and none that leads out of the folder */
	n = note_of(text, sizeof text, 'z', "../" F);
	note(text, n);
	CHECK(syncolder_end(vdir, NULL, 0) && which(dir, F) == 'a' && !which(vdir, NOTE), "nor one with a path");
	CHECK(syncolder_end("/no/such/folder", NULL, 0), "no folder, nothing to end");
}

static void by_itself(void)
{
	/* The pick has its name already, and its copy is still there */
	fresh();
	put(dir, F, 'b', 1900);
	put(dir, C1, 'b', 1900);
	CHECK(syncconfl_to_end(dir, F), "a pick that was not ended: the sign goes up");
	CHECK(syncconfl_bytes(dir, F) == 2 * syncconfl_bytes(dir, C1), "for the size of both");
	CHECK(syncconfl_end(dir, F) && which(dir, F) == 'b' && !which(dir, C1), "a pick that was not ended");
	CHECK(!syncconfl_to_end(dir, F), "and with it ended, no sign");
	CHECK(!listed('b') && !left_over(), "with no older copy of it");
	/* The same bytes of another time, or others of the same: a question */
	put(dir, C1, 'b', 1800);
	CHECK(!syncconfl_to_end(dir, F), "no sign for a copy of another time");
	CHECK(syncconfl_end(dir, F) && which(dir, C1) == 'b', "a copy of another time stays");
	put(dir, C1, 'a', 1900);
	CHECK(syncconfl_end(dir, F) && which(dir, C1) == 'a', "and another save");
}

static void a_save_with_no_name_yet(void)
{
	/* Written whole, longer than the other one's: it is kept */
	two();
	put(dir, F ".tmp", 'd', 2100);
	CHECK(theirs() && which(dir, F) == 'b' && which(dir, "." F ".zyperos-kept") == 'd', "kept under a kept name");
	CHECK(listed('a') == 1 && !which(dir, F ".tmp"), "and the pick made");
	/* A part of one, shorter than the save: not kept */
	two();
	put(dir, F ".tmp", 'a', 2100);
	CHECK(!truncate(strcat(strcpy((char[700]){ 0 }, dir), "/" F ".tmp"), 100), "a part");
	CHECK(theirs() && which(dir, F) == 'b' && !which(dir, "." F ".zyperos-kept") && !which(dir, F ".tmp"), "a part goes");
}

/* ---- two names on one data ------------------------------------------------- */

#define C2 "Moss Knight.sync-conflict-20261212-090000-3TAAKFN.srm"

/* `name` in `d` is the game's save itself, as a rename the power cut off can
 * leave it: Syncthing's to a conflict copy or to an older one */
static void twin_of(const char *of, const char *d, const char *name)
{
	char a[700], b[1200];

	snprintf(a, sizeof a, "%s/%s", dir, of);
	snprintf(b, sizeof b, "%s/%s", d, name);
	if (link(a, b)) { perror(b); exit(2); }
}
static void twin(const char *d, const char *name) { twin_of(F, d, name); }

/* Two names on one data, neither of them the game's save: two conflict copies
 * (a rename of Syncthing's made again after the cut, with a new name), or one
 * of them, or the save, and an older copy. Each answer to the question */
static void any_pair(void)
{
	static const char *const WHAT[] = { "two conflict copies", "a conflict copy and an older one", "the save and an older one" };
	char name[SYNCCONFL_NAME];
	int w, n;

	for (w = 0; w < 3; w++)
		for (n = 0; n < 4; n++) {
			const char *keep = n == 0 ? F : n == 1 ? C1 : n == 2 ? C2 : NULL;
			const char gets = n == 0 ? 'b' : n == 3 ? 0 : n == 1 || !w ? 'a' : 'd';

			fresh();
			put(dir, F, 'b', 2100);
			put(dir, C1, 'a', 2000);
			syncolder_name(F, born - 600, name, sizeof name);
			if (!w) twin_of(C1, dir, C2);
			else {
				put(dir, C2, 'd', 1900);
				twin_of(w == 1 ? C1 : F, vdir, name);
			}
			g_freed = 0;
			CHECK(syncconfl_resolve_into(dir, vdir, F, keep), "%s, answer %d", WHAT[w], n);
			/* The save that is kept is not written, so it is where it was */
			CHECK(!g_freed && (!shared() || (w == 2 && !n)), "%s, answer %d: given back while another name has it: %d", WHAT[w], n, g_freed);
			CHECK(which(dir, F) == gets && !which(dir, C1) && !which(dir, C2), "%s, answer %d: made", WHAT[w], n);
			CHECK((gets == 'a' || listed('a') >= 1) && (gets == 'b' || listed('b') >= 1), "%s, answer %d: the others kept", WHAT[w], n);
			CHECK(!w || gets == 'd' || listed('d') == 1, "%s, answer %d: and the third", WHAT[w], n);
			CHECK(!listed('?') && !left_over(), "%s, answer %d: a part", WHAT[w], n);
		}
}

static void one_data(void)
{
	syncconfl_file v[SYNCCONFL_MAX];
	char name[SYNCCONFL_NAME];
	int n;

	g_freed = 0;
	fresh();
	put(dir, F, 'a', 2000);
	twin(dir, C1);
	CHECK(syncconfl_end(dir, F) && which(dir, F) == 'a' && !which(dir, C1), "a copy that is the save itself: ended");
	CHECK(!g_freed && !shared(), "and nothing of it given back (%d), the save has its own (%d)", g_freed, shared());

	/* The same with a question left: each answer to it */
	for (n = 0; n < 3; n++) {
		g_freed = 0;
		fresh();
		put(dir, F, 'a', 2000);
		twin(dir, C1);
		put(dir, C2, 'b', 1900);
		CHECK(syncconfl_resolve_into(dir, vdir, F, n == 0 ? F : n == 1 ? C2 : NULL), "answer %d", n);
		CHECK(which(dir, F) == (n == 0 ? 'a' : n == 1 ? 'b' : 0) && !which(dir, C1) && !which(dir, C2), "answer %d: made", n);
		CHECK(n == 1 ? listed('a') == 1 : listed('b') == 1, "answer %d: the other one kept", n);
		CHECK(!g_freed && !shared(), "answer %d: given back while another name has it: %d", n, g_freed);
	}
	/* The copy that is the save itself, picked */
	g_freed = 0;
	fresh();
	put(dir, F, 'a', 2000);
	twin(dir, C1);
	CHECK(syncconfl_resolve(dir, F, C1) && which(dir, F) == 'a' && !which(dir, C1) && !g_freed, "picked: given back %d", g_freed);

	/* An older copy that is the save itself, put back */
	g_freed = 0;
	fresh();
	put(dir, F, 'a', 2000);
	syncolder_name(F, born - 600, name, sizeof name);
	twin(vdir, name);
	n = syncconfl_versions(dir, F, v, SYNCCONFL_MAX);
	CHECK(n == 1 && syncconfl_put_back(dir, F, v[0].name) && which(dir, F) == 'a', "an older copy that is the save, put back");
	CHECK(!g_freed && !shared(), "and nothing of it given back: %d", g_freed);
}

/* ---- a save that comes meanwhile -------------------------------------------- */

/* As Syncthing puts one there: the one it replaces into the older copies, the
 * new one whole, then its name */
static void comes(void)
{
	char a[700], b[700], name[SYNCCONFL_NAME], old[1200];

	put(dir, "comes", 'd', 2500);
	snprintf(a, sizeof a, "%s/comes", dir);
	snprintf(b, sizeof b, "%s/%s", dir, F);
	syncolder_name(F, born - 300, name, sizeof name);
	snprintf(old, sizeof old, "%s/%s", vdir, name);
	if (rename(b, old) && errno != ENOENT) { perror(old); exit(2); }
	if (rename(a, b)) { perror(b); exit(2); }
}

static bool refused(void) { return syncconfl_set_aside(dir, vdir, F); }

static void another_comes(void)
{
	static const struct { const char *what; void (*make)(void); bool (*pick)(void); char gets; } W[] = {
		{ "the other one picked", two, theirs, 'b' }, { "this one kept", two, mine, 'a' },
		{ "an older copy put back", one, back, 'b' }, { "a refused resume set aside", one, refused, 0 },
	};
	bool made;
	size_t w;
	int k;

	for (w = 0; w < sizeof W / sizeof *W; w++)
		for (k = 1; k < 40; k++) {
			W[w].make();
			g_mid_at = k;
			g_mid = comes;
			made = W[w].pick();
			g_mid = NULL;
			if (g_mid_at > 0) break;       /* it ended before that */
			/* The game starts on that answer: from the one picked alone */
			CHECK(!made || !W[w].gets || which(dir, F) == W[w].gets,
			      "%s, a save comes at wait %d: said to be made, and the game has %c", W[w].what, k, which(dir, F));
			CHECK(which(dir, F) == 'd' || listed('d') == 1, "%s, a save comes at wait %d: it is nowhere", W[w].what, k);
			CHECK(which(dir, F) == 'a' || listed('a') >= 1, "%s, a save comes at wait %d: the one before it is nowhere", W[w].what, k);
			CHECK(whole_somewhere('b'), "%s, a save comes at wait %d: the other one is nowhere", W[w].what, k);
			CHECK(!listed('?') && !left_over(), "%s, a save comes at wait %d: a part", W[w].what, k);
		}
}

/* ---- a card that refuses ------------------------------------------------------ */

static void refuses(void)
{
	char name[SYNCCONFL_NAME], text[900], part[SYNCCONFL_NAME];
	int k;

	/* Full at any write: both as they were, and no part shown */
	for (k = 0; k < 8; k++) {
		bool made;

		two();
		g_writes = k;
		made = syncconfl_resolve(dir, F, C1);
		g_writes = -1;
		if (made) break;
		CHECK(which(dir, F) == 'a' && which(dir, C1) == 'b' && !listed('?') && !left_over(), "full at write %d", k);
	}
	CHECK(k > 1 && k < 8, "%d writes", k);

	/* Full, and the part of an older copy is not removed at once: the note
	 * stays with it */
	two();
	g_writes = 1;
	g_no_removal = true;
	CHECK(!syncconfl_resolve(dir, F, C1) && !g_no_removal, "full, and a removal refused");
	g_writes = -1;
	CHECK(which(dir, F) == 'a' && which(dir, C1) == 'b' && !listed('?'), "a part is no older copy");
	CHECK(syncconfl_resolve(dir, F, C1) && which(dir, F) == 'b' && listed('a') == 1 && !left_over(), "and with room the pick is made");

	/* A whole older copy that can't be read for once is no part */
	two();
	syncolder_name(F, born, name, sizeof name);
	put(vdir, name, 'b', 1000);
	note(text, note_of(text, sizeof text, 'b', name));
	g_no_read = true;
	CHECK(!syncolder_end(vdir, part, sizeof part) && !strcmp(part, name), "not known: said, and not shown");
	CHECK(which(vdir, name) == 'b' && which(vdir, NOTE), "it stays, with its note");
	CHECK(syncolder_end(vdir, NULL, 0) && which(vdir, name) == 'b' && !which(vdir, NOTE), "read again: whole");

	/* One that can never be read is in no other copy's way, and it stays */
	two();
	syncolder_name(F, born, name, sizeof name);
	put(vdir, name, 'd', 1000);
	note(text, note_of(text, sizeof text, 'd', name));
	{
		char p[1200], kept[SYNCCONFL_NAME + 40];
		struct stat st;

		snprintf(p, sizeof p, "%s/%s", vdir, name);
		if (stat(p, &st)) { perror(p); exit(2); }
		g_bad = st.st_ino;
		CHECK(syncconfl_resolve(dir, F, C1) && which(dir, F) == 'b' && listed('a') == 1, "a pick beside a copy that can't be read");
		g_bad = 0;
		snprintf(kept, sizeof kept, ".%s.zyperos-kept", name);
		CHECK(which(vdir, kept) == 'd' && !which(vdir, name) && !which(vdir, NOTE), "that one is kept, and not shown");
	}

	/* A resume the start refused, with no room for a copy: the game's end
	 * writes over the name, so it goes there itself */
	one();
	g_writes = 0;
	CHECK(refused() && !which(dir, F), "no room for a copy of a refused resume");
	g_writes = -1;
	CHECK(listed('a') == 1 && listed('b') == 1 && !left_over(), "it is in the older copies");
}

/* One of the two can't be read: the other one can be picked all the same. It
 * is never removed or replaced. A conflict copy stays under its name; the save
 * in use, whose name the picked one takes, is kept beside it. Itself picked:
 * nothing is changed at all */
static void one_unread(void)
{
	static const struct { const char *bad, *keep, *what; bool made; char in_use, copy, kept; int older; } c[] = {
		{ C1, F, "the copy can't be read, the save in use picked", true, 'a', 'b', 0, 0 },
		{ C1, C1, "the copy can't be read, and is picked", false, 'a', 'b', 0, 0 },
		{ F, C1, "the save in use can't be read, the copy picked", true, 'b', 0, 'a', 0 },
		{ F, F, "the save in use can't be read, and is picked", false, 'a', 'b', 0, 0 },
		{ F, NULL, "the state in use can't be read, a save alone picked", true, 0, 0, 'a', 0 },
		{ C1, NULL, "a state's copy can't be read, a save alone picked", true, 0, 'b', 0, 1 },
	};
	char p[1200];
	struct stat st;
	size_t i;
	bool made;

	for (i = 0; i < sizeof c / sizeof c[0]; i++) {
		two();
		snprintf(p, sizeof p, "%s/%s", dir, c[i].bad);
		if (stat(p, &st)) { perror(p); exit(2); }
		g_freed = 0;
		g_bad = st.st_ino;
		made = syncconfl_resolve_into(dir, vdir, F, c[i].keep);
		g_bad = 0;
		CHECK(made == c[i].made, "%s: %d", c[i].what, made);
		CHECK(which(dir, F) == c[i].in_use, "%s: in use %c", c[i].what, which(dir, F) ? which(dir, F) : '-');
		CHECK(which(dir, C1) == c[i].copy, "%s: the copy %c", c[i].what, which(dir, C1) ? which(dir, C1) : '-');
		CHECK(which(dir, "." F ".zyperos-kept") == c[i].kept, "%s: kept beside it", c[i].what);
		CHECK(listed('a') == c[i].older && !listed('?'), "%s: %d older copies of it", c[i].what, listed('a'));
		CHECK(!g_freed && !shared(), "%s: given back", c[i].what);
	}
}

int main(void)
{
	int p;

	setenv("TZ", "UTC", 1);
	tzset();
	snprintf(top, sizeof top, "%s/twosaves-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
	if (!mkdtemp(top)) { perror(top); return 2; }
	for (p = 0; p < PICKS && bad <= 40; p++) every_step(p);
	notes();
	by_itself();
	a_save_with_no_name_yet();
	one_data();
	any_pair();
	another_comes();
	refuses();
	one_unread();
	printf("twosaves-check: %d checks, %d failed\n", seen, bad);
	return bad ? 1 : 0;
}

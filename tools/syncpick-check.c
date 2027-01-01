/* SPDX-License-Identifier: GPL-3.0-only */
/* Two Saves and the files a core keeps itself (src/coresave.h), on scratch
 * folders and with no Syncthing: an arcade game two handhelds played apart is
 * asked about, and the version picked is that one in every file of it, its
 * high scores and settings memory with its state.
 *
 * Every source is built with rename and unlink as this file's, and
 * src/safemove.h's move with a step before it (tools/saveone-step.h), so a
 * pick is ended before each of its steps, as a power cut ends it: the next
 * start asks again, of two versions that are each still whole, or the pick is
 * whole.
 *
 *   build-native/syncpick-check */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../src/db.h"
#include "../src/syncd.h"
#include "../src/synchold.h"
#include "../src/wifi.h"

#undef rename
#undef renameat
#undef unlink
#undef unlinkat
extern int rename(const char *, const char *);
extern int renameat(int, const char *, int, const char *);
extern int unlink(const char *);
extern int unlinkat(int, const char *, int);
int step_rename(const char *a, const char *b);
int step_renameat(int ad, const char *a, int bd, const char *b);
int step_unlink(const char *a);
int step_unlinkat(int d, const char *a, int flags);

#define ENDED 77
static int end_at = -1, step;

void before_step(void)
{
	if (step++ == end_at) _exit(ENDED);
}
int step_rename(const char *a, const char *b)
{
	before_step();
	return rename(a, b);
}
int step_renameat(int ad, const char *a, int bd, const char *b)
{
	before_step();
	return renameat(ad, a, bd, b);
}
int step_unlink(const char *a)
{
	before_step();
	return unlink(a);
}
int step_unlinkat(int d, const char *a, int flags)
{
	before_step();
	return unlinkat(d, a, flags);
}

const char *P_CARD, *P_SHARED, *P_USERDATA;

unsigned plat_now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}
long plat_spawn_own(char *const argv[], const char *const envkv[], const char *workdir)
{
	(void)argv; (void)envkv; (void)workdir;
	return -1;
}
bool wifi_remember(const char *ssid, const char *key_mgmt, const char *psk)
{
	(void)ssid; (void)key_mgmt; (void)psk;
	return false;
}

static int bad, seen;
#define CHECK(c, ...) do { seen++; if (!(c)) { bad++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); putchar('\n'); } } while (0)

#define A "3TAAKFN"
#define B "MFZWI3D"
#define C "ZM4SRVR"
#define X(won) ".sync-conflict-20261225-120000-" won

/* When each handheld left the game, seconds ago: in its session */
#define A_AGO 215
#define B_AGO 575
#define WEEKS_AGO 2000000

static const char *self;
static char scratch[256], card[300], shared[400], user[400], core[500], states[500];
static const char *folder = "Arcade", *tag = "ARCADE", *corename = "fbneo";
static long long now;

static void path_in(char *p, size_t n, const char *dir, const char *rel)
{
	if (snprintf(p, n, "%s/%s", dir, rel) >= (int)n) { fprintf(stderr, "syncpick-check: a path does not fit\n"); exit(2); }
}

static void aged(const char *p, long ago)
{
	struct timeval tv[2] = { { (time_t)(now - ago), 0 }, { (time_t)(now - ago), 0 } };

	utimes(p, tv);
}

static void put(const char *dir, const char *rel, const char *text, long ago)
{
	char p[1300], *s;
	FILE *f;

	path_in(p, sizeof p, dir, rel);
	for (s = p + strlen(scratch) + 1; (s = strchr(s, '/')); *s++ = '/') { *s = '\0'; mkdir(p, 0755); }
	if (!(f = fopen(p, "wb")) || fputs(text, f) < 0 || fclose(f)) { perror(p); exit(2); }
	aged(p, ago);
}

/* An auto state that says it was made with no battery save, as an arcade
 * game's is (src/resumesave.h) */
static void put_state(const char *rel, const char *label, long ago)
{
	unsigned char b[160] = { 0 };
	char p[1300];
	FILE *f;

	put(states, rel, label, ago);
	snprintf((char *)b, 100, "%s", label);
	memcpy(b + sizeof b - 24, "DSRM\1", 5);
	path_in(p, sizeof p, states, rel);
	if (!(f = fopen(p, "wb")) || fwrite(b, 1, sizeof b, f) != sizeof b || fclose(f)) { perror(p); exit(2); }
	aged(p, ago);
}

/* The first word of a file, "" when it is not there */
static const char *word(const char *dir, const char *rel)
{
	static char w[4][64];
	static int k;
	char p[1300];
	FILE *f;

	k = (k + 1) % 4;
	w[k][0] = '\0';
	path_in(p, sizeof p, dir, rel);
	if ((f = fopen(p, "rb"))) { if (fscanf(f, "%63s", w[k]) != 1) w[k][0] = '\0'; fclose(f); }
	return w[k];
}

/* Files under `dir` with this first word (NULL any) and this in their name.
 * A hidden one does not count: src/syncolder.h keeps a file so when it can't be
 * sure after a cut that its bytes are elsewhere */
static int count(const char *dir, const char *w, const char *in_name)
{
	char p[1300];
	struct dirent *e;
	struct stat st;
	int n = 0;
	DIR *d = opendir(dir);

	while (d && (e = readdir(d))) {
		if (e->d_name[0] == '.' && strcmp(e->d_name, ".stversions")) continue;
		path_in(p, sizeof p, dir, e->d_name);
		if (lstat(p, &st)) continue;
		if (S_ISDIR(st.st_mode)) n += count(p, w, in_name);
		else if (strstr(e->d_name, in_name) && (!w || !strcmp(word(dir, e->d_name), w))) n++;
	}
	if (d) closedir(d);
	return n;
}

/* An empty card, and who played the game when: A last, B before it */
static void fresh(const char *file)
{
	char cmd[1300], p[500], text[600];

	if (snprintf(cmd, sizeof cmd, "rm -rf '%s/Saves' '%s/.zyperos' '%s/sync/lists'", card, shared, shared) >= (int)sizeof cmd ||
	    system(cmd))
		exit(2);
	path_in(p, sizeof p, card, "Saves");
	mkdir(p, 0755);
	path_in(core, sizeof core, p, corename);
	mkdir(core, 0755);
	snprintf(states, sizeof states, "%s/.zyperos/%s", shared, folder);
	snprintf(p, sizeof p, "%s/sync/lists", shared);
	snprintf(text, sizeof text, "zyperos-lists\t1\nname\tR36S 1A2B\nsess\t%lld.4410.%s\t%s\t190\tquit\n", now - 400, tag, file);
	put(p, A ".txt", text, 0);
	snprintf(text, sizeof text, "zyperos-lists\t1\nname\tPixel 2 7F2A\nsess\t%lld.812.%s\t%s\t130\tquit\n", now - 700, tag, file);
	put(p, B ".txt", text, 0);
}

static int ask(syncd_conflict two[2]) { return syncd_conflict_find(folder, "sf2", "sf2.zip", tag, "sf2.zip", two); }
static bool pick(const syncd_conflict *c) { return syncd_conflict_pick(folder, "sf2", "sf2.zip", c); }
static bool starts(const syncd_conflict *c) { return syncd_conflict_starts(folder, "sf2", "sf2.zip", 2, c); }
/* Which of the two is this handheld's; -1 neither */
static int of(const syncd_conflict two[2], const char *id)
{
	return !strcmp(two[0].by, id) ? 0 : !strcmp(two[1].by, id) ? 1 : -1;
}

/* Both played: the states and the settings memory went A's way, the high
 * scores B's */
static void both(void)
{
	fresh("sf2.zip");
	put(core, "sf2.nv", "a.nv", A_AGO);
	put(core, "sf2" X(A) ".nv", "b.nv", B_AGO);
	put(core, "sf2.hi", "b.hi", B_AGO);
	put(core, "sf2" X(B) ".hi", "a.hi", A_AGO);
	put_state("sf2.zip.auto.state", "a.state", A_AGO);
	put_state("sf2.zip.auto" X(A) ".state", "b.state", B_AGO);
}

/* Only the high scores differ: one state, A's, and one settings memory */
static void only_hi(void)
{
	fresh("sf2.zip");
	put(core, "sf2.nv", "nv", WEEKS_AGO);
	put(core, "sf2.hi", "a.hi", A_AGO);
	put(core, "sf2" X(A) ".hi", "b.hi", B_AGO);
	put_state("sf2.zip.auto.state", "a.state", A_AGO);
}

/* The game is `v`'s ('a' or 'b') in each file it has two of: the state too, or
 * none is there */
static bool whole(void (*scene)(void), char v)
{
	const char *nv = word(core, "sf2.nv"), *hi = word(core, "sf2.hi"), *st = word(states, "sf2.zip.auto.state");

	return (scene == only_hi ? !strcmp(nv, "nv") : nv[0] == v) && hi[0] == v && (!*st || *st == v) &&
	       !count(core, NULL, ".sync-conflict-") && !count(states, NULL, ".sync-conflict-");
}

static void picked_whole(void)
{
	void (*const SCENE[])(void) = { both, only_hi };
	syncd_conflict two[2];
	const char *v, *id;
	int s, k;

	for (s = 0; s < 2; s++)
		for (v = "ab"; *v; v++) {
			const char o = *v == 'a' ? 'b' : 'a';
			char other[8];

			SCENE[s]();
			CHECK(ask(two) == 2, "scene %d: asked", s);
			id = *v == 'a' ? A : B;
			if ((k = of(two, id)) < 0) { CHECK(false, "scene %d: %c is one of the two (%s, %s)", s, *v, two[0].by, two[1].by); continue; }
			CHECK(s != 1 || !!two[k].state[0] == (*v == 'a'), "only the scores: the state is A's version's alone");
			CHECK(pick(&two[k]), "scene %d: %c picked", s, *v);
			CHECK(whole(SCENE[s], *v), "scene %d: %c in every file (%s, %s, %s)", s, *v, word(core, "sf2.nv"),
			      word(core, "sf2.hi"), word(states, "sf2.zip.auto.state"));
			snprintf(other, sizeof other, "%c.hi", o);
			CHECK(count(core, other, "") == 1, "scene %d: %s is in the older copies", s, other);
			CHECK(starts(&two[k]) && !starts(&two[!k]), "scene %d: it starts as %c, not as %c", s, *v, o);
			CHECK(!ask(two), "scene %d: and is not asked about again", s);
			put(core, "sf2.hi", "c.hi", 0);
			CHECK(!starts(&two[k]), "scene %d: nor starts with other scores that came since", s);
		}
	/* No state at all: two saves alone */
	only_hi();
	put(states, "sf2.zip.auto.state", "", 0);
	{
		char p[1300];

		path_in(p, sizeof p, states, "sf2.zip.auto.state");
		unlink(p);
	}
	CHECK(ask(two) == 2 && !two[0].state[0] && !two[1].state[0] && of(two, A) == 0, "no state: both saves alone, the newer first");
	CHECK(pick(&two[1]) && !strcmp(word(core, "sf2.hi"), "b.hi") && starts(&two[1]), "and the older one picked");
}

/* A battery save and its state there only as conflict copies: with none under
 * the game's own names there is one answer, and it is taken unasked */
static char saves[500];
static bool lone_as(const char *in, bool on)
{
	if (on) folder = "Genesis", tag = "MD";
	else folder = "Arcade", tag = "ARCADE";
	snprintf(saves, sizeof saves, "%s/Saves/Genesis", card);
	snprintf(states, sizeof states, "%s/.zyperos/%s", shared, folder);
	return !in || (!strcmp(word(saves, "sf2.srm"), "alone") && !strcmp(word(states, "sf2.zip.auto.state"), "alone.state") &&
	               !strcmp(word(states, "sf2.zip.auto.bmp"), "alone.bmp") && !count(saves, NULL, in) && !count(states, NULL, in));
}
static void lone(void)
{
	unsigned char b[160] = { 0 };
	char p[1300];
	struct stat st;
	FILE *f;
	int i;

	lone_as(NULL, true);
	fresh("sf2.zip");
	put(saves, "sf2" X(B) ".srm", "alone", B_AGO);
	put(states, "sf2.zip.auto" X(B) ".bmp", "alone.bmp", B_AGO);
	put(states, "sf2.zip.auto" X(B) ".state", "x", B_AGO);
	path_in(p, sizeof p, saves, "sf2" X(B) ".srm");
	if (stat(p, &st)) { perror(p); exit(2); }
	snprintf((char *)b, 100, "alone.state");
	memcpy(b + sizeof b - 24, "DSRM\3", 5);
	for (i = 0; i < 8; i++) {
		b[sizeof b - 16 + i] = (unsigned char)((unsigned long long)st.st_size >> (8 * i));
		b[sizeof b - 8 + i] = (unsigned char)((unsigned long long)st.st_mtime >> (8 * i));
	}
	path_in(p, sizeof p, states, "sf2.zip.auto" X(B) ".state");
	if (!(f = fopen(p, "wb")) || fwrite(b, 1, sizeof b, f) != sizeof b || fclose(f)) { perror(p); exit(2); }
	aged(p, B_AGO);
}

/* The pick of a process of its own (SQLite is not the forked child's to use),
 * ended before step `at` */
static int pick_ended(const char *v, int at)
{
	syncd_conflict two[2];
	int k;

	if (*v == 'l') {
		lone_as(NULL, true);
		if (ask(two) != 1) return 3;
		step = 0;
		end_at = at;
		return pick(&two[0]) ? 0 : 4;
	}
	if (ask(two) != 2 || (k = of(two, *v == 'a' ? A : B)) < 0) return 3;
	step = 0;
	end_at = at;
	return pick(&two[k]) ? 0 : 4;
}

/* Every step of a pick ended before it: asked again, or whole */
static void cuts(void)
{
	void (*const SCENE[])(void) = { both, only_hi };
	int s, at, k, then, ends = 0, again = 0;
	const char *v;

	for (s = 0; s < 2; s++)
		for (v = "ab"; *v; v++)
			for (then = 0; then < 2; then++)
				for (at = 0; at < 400; at++) {
					const char want = then ? (*v == 'a' ? 'b' : 'a') : *v;
					syncd_conflict two[2];
					pid_t pid;
					int st = 0, n;

					SCENE[s]();
					fflush(stdout);
					if (!(pid = fork())) {
						char which[2] = { *v, '\0' }, n_at[16];

						snprintf(n_at, sizeof n_at, "%d", at);
						execl(self, self, scratch, which, n_at, (char *)NULL);
						_exit(5);
					}
					waitpid(pid, &st, 0);
					if (!WIFEXITED(st) || (WEXITSTATUS(st) && WEXITSTATUS(st) != ENDED)) {
						CHECK(false, "scene %d, %c, end %d: status %x", s, *v, at, st);
						break;
					}
					ends += WEXITSTATUS(st) == ENDED;
					n = ask(two);
					CHECK(n == 0 || n == 2, "scene %d, %c, end %d: asked or not (%d)", s, *v, at, n);
					if (n == 2) {
						again++;
						k = of(two, want == 'a' ? A : B);
						CHECK(k >= 0 && pick(&two[k]) && starts(&two[k]) && whole(SCENE[s], want),
						      "scene %d, %c, end %d: asked again, and %c is whole (%s, %s, %s)", s, *v, at, want,
						      word(core, "sf2.nv"), word(core, "sf2.hi"), word(states, "sf2.zip.auto.state"));
					} else {
						CHECK(whole(SCENE[s], *v), "scene %d, %c, end %d: not asked, and whole (%s, %s, %s)", s, *v, at,
						      word(core, "sf2.nv"), word(core, "sf2.hi"), word(states, "sf2.zip.auto.state"));
					}
					CHECK(count(core, "a.hi", "") >= 1 && count(core, "b.hi", "") >= 1,
					      "scene %d, %c, end %d: each one's scores are on the card", s, *v, at);
					if (WEXITSTATUS(st) != ENDED) break;
				}
	CHECK(ends >= 20 && again >= 8, "ended %d times, asked again %d times", ends, again);
}

/* The same for the one there is: after each end the next start has the save
 * and its state, or takes them once more. Its picture alone starts nothing */
static void lone_cuts(void)
{
	int at, st, n, ends = 0, again = 0;
	char n_at[16];
	pid_t pid;

	for (at = 0; at < 400; at++) {
		syncd_conflict two[2];

		lone();
		fflush(stdout);
		snprintf(n_at, sizeof n_at, "%d", at);
		if (!(pid = fork())) {
			execl(self, self, scratch, "l", n_at, (char *)NULL);
			_exit(5);
		}
		waitpid(pid, &st, 0);
		if (!WIFEXITED(st) || (WEXITSTATUS(st) && WEXITSTATUS(st) != ENDED)) {
			CHECK(false, "the only one, end %d: status %x", at, st);
			break;
		}
		ends += WEXITSTATUS(st) == ENDED;
		CHECK(count(saves, "alone", "") >= 1, "the only one, end %d: it is on the card", at);
		n = ask(two);
		CHECK(n == 0 || n == 1, "the only one, end %d: taken or there (%d)", at, n);
		again += n == 1;
		if (n == 1)
			CHECK(pick(&two[0]) && syncd_conflict_starts(folder, "sf2", "sf2.zip", 1, &two[0]) && !ask(two),
			      "the only one, end %d: it starts", at);
		CHECK(!strcmp(word(saves, "sf2.srm"), "alone") && !strcmp(word(states, "sf2.zip.auto.state"), "alone.state"),
		      "the only one, end %d: the game has %s and %s", at, word(saves, "sf2.srm"), word(states, "sf2.zip.auto.state"));
		if (WEXITSTATUS(st) != ENDED) {
			CHECK(lone_as(".sync-conflict-", true), "the only one, whole in every file");
			break;
		}
	}
	CHECK(ends >= 10 && again >= 5, "ended %d times, taken again %d times", ends, again);
	lone_as(NULL, false);
}

/* What is not known is not moved */
static void not_known(void)
{
	syncd_conflict two[2];
	int k;

	/* Three handhelds' changes won */
	both();
	put(core, "sf2.fs", "c.fs", A_AGO);
	put(core, "sf2" X(C) ".fs", "b.fs", B_AGO);
	CHECK(ask(two) == 2 && (k = of(two, B)) >= 0 && pick(&two[k]) && starts(&two[k]), "a third handheld: the states are asked about");
	CHECK(!strcmp(word(states, "sf2.zip.auto.state"), "b.state") && count(core, NULL, ".sync-conflict-") == 3,
	      "and none of the core's files is moved");
	only_hi();
	put(core, "sf2.fs", "c.fs", A_AGO);
	put(core, "sf2" X(C) ".fs", "b.fs", B_AGO);
	put(core, "sf2.memcard", "b.mc", B_AGO);
	put(core, "sf2" X(B) ".memcard", "a.mc", A_AGO);
	CHECK(!ask(two) && count(core, NULL, ".sync-conflict-") == 3, "with one state: no question, and all of them stay");
	/* The page's two are A and B, the core's files C and B */
	both();
	{
		char p[1300], q[1300];

		path_in(p, sizeof p, core, "sf2" X(B) ".hi");
		unlink(p);
		path_in(p, sizeof p, core, "sf2" X(A) ".nv");
		path_in(q, sizeof q, core, "sf2" X(C) ".nv");
		rename(p, q);
	}
	CHECK(ask(two) == 2 && (k = of(two, B)) >= 0 && pick(&two[k]) && !strcmp(word(core, "sf2.nv"), "a.nv") &&
	      count(core, NULL, ".sync-conflict-") == 1, "other handhelds than the page's: the core's files stay");
	/* A state nobody is known to have played */
	only_hi();
	put_state("sf2.zip.auto.state", "?.state", 5000);
	CHECK(!ask(two) && count(core, NULL, ".sync-conflict-") == 1, "the state's handheld not known: no question");
}

/* A file with no copy is both's, whoever's time it has: the two had the same
 * bytes, and Syncthing makes no copy then */
static void no_copy(void)
{
	syncd_conflict two[2];
	const char *v;
	int k;

	for (v = "ab"; *v; v++) {
		fresh("sf2.zip");
		put(core, "sf2.nv", "a.nv", A_AGO);
		put(core, "sf2" X(A) ".nv", "b.nv", B_AGO);
		put(core, "sf2.hi", "same.hi", A_AGO);
		put_state("sf2.zip.auto.state", "a.state", A_AGO);
		CHECK(ask(two) == 2 && (k = of(two, *v == 'a' ? A : B)) >= 0 && pick(&two[k]) && starts(&two[k]), "%c picked", *v);
		CHECK(word(core, "sf2.nv")[0] == *v && !strcmp(word(core, "sf2.hi"), "same.hi") && !count(core, "same.hi", "~"),
		      "%c: the scores with no copy stay (%s)", *v, word(core, "sf2.hi"));
	}
}

/* One game spelled in two ways among its files: the note of it ends */
static void two_cases(void)
{
	syncd_conflict two[2];
	int k;

	fresh("sf2.zip");
	put(core, "Sf2.nv", "a.nv", A_AGO);
	put(core, "Sf2" X(A) ".nv", "b.nv", B_AGO);
	put(core, "sf2.hi", "a.hi", A_AGO);
	put(core, "sf2" X(A) ".hi", "b.hi", B_AGO);
	put_state("sf2.zip.auto.state", "a.state", A_AGO);
	CHECK(ask(two) == 2 && (k = of(two, B)) >= 0 && pick(&two[k]) && starts(&two[k]), "Sf2.nv beside sf2.hi: picked");
	CHECK(!strcmp(word(core, "Sf2.nv"), "b.nv") && !strcmp(word(core, "sf2.hi"), "b.hi") && !ask(two), "both of them, and it is ended");
}

/* Settings alone are no question, and another system's core is not asked */
static void no_question(void)
{
	syncd_conflict two[2];

	folder = "MAME", tag = "MAME", corename = "mame2003-plus";
	fresh("sf2.zip");
	put(core, "cfg/sf2.cfg", "a", A_AGO);
	put(core, "cfg/sf2" X(A) ".cfg", "b", B_AGO);
	CHECK(!ask(two), "buttons alone: no question");
	put(core, "hi/sf2.hi", "a", A_AGO);
	put(core, "hi/sf2" X(A) ".hi", "b", B_AGO);
	CHECK(ask(two) == 2 && of(two, B) >= 0 && pick(&two[of(two, B)]) && !strcmp(word(core, "cfg/sf2.cfg"), "b") &&
	      !strcmp(word(core, "hi/sf2.hi"), "b"), "with the scores they go along");
	folder = "Arcade", tag = "ARCADE", corename = "fbneo";
	only_hi();
	tag = "GBA";
	CHECK(!ask(two), "a system whose core keeps no such files");
	tag = "ARCADE";
}

/* A pick beside Sync's hold on one of the files: held by its name as before */
static void held(void)
{
	static const char *const HI[] = { "sf2.hi" };
	syncd_conflict two[2];
	char *lines;
	int k;

	/* Held while it was not there, and come since: the hold is let go later */
	fresh("sf2.zip");
	CHECK(synchold_files(core, HI, 1) == 1, "the scores are held");
	put(core, "sf2.nv", "nv", WEEKS_AGO);
	put(core, "sf2.hi", "a.hi", A_AGO);
	put(core, "sf2" X(A) ".hi", "b.hi", B_AGO);
	put_state("sf2.zip.auto.state", "a.state", A_AGO);
	lines = synchold_load(core);
	CHECK(lines && synchold_holds(lines, "sf2.hi"), "they are");
	free(lines);
	CHECK(ask(two) == 2 && (k = of(two, B)) >= 0 && pick(&two[k]) && starts(&two[k]) && whole(only_hi, 'b'), "picked beside the hold");
	lines = synchold_load(core);
	CHECK(lines && synchold_holds(lines, "sf2.hi") && !strstr(lines, "sync-conflict"), "still held, by its own name alone");
	free(lines);
}

/* A pick that can't be ended (its older copies have no folder to go to): that
 * game does not start over it, and the core's other games do */
static void not_ended(void)
{
	static const char NOTE[] = "zyperos-one-save\t1\tfbneo\t20261225-120000\n%s.hi\t%s" X(A) ".hi\nend\n";
	static const char *const WHO[] = { "sf2", "mslug", "SF2" };
	syncd_conflict two[2];
	char note[300];
	int i, n, had;

	for (i = 0; i < 3; i++) {
		only_hi();
		put(core, "mslug.hi", "m.hi", A_AGO);
		put(core, "mslug" X(A) ".hi", "n.hi", B_AGO);
		/* a file of its own where the disk tells the two names apart */
		put(core, "SF2.hi", "a.hi", A_AGO);
		put(core, "SF2" X(A) ".hi", "b.hi", B_AGO);
		put(core, ".stversions", "a file", 0);
		snprintf(note, sizeof note, NOTE, WHO[i], WHO[i]);
		put(core, ".one-save.zyperos-new", note, 0);
		had = count(core, NULL, ".sync-conflict-");
		n = ask(two);
		if (i == 1)
			CHECK(!n && syncd_conflict_starts(folder, "sf2", "sf2.zip", n, NULL) && count(core, NULL, ".sync-conflict-") == had,
			      "another game's: no question, this one starts, nothing moved (%d)", n);
		else
			CHECK(n == -1 && !syncd_conflict_starts(folder, "sf2", "sf2.zip", n, NULL), "%s: its own: it does not start (%d)",
			      WHO[i], n);
	}
	/* Whose it is can't be read: a folder has its name, or a line is not whole */
	for (i = 0; i < 2; i++) {
		only_hi();
		if (i) put(core, ".one-save.zyperos-new", "zyperos-one-save\t1\tfbneo\t20261225-120000\nmslug.hi\nend\n", 0);
		else put(core, ".one-save.zyperos-new/x", "", 0);
		n = ask(two);
		CHECK(n == -1 && !syncd_conflict_starts(folder, "sf2", "sf2.zip", n, NULL), "a note %s: it does not start (%d)",
		      i ? "with half a line" : "that can't be read", n);
	}
}

int main(int argc, char **argv)
{
	char dev[500], lib[400], p[500];

	self = argv[0];
	if (argc == 4) {
		snprintf(scratch, sizeof scratch, "%s", argv[1]);
	} else {
		snprintf(scratch, sizeof scratch, "%s/syncpick-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
		if (!mkdtemp(scratch)) { perror(scratch); return 2; }
	}
	snprintf(card, sizeof card, "%s/card", scratch);
	snprintf(shared, sizeof shared, "%s/.userdata/shared", card);
	snprintf(user, sizeof user, "%s/.userdata/pixel2", card);
	mkdir(card, 0755);
	snprintf(p, sizeof p, "%s/.userdata", card);
	mkdir(p, 0755);
	mkdir(shared, 0755);
	mkdir(user, 0755);
	P_CARD = card, P_SHARED = shared, P_USERDATA = user;
	snprintf(dev, sizeof dev, "%s/zyperos.db", user);
	snprintf(lib, sizeof lib, "%s/library.db", scratch);
	if (!db_init(dev, lib, NULL)) { fprintf(stderr, "syncpick-check: no databases\n"); return 2; }
	now = (long long)time(NULL) / 2 * 2;
	syncd_init("Pixel 2 7F2A", false, NULL, NULL, 0);
	snprintf(core, sizeof core, "%s/Saves/%s", card, corename);
	snprintf(states, sizeof states, "%s/.zyperos/%s", shared, folder);
	if (argc == 4) return pick_ended(argv[2], atoi(argv[3]));
	picked_whole();
	cuts();
	lone_cuts();
	not_known();
	no_copy();
	two_cases();
	no_question();
	held();
	not_ended();
	if (!bad) {
		snprintf(p, sizeof p, "rm -rf '%s'", scratch);
		if (system(p)) { }
	}
	printf("syncpick-check: %d checks, %d failed\n", seen, bad);
	return bad ? 1 : 0;
}

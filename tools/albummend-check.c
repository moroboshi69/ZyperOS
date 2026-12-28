/* SPDX-License-Identifier: GPL-3.0-only */
/* A recording that a cut left, made whole beside the screen (src/albummend.h),
 * on a card the check makes, with scripts that end as zyrec can. Each start of
 * the launcher is a process of its own, as what a run knows ends with it. */
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../src/album.h"
#include "../src/albummend.h"
#include "../src/recname.h"
#include "../src/recproto.h"
#include "../src/shotname.h"
#include "mp4make.h"

#define DIR_  "Screenshots/SNES/"
#define NAME  "Kirby 2026-12-20 12.00.00.mp4"
#define PART  DIR_ "." NAME RECP_PART
#define LIST  DIR_ "." NAME RECP_LIST
#define LEFT  DIR_ "." NAME RECP_LEFT
#define WHOLE DIR_ NAME

static const alb_sys SYS[] = { { "SNES", 0 } };
static char g_card[600];
static unsigned char g_mp4[32768], g_big[RECP_LITTLE + 5000];
static size_t g_len;
static int checks, failures;

static void ck(bool ok, const char *what)
{
	checks++;
	if (ok) return;
	failures++;
	printf("  FAIL %s\n", what);
}

static int rm_one(const char *p, const struct stat *st, int flag, struct FTW *w)
{
	(void)st; (void)flag; (void)w;
	return remove(p);
}

static void card_rm(void) { nftw(g_card, rm_one, 16, FTW_DEPTH | FTW_PHYS); }

static const char *on(const char *rel)
{
	static char p[4][1200];
	static int i;

	i = (i + 1) & 3;
	snprintf(p[i], sizeof p[i], "%s/%s", g_card, rel);
	return p[i];
}

static bool there(const char *rel) { return access(on(rel), F_OK) == 0; }

static void put(const char *rel, const void *b, size_t n)
{
	FILE *f = fopen(on(rel), "wb");

	if (!f || fwrite(b, 1, n, f) != n) { perror(rel); exit(2); }
	fclose(f);
}

static bool same(const char *rel, const void *b, size_t n)
{
	static unsigned char have[sizeof g_big + 1];
	FILE *f = fopen(on(rel), "rb");
	size_t k = 0;

	if (f) {
		k = fread(have, 1, sizeof have, f);
		fclose(f);
	}
	return f && k == n && !memcmp(have, b, n);
}

/* zyrec, as a script: it counts the try as the real one does and says it was
 * there, then does `does`; `back N` takes the count back and ends with N */
static void zyrec(const char *does)
{
	char sh[2000];

	snprintf(sh, sizeof sh, "#!/bin/sh\n[ \"$1\" = --finish ] || exit 1\nl=\"${2%%.part}.left\"; was=$(cat \"$l\" 2>/dev/null)\n"
	         "back() { if [ \"$was\" ]; then printf %%s \"$was\" > \"$l\"; else rm -f \"$l\"; fi; exit $1; }\n"
	         "printf %%s $((${was:-0} + 1)) > \"$l\" || exit 2\necho run >> '%s'\n%s\n", on("runs"), does);
	put("ZyperOS/zyrec", sh, strlen(sh));
	chmod(on("ZyperOS/zyrec"), 0755);
}

static int runs(void)
{
	struct stat st;

	return stat(on("runs"), &st) == 0 ? (int)st.st_size / 4 : 0;
}

/* What a cut leaves, and nothing else */
static void cut(const void *b, size_t n, bool list)
{
	unlink(on(WHOLE));
	unlink(on(LEFT));
	unlink(on(LIST));
	unlink(on("runs"));
	put(PART, b, n);
	if (list) put(LIST, g_mp4, 64);
}

static void nap(long ms) { nanosleep(&(struct timespec){ ms / 1000, ms % 1000 * 1000000 }, NULL); }

static double now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

enum { TO_ITS_END, STOPPED, A_GAME, KILLED, PULLED };

static char g_good[1400];

/* The launcher from its start until nothing is left to do, or until `how` once
 * zyrec runs: how many were named, 10 for each given up, 100 more where the
 * start waited for zyrec */
static int start(int how)
{
	int st;
	pid_t pid = fork();

	if (!pid) {
		int seen = 0, n = 0, before = runs();
		const double t0 = now_ms();
		char rel[600];
		bool slow;

		alb_count(g_card, SYS, 1, -1);
		albmend_go(g_card);
		slow = now_ms() - t0 > 300;
		if (how != TO_ITS_END) {
			for (int i = 0; i < 500 && runs() == before; i++) nap(10);
			if (how == KILLED) _exit(0);
			if (how == PULLED) {
				/* The card is back, in the same run */
				for (int i = 0; i < 500 && albmend_busy(); i++) nap(10);
				chmod(on(LEFT), 0644);
				zyrec(g_good);
				alb_count(g_card, SYS, 1, -1);
				albmend_go(g_card);
				goto wait;
			}
			albmend_stop();
			if (albmend_busy()) _exit(200);
			if (how == A_GAME) albmend_go(g_card);
		}
wait:
		for (int i = 0; i < 3000 && albmend_busy(); i++) nap(10);
		while (albmend_next(&seen, rel, sizeof rel)) {
			char was[600];

			n += !strcmp(rel, PART) ? 10 : 1;
			if (!albmend_was(seen - 1, was, sizeof was) || strcmp(was, PART)) _exit(202);
		}
		if (n / 10 + n % 10 != albmend_count()) _exit(201);
		/* Asked again in the same run, it is not tried again */
		before = runs();
		alb_count(g_card, SYS, 1, -1);
		albmend_go(g_card);
		for (int i = 0; how == TO_ITS_END && i < 3000 && albmend_busy(); i++) nap(10);
		if (how == TO_ITS_END && runs() != before && there(PART)) _exit(202);
		albmend_stop();
		_exit(n + (slow ? 100 : 0));
	}
	return waitpid(pid, &st, 0) == pid && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* What Album lists: whether there is one, and it */
static bool listed(alb_item **one)
{
	static alb_item *it;
	int n;

	free(it);
	it = NULL;
	n = alb_scan(g_card, SYS, 1, -1, NULL, &it);
	if (alb_count(g_card, SYS, 1, -1) != n) return false;
	if (one) *one = it;
	return n == 1;
}

static bool listed_as(alb_lost is)
{
	alb_item *it = NULL;

	return listed(&it) && it->lost == is && !strcmp(it->path, PART);
}

static int child(int (*what)(void))
{
	int st;
	pid_t pid = fork();

	if (!pid) _exit(what());
	return waitpid(pid, &st, 0) == pid && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int ended(void)
{
	int seen = 0, n = 0;
	char rel[600];

	for (int i = 0; i < 1000 && albmend_busy(); i++) nap(10);
	while (albmend_next(&seen, rel, sizeof rel)) n += !strcmp(rel, PART) ? 10 : 1;
	return n;
}

static int again_(void) { return albmend_again(g_card, PART) ? ended() : 99; }
static int again(void) { return child(again_); }

static int room_(void)
{
	char rel[600];
	int told = 0;

	for (int i = 0; i < 3; i++) {
		alb_count(g_card, SYS, 1, -1);
		albmend_go(g_card);
		if (ended()) return 99;
		while (albmend_full(rel, sizeof rel)) told += !strcmp(rel, PART);
	}
	if (runs() || truncate(on(LIST), 64) != 0) return 98;
	alb_count(g_card, SYS, 1, -1);
	albmend_go(g_card);
	return told * 10 + ended();
}
static int room(void) { return child(room_); }

static int hung_(void)
{
	double t0;

	alb_count(g_card, SYS, 1, -1);
	albmend_go(g_card);
	nap(200);
	if (!albmend_busy()) return 3;
	t0 = now_ms();
	albmend_stop();
	t0 = now_ms() - t0;
	/* And one that comes back is not in the way of the next */
	return t0 > 1500 && t0 < 3000 ? 0 : 1;
}
static bool hung(void) { return child(hung_) == 0; }

int main(void)
{
	char *const good = g_good;
	alb_item *it;
	int fd, n;

	setvbuf(stdout, NULL, _IOLBF, 0);
	snprintf(g_card, sizeof g_card, "%s/albummend-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
	if (!mkdtemp(g_card)) { perror("mkdtemp"); return 2; }
	mkdir(on("ZyperOS"), 0755);
	mkdir(on("Screenshots"), 0755);
	mkdir(on("Screenshots/SNES"), 0755);
	g_len = mp4_make(g_mp4, 34200, 900, false);
	put("good", g_mp4, g_len);
	memset(g_big, 0x5a, sizeof g_big);

	/* Whole, and the launcher waits for none of it */
	snprintf(good, sizeof g_good, "sleep 0.4; cat '%s' > \"$2\"; back 0", on("good"));
	zyrec(good);
	cut(g_big, sizeof g_big, true);
	n = start(TO_ITS_END);
	ck(n % 100 == 1, "a cut recording is made whole, gets its name, and is said once");
	ck(n < 100, "and the start of the launcher does not wait for it");
	ck(same(WHOLE, g_mp4, g_len) && !there(PART) && !there(LIST) && !there(LEFT), "with nothing beside it any more");

	/* What cannot be is tried once, keeps every byte, and is in Album */
	zyrec("back 4");
	cut(g_big, sizeof g_big, true);
	ck(listed_as(ALB_MENDING), "until it was tried, Album has it as one that waits");
	for (int i = 0; i < 4; i++) ck(start(TO_ITS_END) == (i ? 0 : 10), "one that cannot be made whole is said to be given up, once");
	ck(listed(&it) && it->lost == ALB_LOST && it->kind == ALB_VIDEO && !strcmp(it->path, PART) && !strncmp(alb_base(it), NAME, it->glen) &&
	   it->glen == 5 && it->when == shot_secs(2026, 12, 20, 12, 0, 0), "and Album has it, of its game and its time");
	ck(runs() == 1, "one that cannot be made whole is tried once, however often the launcher starts");
	ck(same(PART, g_big, sizeof g_big) && same(LIST, g_mp4, 64), "and has all its bytes, and its list");
	/* Try Again: one more, and there again after it */
	ck(again() == 10 && runs() == 2 && listed_as(ALB_LOST), "Try Again is one more try, and it stays in Album");
	zyrec(good);
	ck(again() == 1 && same(WHOLE, g_mp4, g_len) && !there(PART) && !there(LEFT) && !there(LIST), "or is whole after it");
	/* Delete, which alone takes it off the card */
	zyrec("back 4");
	cut(g_big, sizeof g_big, true);
	start(TO_ITS_END);
	ck(listed(&it) && alb_remove(NULL, g_card, it) && !there(PART) && !there(LIST) && !there(LEFT), "Delete takes it and what is beside it off the card");
	zyrec("back 1");
	cut(g_big, sizeof g_big, true);
	for (int i = 0; i < 3; i++) start(TO_ITS_END);
	ck(runs() == 1 && same(PART, g_big, sizeof g_big), "a large one is never deleted, also where zyrec says there is too little of it");
	cut(g_big, sizeof g_big, false);
	for (int i = 0; i < 2; i++) start(TO_ITS_END);
	ck(!runs() && same(PART, g_big, sizeof g_big), "nor one with no list");

	/* Nothing in it */
	for (int i = 0; i < 2; i++) {
		cut(g_big, 5000, !i);
		ck(start(TO_ITS_END) == 10 && start(TO_ITS_END) == 0 && same(PART, g_big, 5000) && listed_as(ALB_LOST),
		   i ? "a small one with no list is kept, and in Album" : "a small one is kept, and in Album, also where zyrec says that nothing is in it");
	}
	for (int i = 0; i < 6; i++) {
		static const char *const what[] = { "one with no byte in it is off the card", "and one of zeros", "and one with only what each begins with" };
		static unsigned char none[5000];

		memset(none, 0, sizeof none);
		if (i / 2 == 2) memcpy(none, g_mp4, 24);
		cut(none, i / 2 ? sizeof none : 0, i & 1);
		ck(start(TO_ITS_END) == 0 && !there(PART) && !there(LIST) && !there(LEFT) && !there(WHOLE), what[i / 2]);
	}
	/* The card fails to read it, once, at one read after the other */
	{
		static const unsigned char none[5000];
		int seen = 0, kept = 0, after = 0;

		setenv("ZYREC_READ_FAULT_AT", on("fault"), 1);
		for (int i = 1; i < 60; i++) {
			char k[16];

			cut(none, sizeof none, false);
			unlink(on("fault"));
			snprintf(k, sizeof k, "%d", i);
			setenv("ZYREC_READ_FAULT", k, 1);
			start(TO_ITS_END);
			unsetenv("ZYREC_READ_FAULT");
			if (!there("fault")) break;
			seen++;
			if (!there(PART)) continue;
			kept++;
			start(TO_ITS_END);
			after += !there(PART) && !there(LEFT);
		}
		unsetenv("ZYREC_READ_FAULT_AT");
		unlink(on("fault"));
		ck(seen && kept && after == kept, "what the card fails to read is kept, and looked at again");
	}
	cut(g_big, 5000, true);
	unlink(on(PART));
	put(LEFT, "1", 1);
	start(TO_ITS_END);
	ck(!there(LIST) && !there(LEFT), "and a list or a count with no recording");

	/* The name itself, made only where there is none */
	{
		const int dir = open(on(DIR_), O_RDONLY | O_DIRECTORY);

		cut(g_big, 5000, false);
		put(WHOLE, "mine", 4);
		errno = 0;
		ck(!recname_give(dir, strrchr(PART, '/') + 1, NAME) && errno == EEXIST && same(WHOLE, "mine", 4) && same(PART, g_big, 5000),
		   "no name is given over a file that has it");
		unlink(on(WHOLE));
		ck(recname_give(dir, strrchr(PART, '/') + 1, NAME) && same(WHOLE, g_big, 5000) && !there(PART), "and one that is free is");
		ck(!recname_give(dir, "none", "other") && !there(DIR_ "other"), "nor is a name left with nothing behind it");
		unlink(on(WHOLE));
		close(dir);
	}

	/* The power goes between its name's making and its getting it: with its
	 * list, and with none any more */
	for (int i = 0; i < 2; i++) {
		struct stat st;
		alb_item *one;

		zyrec(good);
		cut(i ? g_mp4 : g_big, i ? g_len : sizeof g_big, !i);
		setenv("ZYREC_CUT_AT_NAME", "1", 1);
		start(TO_ITS_END);
		unsetenv("ZYREC_CUT_AT_NAME");
		ck(stat(on(WHOLE), &st) == 0 && !st.st_size && same(PART, g_mp4, g_len), "a cut as it gets its name: the name is empty, and the recording there");
		ck(start(TO_ITS_END) == 1 && same(WHOLE, g_mp4, g_len) && !there(PART) && !there(LIST) && !there(LEFT) &&
		   listed(&one) && !one->lost && one->ms == 34200, "the next start has the one video, whole, and no second one");
	}

	/* Not now */
	{
		static const struct { const char *does, *what; int tries; } as[] = {
			{ "exit 2", "one the card could not be read of is tried three times in all", 3 },
			{ "kill -9 $$", "and one whose zyrec crashed", 3 },
			{ "back 3", "one somebody has is no try", 5 },
		};

		for (size_t i = 0; i < sizeof as / sizeof *as; i++) {
			zyrec(as[i].does);
			cut(g_big, sizeof g_big, true);
			for (int k = 0; k < 5; k++) start(TO_ITS_END);
			ck((as[i].tries == 5 ? runs() >= 5 : runs() == as[i].tries) && there(LEFT) == (as[i].tries != 5), as[i].what);
			ck(same(PART, g_big, sizeof g_big) && there(LIST), "and keeps its bytes");
			ck(listed_as(as[i].tries == 3 ? ALB_LOST : ALB_MENDING), "and is given up in Album after its last try, not before");
		}
	}
	zyrec(good);
	cut(g_big, sizeof g_big, true);
	put(LEFT, "2", 1);
	ck(start(TO_ITS_END) == 1 && !there(LEFT), "the third may be the one that does it");
	cut(g_big, sizeof g_big, true);
	fd = open(on(PART), O_RDWR);
	flock(fd, LOCK_EX);
	ck(start(TO_ITS_END) == 0 && !runs() && there(PART) && !there(LEFT), "one still being written is not touched");
	close(fd);

	/* The launcher goes in the middle of one */
	cut(g_big, sizeof g_big, true);
	ck(start(STOPPED) == 0 && runs() == 1 && there(PART) && there(LIST) && !there(LEFT), "ended with the launcher, it was no try");
	ck(start(TO_ITS_END) == 1, "and the next start does it");
	cut(g_big, sizeof g_big, true);
	ck(start(A_GAME) == 1 && runs() == 2 && same(WHOLE, g_mp4, g_len), "a game stops it, and the home goes on with it after");
	cut(g_big, sizeof g_big, true);
	start(KILLED);
	ck(there(LEFT) || there(WHOLE), "the handheld off in the middle of one: the try was counted before it began");
	nap(800);
	ck(start(TO_ITS_END) == 1 && same(WHOLE, g_mp4, g_len), "and the next start does it too");

	/* Where the count cannot be kept there is no try: it would never end */
	if (getuid() != 0) {
		cut(g_big, sizeof g_big, true);
		chmod(on("Screenshots/SNES"), 0555);
		start(TO_ITS_END);
		chmod(on("Screenshots/SNES"), 0755);
		ck(!runs() && same(PART, g_big, sizeof g_big) && !there(LEFT), "a card that takes no file has no try");
	}
	/* What is no try: a card pulled out of one, and a zyrec that never ran */
	if (getuid() != 0) {
		zyrec("chmod 0 \"$l\"; exit 2");
		cut(g_big, sizeof g_big, true);
		put(LEFT, "2", 1);
		ck(start(PULLED) == 1 && same(WHOLE, g_mp4, g_len), "a card pulled in the last try gives it back, and the next is whole");
	}
	put("ZyperOS/zyrec", "#!/none/such\n", 13);
	chmod(on("ZyperOS/zyrec"), 0755);
	cut(g_big, sizeof g_big, true);
	for (int i = 0; i < 5; i++) start(TO_ITS_END);
	ck(there(PART) && !there(LEFT) && listed_as(ALB_MENDING), "a zyrec that cannot be started is no try");

	/* A full card: nothing tried, said once, and on with it when there is room */
	zyrec(good);
	cut(g_big, sizeof g_big, true);
	/* 8 TiB: ext4 takes no file of 16 */
	ck(truncate(on(LIST), (off_t)1 << 43) == 0, "a list too long for any card");
	n = room();
	ck(n == 11, "with no room it waits, says so once, and goes on when there is some");
	ck(!there(LEFT) && same(WHOLE, g_mp4, g_len), "and none of it was a try");

	/* A card that answers nothing: a game waits two seconds, no more */
	cut(g_big, sizeof g_big, true);
	unlink(on(PART));
	mkfifo(on(PART), 0600);
	ck(hung(), "a game's start waits two seconds for a card that does not answer, and no longer");
	unlink(on(PART));
	unlink(on("ZyperOS/zyrec"));
	cut(g_big, sizeof g_big, true);
	start(TO_ITS_END);
	ck(there(PART) && there(LIST) && !there(LEFT), "with no zyrec to finish it, it waits");

	/* The power went between the file's end and its name */
	cut(g_mp4, g_len, false);
	ck(start(TO_ITS_END) == 1 && same(WHOLE, g_mp4, g_len) && !there(PART), "a whole recording that had no name yet gets it");
	cut(g_mp4, g_len, false);
	put(WHOLE, "mine", 4);
	ck(start(TO_ITS_END) == 1 && same(WHOLE, "mine", 4) && !there(PART) &&
	   same(DIR_ "Kirby 2026-12-20 12.00.01.mp4", g_mp4, g_len), "and beside a file that has the name, a second later");

	card_rm();
	printf("albummend: %d checks, %d failed\n", checks, failures);
	return failures ? 1 : 0;
}

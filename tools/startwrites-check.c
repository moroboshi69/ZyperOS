/* The start's writes, after the first frame (src/startwrites.h): each case in a process of its own, since the
 * list is one a launcher. A "slow card" is a write that waits on a gate the test opens. */
#include "../src/startwrites.h"
#include "../src/playrec.h"

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int order[16], norder;
static pthread_t ran_on[16];
static volatile int gate_open;

static void note(int id) { ran_on[norder] = pthread_self(); order[norder++] = id; }
static void w1(void) { note(1); }
static void w2(void) { note(2); }
static void w3(void) { note(3); }
static void slow(void) { while (!gate_open) usleep(2000); note(9); }

static int in_child(int (*f)(void))
{
	pid_t p = fork();
	int st = -1;

	if (p == 0) _exit(f());
	alarm(20);
	if (p < 0 || waitpid(p, &st, 0) != p) return 99;
	return WIFEXITED(st) ? WEXITSTATUS(st) : 98;
}

/* Nothing runs before the first frame; then all, in order, on another thread */
static int c_order(void)
{
	pthread_t me = pthread_self();

	if (!startwrites_add("one", w1) || !startwrites_add("two", w2) || !startwrites_add("three", w3)) return 1;
	usleep(50000);
	if (norder != 0) return 2;                 /* nothing before the first frame */
	if (startwrites_done()) return 3;          /* and the list is not done */
	startwrites_go();
	startwrites_wait_all();
	if (norder != 3 || order[0] != 1 || order[1] != 2 || order[2] != 3) return 4;
	if (pthread_equal(ran_on[0], me)) return 5; /* not on the launcher's thread */
	if (!startwrites_done()) return 6;
	startwrites_go();                          /* a second go does nothing */
	startwrites_wait_all();
	if (norder != 3) return 7;
	return 0;
}

/* A card that answers a write after seconds: the caller of go comes back at once, the home can draw */
static int c_slow(void)
{
	startwrites_add("slow", slow);
	startwrites_add("two", w2);
	startwrites_go();
	usleep(100000);
	if (norder != 0 || startwrites_done()) return 1;   /* go did not wait, and nothing passed the slow write */
	gate_open = 1;
	if (startwrites_wait_all() > 5000) return 2;
	if (norder != 2 || order[0] != 9 || order[1] != 2) return 3;
	return 0;
}

/* The power-off, or the launcher's end, before any first frame: the list still reaches the card */
static int c_no_frame(void)
{
	startwrites_add("one", w1);
	startwrites_add("two", w2);
	startwrites_wait_all();
	return norder == 2 && order[0] == 1 && order[1] == 2 && startwrites_done() ? 0 : 1;
}

/* No write at all: nothing waits, nothing starts */
static int c_empty(void)
{
	if (!startwrites_done()) return 1;
	startwrites_go();
	if (!startwrites_done() || startwrites_wait_all() > 1000) return 2;
	return 0;
}

/* A write that comes after the list began (the home's own, after a game that came first): the thread takes it,
 * behind a slow one or on a thread of its own, and its caller is not held */
static int c_after(void)
{
	pthread_t me = pthread_self();

	startwrites_add("slow", slow);
	startwrites_go();
	if (!startwrites_add("two", w2)) return 1;
	usleep(50000);
	if (norder != 0 || startwrites_done()) return 2;
	gate_open = 1;
	for (int i = 0; i < 1000 && !startwrites_done(); i++) usleep(5000);
	if (norder != 2 || order[0] != 9 || order[1] != 2) return 3;
	gate_open = 0;                                 /* the list came to its end: once more */
	if (!startwrites_add("slow", slow) || !startwrites_add("three", w3)) return 4;
	usleep(50000);
	if (norder != 2 || startwrites_done()) return 5;
	gate_open = 1;
	startwrites_wait_all();
	if (norder != 4 || order[2] != 9 || order[3] != 3 || !startwrites_done()) return 6;
	for (int i = 0; i < 4; i++)
		if (pthread_equal(ran_on[i], me)) return 7;
	return 0;
}

/* A write beyond the list's size, or after an end waited for the list, runs at once, as before this list */
static int c_late(void)
{
	pthread_t me = pthread_self();
	int i;

	for (i = 0; i < STARTWRITES_MAX; i++)
		if (!startwrites_add("fill", w1)) return 1;
	if (startwrites_add("over", w2)) return 2;            /* over the size: not kept... */
	if (norder != 1 || order[0] != 2 || !pthread_equal(ran_on[0], me)) return 3;   /* ...and done here, now */
	startwrites_go();
	startwrites_wait_all();
	if (startwrites_add("after", w3)) return 4;
	if (order[norder - 1] != 3) return 5;
	return 0;
}

/* The "playing" record's file (src/playrec.h): a removal that waits never touches a record written after it */
static char rec[256];
static int rec_is(const char *want)
{
	char got[256] = "";
	FILE *f = fopen(rec, "r");
	size_t n;

	if (!f) return want == NULL;
	n = fread(got, 1, sizeof got - 1, f);
	got[n] = 0;
	fclose(f);
	return want && !strcmp(got, want);
}
static void rec_put(const char *text)
{
	FILE *f = fopen(rec, "w");

	if (f) { fputs(text, f); fclose(f); }
}
static void rec_dir(void)
{
	char dir[] = "/tmp/playrec-check.XXXXXX";

	if (!mkdtemp(dir)) _exit(90);
	snprintf(rec, sizeof rec, "%s/.playing", dir);
}

/* A stale record's removal waits; a game starts; the list runs: the record is the game's */
static int c_rec_new(void)
{
	rec_dir();
	rec_put("GBA\nold.gba\n");
	playrec_stale(rec);
	if (!playrec_stale_waits() || !rec_is("GBA\nold.gba\n")) return 1;   /* not removed yet */
	startwrites_add("the stale playing record", playrec_stale_go);
	if (!playrec_write(rec, "NES", "new.nes")) return 2;
	if (playrec_stale_waits()) return 3;                                  /* called off */
	startwrites_wait_all();
	return rec_is("NES\nnew.nes\n") ? 0 : 4;
}

/* ...the card refuses the new record (here one for a folder that is not there): the old one is still stale, and the list removes it; nothing marks it "off" */
static int c_rec_refused(void)
{
	char dir[256], sub[300];

	rec_dir();
	rec_put("GBA\nold.gba\n");
	playrec_stale(rec);
	startwrites_add("the stale playing record", playrec_stale_go);
	snprintf(dir, sizeof dir, "%s", rec);
	*strrchr(dir, '/') = 0;
	snprintf(sub, sizeof sub, "%s/none/.playing", dir);
	if (playrec_write(sub, "NES", "new.nes")) return 1;                   /* a folder that is not there refuses */
	if (!playrec_stale_waits()) return 2;                                 /* the old one's removal still waits */
	playrec_mark_clean(rec);
	return rec_is(NULL) && !playrec_stale_waits() ? 0 : 3;
}

/* ...with no game started, the list removes it */
static int c_rec_gone(void)
{
	rec_dir();
	rec_put("GBA\nold.gba\n");
	playrec_stale(rec);
	startwrites_add("the stale playing record", playrec_stale_go);
	startwrites_go();
	startwrites_wait_all();
	return rec_is(NULL) && !playrec_stale_waits() ? 0 : 1;
}

/* ...and a power-off before the list ran (the charging screen's path) never marks the stale record "off" */
static int c_rec_mark(void)
{
	rec_dir();
	rec_put("GBA\nold.gba\n");
	playrec_stale(rec);
	startwrites_add("the stale playing record", playrec_stale_go);
	playrec_mark_clean(rec);
	if (!rec_is(NULL)) return 1;                 /* gone, not marked */
	startwrites_wait_all();
	if (!rec_is(NULL)) return 2;
	/* A record that is not stale is marked as ever, and no record makes none */
	playrec_mark_clean(rec);
	if (!rec_is(NULL)) return 3;
	playrec_write(rec, "NES", "new.nes");
	playrec_mark_clean(rec);
	return rec_is("NES\nnew.nes\noff\n") ? 0 : 4;
}

/* A plain removal calls the waiting one off too: a record written after it stays */
static int c_rec_clear(void)
{
	rec_dir();
	rec_put("GBA\nold.gba\n");
	playrec_stale(rec);
	startwrites_add("the stale playing record", playrec_stale_go);
	playrec_clear(rec);
	if (!rec_is(NULL) || playrec_stale_waits()) return 1;
	playrec_write(rec, "NES", "new.nes");
	startwrites_wait_all();
	return rec_is("NES\nnew.nes\n") ? 0 : 2;
}

int main(void)
{
	static const struct { const char *what; int (*f)(void); } cases[] = {
		{ "a stale record's removal waits, a game starts, the list runs: the record is the game's", c_rec_new },
		{ "a new record that the card refuses leaves the stale one's removal waiting", c_rec_refused },
		{ "a stale record's removal with no game started: the list removes it", c_rec_gone },
		{ "a power-off before the list ran removes a stale record and never marks it off", c_rec_mark },
		{ "a plain removal calls the waiting one off: a record written after it stays", c_rec_clear },
		{ "nothing before the first frame, then all in order on another thread, once", c_order },
		{ "a write the card answers late does not hold the caller, and the order holds", c_slow },
		{ "an end or a power-off before any first frame still writes the list", c_no_frame },
		{ "an empty list waits for nothing", c_empty },
		{ "a write after the list began goes on its thread too, and holds nobody", c_after },
		{ "a write over the list's size, or after an end waited for it, runs at once", c_late },
	};
	int fails = 0;

	for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
		int r = in_child(cases[i].f);

		if (r) { printf("  FAIL %s (step %d)\n", cases[i].what, r); fails++; }
	}
	if (fails) { printf("FAIL: %d of the start's writes\n", fails); return 1; }
	puts("ok: the start's writes wait for the first frame and reach the card");
	return 0;
}

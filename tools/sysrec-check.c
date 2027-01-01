/* SPDX-License-Identifier: GPL-3.0-only */
/* A recording of the whole system as the launcher has it (src/sysrec.h):
 * make check-sysrec.
 *
 *     sysrec-check FOLDER     its bin/ has zycap (tools/zycap-fake.c) and zyrec */
#include "capsay.h"
#include "sysrec.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails;

static void ck(bool ok, const char *what, const sysrec *r)
{
	printf("  %s %s", ok ? "ok  " : "FAIL", what);
	if (!ok && r) printf(": state %d, %ld ms, saved %d, full %d, cut %d, %s, %s", r->state, r->ms, r->saved, r->full, r->cut, r->path, r->why);
	printf("\n");
	fails += !ok;
}

static void nap(int ms) { nanosleep(&(struct timespec){ ms / 1000, ms % 1000 * 1000000l }, NULL); }

/* Looked at ten times a second, as a frame loop would, until `state`, for
 * `ms` at the most */
static sysrec until(sysrec_state state, long least, int ms)
{
	sysrec r;

	for (;;) {
		sysrec_look(&r);
		if ((r.state == state && r.ms >= least) || (r.state == SYSREC_ENDED) || ms <= 0) return r;
		nap(100);
		ms -= 100;
	}
}

int main(int argc, char **argv)
{
	static char bin[420], a[440], b[440], c[440], d[440], e[440], cap[440], door[440], cmd[600];
	/* The room is realpath's own to make: it takes up to PATH_MAX, 4096 on Linux */
	const char *const dir = argc == 2 ? realpath(argv[1], NULL) : NULL;
	sysrec r;
	pid_t pid;
	int st;

	if (!dir) return 2;
	signal(SIGPIPE, SIG_IGN);
	setvbuf(stdout, NULL, _IOLBF, 0);
	snprintf(bin, sizeof bin, "%s/bin", dir);
	snprintf(a, sizeof a, "%s/a.mp4", dir);
	snprintf(b, sizeof b, "%s/b.mp4", dir);
	/* Each its own: no recording takes a name that a file has */
	snprintf(c, sizeof c, "%s/c.mp4", dir);
	snprintf(d, sizeof d, "%s/d.mp4", dir);
	snprintf(e, sizeof e, "%s/e.mp4", dir);
	/* A socket's name is short: the folder as it was given */
	snprintf(cap, sizeof cap, "%s/c", argv[1]);
	snprintf(door, sizeof door, "%s/r", argv[1]);
	sysrec_at(cap, door, "/nowhere");

	sysrec_look(&r);
	ck(r.state == SYSREC_NONE, "none runs", &r);
	ck(sysrec_start(bin, a, 30), "one starts", NULL);
	sysrec_look(&r);
	ck(r.state == SYSREC_ON && !strcmp(r.path, a), "and is on from then", &r);
	ck(!sysrec_start(bin, b, 30), "a second one does not", NULL);
	r = until(SYSREC_ON, 1500, 8000);
	ck(r.state == SYSREC_ON && r.ms >= 1500 && !strcmp(r.path, a), "it runs", &r);
	sysrec_stop();
	r = until(SYSREC_ENDED, 0, 5000);
	ck(r.state == SYSREC_ENDED && r.saved && !r.full && r.ms > 1200 && !strcmp(r.path, a) && access(a, F_OK) == 0, "stopped, it is saved", &r);
	sysrec_look(&r);
	ck(r.state == SYSREC_NONE, "which is said once", &r);

	/* The launcher goes, for a port */
	if (!(pid = fork())) {
		sysrec_start(bin, b, 30);
		until(SYSREC_ON, 600, 8000);
		_exit(0);
	}
	waitpid(pid, &st, 0);
	nap(500);
	sysrec_look(&r);
	r = until(SYSREC_ON, 1, 1000);
	ck(r.state == SYSREC_ON && r.ms > 900 && !strcmp(r.path, b), "the one who started it gone, the next finds it, and how long it has run", &r);
	ck(!sysrec_start(bin, a, 30), "and starts no other", NULL);
	if (!(pid = fork())) {
		sysrec_stop();
		_exit(0);
	}
	waitpid(pid, &st, 0);
	r = until(SYSREC_ENDED, 0, 5000);
	ck(r.state == SYSREC_ENDED && r.saved && access(b, F_OK) == 0, "stopped by another, it hears so", &r);

	if (!(pid = fork())) {
		sysrec_start(bin, c, 30);
		until(SYSREC_ON, 600, 8000);
		sysrec_stop();
		_exit(0);
	}
	waitpid(pid, &st, 0);
	nap(1500);
	sysrec_look(&r);
	ck(r.state == SYSREC_ENDED && r.saved && !strcmp(r.path, c), "ended with nobody there: the next is told", &r);

	sysrec_start(bin, d, 30);
	until(SYSREC_ON, 2500, 8000);
	snprintf(cmd, sizeof cmd, "pkill -9 -f '%s/zyrec --capture'", bin);
	(void)!system(cmd);
	r = until(SYSREC_ENDED, 0, 3000);
	ck(r.state == SYSREC_ENDED && !r.saved && r.cut && !strcmp(r.path, d), "crashed: said, and that there is something of it", &r);

	/* Stopped before it is at its door */
	unlink(a);
	nap(200);                   /* the one killed lets go of its door */
	ck(sysrec_start(bin, a, 30), "the next starts", NULL);
	sysrec_stop();
	r = until(SYSREC_ENDED, 0, 8000);
	ck(r.state == SYSREC_ENDED && (r.saved ? access(a, F_OK) == 0 : r.why[0] != 0), "stopped at once: it ends, with a word", &r);

	/* A game that has the GPU full: who started it hears of the size, and
	 * who comes later does */
	nap(3500);                  /* the capture without it has gone */
	setenv("ZYCAP_FAKE_BUSY", "9", 1);
	if (!(pid = fork())) {
		sysrec_start(bin, e, 30);
		/* The launcher's word: with none it is the card, and no GPU is waited for */
		capsay_at(cap);
		for (int i = 0; i < 300 && !capsay_open("the check"); i++) nap(10);
		capsay_clear();
		r = until(SYSREC_ON, 1500, 8000);
		_exit(r.half && !r.hidden ? 0 : 1);
	}
	waitpid(pid, &st, 0);
	unsetenv("ZYCAP_FAKE_BUSY");
	ck(WIFEXITED(st) && !WEXITSTATUS(st), "one beside a full GPU is half the size, and is said to be, and shows", NULL);
	sysrec_look(&r);
	r = until(SYSREC_ON, 1, 1000);
	ck(r.half, "to the next one too", &r);
	ck(!sysrec_fewer(&r, 1000), "not said while the pill has its first words", NULL);
	ck(!sysrec_fewer(&r, 60000), "nor of one found long under way", NULL);
	{
		sysrec whole = r;

		whole.half = false;
		ck(!sysrec_fewer(&whole, 3500), "nor of one at its full size", NULL);
	}
	ck(sysrec_fewer(&r, 3500) && !sysrec_fewer(&r, 3600), "and in between it is said, once", NULL);
	/* Its screen went with it, and none there is the card */
	for (int i = 0; i < 100 && !r.hidden; i++) {
		nap(20);
		sysrec_look(&r);
	}
	ck(r.state == SYSREC_ON && r.hidden, "with no screen it is the card, and is said to be", &r);
	sysrec_stop();
	r = until(SYSREC_ENDED, 0, 5000);
	ck(r.saved, "and is saved", &r);

	/* The card's room is the player's: with less than that left there is none */
	nap(100);
	unlink(a);
	setenv("ZYPEROS_REC_MIN_FREE", "9000000000000000000", 1);
	ck(sysrec_start(bin, a, 30), "one starts on a card that is full", NULL);
	r = until(SYSREC_ENDED, 0, 8000);
	unsetenv("ZYPEROS_REC_MIN_FREE");
	ck(r.state == SYSREC_ENDED && !r.saved && r.full && !r.cut && access(a, F_OK) != 0, "it ends at once, for the room, and leaves no file", &r);

	/* The card took no end of it: what there is waits for the Album */
	nap(100);
	snprintf(cmd, sizeof cmd, "%s.last", door);
	for (int i = 0; i < 2; i++) {
		static char part[460];
		FILE *f;

		snprintf(part, sizeof part, "%s/.a.mp4.part", dir);
		if (i) unlink(part);
		else if ((f = fopen(part, "w"))) fclose(f);
		if ((f = fopen(cmd, "w"))) {
			fprintf(f, "FAILED\twhy=write\tfull=0\tbig=0\tpath=%s\n", a);
			fclose(f);
		}
		sysrec_look(&r);
		ck(r.state == SYSREC_ENDED && !r.saved && r.cut == !i && !strcmp(r.why, "write"),
		   i ? "with nothing left it failed" : "not saved, and its part is there: that is said, not that it failed", &r);
	}
	ck(!sysrec_start("/nowhere", a, 30), "no such program: it does not start", NULL);
	sysrec_look(&r);
	ck(r.state == SYSREC_NONE, "and none is said to run", &r);
	printf(fails ? "%d FAILED\n" : "all ok\n", fails);
	return fails != 0;
}

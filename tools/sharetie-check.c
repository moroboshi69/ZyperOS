/* SPDX-License-Identifier: GPL-3.0-only */
/* src/sharetie.h with real pipes and a clock of its own: who holds a share,
 * the time between two holders, and every way that ends it. */
#include <signal.h>
#include <stdio.h>

#include "../src/sharetie.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static const char PATH[] = "/tmp/sharetie-check.tie";
static sharetie T;
static int64_t now;

static bool turn(int64_t ms)
{
	struct pollfd p = { T.fd, POLLIN, 0 };

	now += ms;
	poll(&p, 1, 0);
	return sharetie_turn(&T, p.revents, now);
}

/* A share that the launcher holds; its end */
static int start(void)
{
	int fd[2];

	sharetie_end(&T);
	CHECK(pipe(fd) == 0 && fcntl(fd[0], F_SETFL, O_NONBLOCK) == 0);
	T = (sharetie){ .fd = fd[0], .path = PATH, .by = TIE_HELD };
	CHECK(turn(0) && turn(3600000));
	CHECK(sharetie_hold(PATH, TIE_HOME) == SHARETIE_NONE);       /* nothing to take while it is held */
	return fd[1];
}

/* ...handed over, and the launcher gone */
static void hand(int us)
{
	CHECK(sharetie_say(us, TIE_HAND));
	close(us);
	CHECK(turn(10) && T.by == TIE_BETWEEN && turn(10));
}

/* Whether poll says that a named pipe's last writer is gone. Linux does, and
 * src/sharetie.h goes by it; macOS says nothing, and only a read finds it out.
 * Asked on a Mac alone: a Linux that says nothing is a fault to see. */
#ifdef __APPLE__
static bool poll_says_gone(void)
{
	char probe[64];
	struct pollfd p = { -1, POLLIN, 0 };
	int w;

	snprintf(probe, sizeof probe, "/tmp/sharetie-check.probe.%ld", (long)getpid());
	unlink(probe);
	if (mkfifo(probe, 0600) != 0) return true;
	p.fd = open(probe, O_RDONLY | O_NONBLOCK);
	w = open(probe, O_WRONLY | O_NONBLOCK);
	unlink(probe);
	if (w >= 0) close(w);
	poll(&p, 1, 0);
	if (p.fd >= 0) close(p.fd);
	return p.revents != 0;
}
#else
static bool poll_says_gone(void) { return true; }
#endif

int main(void)
{
	int us, port, home;

	if (!poll_says_gone()) {
		printf("sharetie-check: NOT CHECKED here: poll says nothing when a named pipe's writer goes. Linux checks it\n");
		return 0;
	}

	/* The launcher goes with no word: the end, as ever. So is any word but the one. */
	us = start(); close(us); CHECK(!turn(1));
	for (const char *w = "PLNYx"; *w; w++) { us = start(); sharetie_say(us, *w); CHECK(!turn(1)); close(us); }

	/* Handed over and nobody comes: it waits its time and ends */
	us = start(); hand(us);
	CHECK(turn(TIE_MS - 100) && !turn(200));

	/* A port, long, and back home; and another after it */
	us = start(); hand(us);
	for (int i = 0; i < 2; i++) {
		port = sharetie_hold(PATH, TIE_PORT);
		CHECK(port >= 0 && turn(1) && T.by == TIE_LENT && turn(3600000) && sharetie_held(port));
		CHECK(!T.blind && sharetie_say(port, TIE_BLIND) && turn(1) && T.blind);
		CHECK(sharetie_say(port, TIE_SEES) && turn(1) && !T.blind);
		CHECK(sharetie_say(port, TIE_BLIND) && turn(1) && T.blind);
		close(port);
		CHECK(turn(1) && T.by == TIE_BETWEEN && !T.blind);
		CHECK(turn(TIE_MS - 1000));
		home = sharetie_hold(PATH, TIE_HOME);
		CHECK(home >= 0 && turn(1) && T.by == TIE_HELD && turn(3600000));
		if (!i) hand(home);
	}
	/* That launcher crashes: at once, as the first one's */
	close(home);
	CHECK(!turn(1));

	/* The port's holder crashes and nobody comes back */
	us = start(); hand(us);
	port = sharetie_hold(PATH, TIE_PORT);
	CHECK(turn(1));
	close(port);
	CHECK(turn(TIE_MS / 2) && turn(TIE_MS - 100) && !turn(200));

	/* One that opens it and says nothing holds nothing, and gives it no more time */
	us = start(); hand(us);
	port = open(PATH, O_WRONLY | O_NONBLOCK);
	CHECK(port >= 0 && turn(TIE_MS / 2));
	close(port);
	CHECK(turn(1) && turn(TIE_MS / 2 - 200) && !turn(400));

	/* A word that is not its to say ends it: a port that hands over, one that sees before it holds */
	us = start(); hand(us);
	port = sharetie_hold(PATH, TIE_PORT); sharetie_say(port, TIE_HAND);
	CHECK(!turn(1)); close(port);
	us = start(); hand(us);
	port = open(PATH, O_WRONLY | O_NONBLOCK); sharetie_say(port, TIE_BLIND);
	CHECK(!turn(1)); close(port);

	/* Two that come at once: the one that opened the pipe before this one holds nothing, and sees it */
	us = start(); hand(us);
	port = sharetie_hold(PATH, TIE_PORT);
	CHECK(turn(1));
	{
		const int late = open(PATH, O_WRONLY | O_NONBLOCK);

		close(port);
		CHECK(turn(1));                         /* it still has a holder, who said nothing */
		close(late);
		CHECK(turn(1) && T.by == TIE_BETWEEN);
	}
	/* Its sender is there and does not listen yet */
	CHECK(mkfifo("/tmp/sharetie-check.two", 0600) == 0 && sharetie_hold("/tmp/sharetie-check.two", TIE_HOME) == SHARETIE_WAITS);
	unlink("/tmp/sharetie-check.two");

	/* The sender ends: its holder sees it, and the name is gone */
	us = start(); hand(us);
	port = sharetie_hold(PATH, TIE_PORT);
	CHECK(turn(1) && sharetie_held(port));
	sharetie_end(&T);
	CHECK(!sharetie_held(port) && access(PATH, F_OK) != 0 && sharetie_hold(PATH, TIE_HOME) < 0);
	close(port);

	/* A file in the name's place is not written into, nor what a link leads to */
	{
		const int f = open(PATH, O_CREAT | O_WRONLY | O_EXCL, 0600);

		close(f);
		CHECK(sharetie_hold(PATH, TIE_HOME) < 0);
		unlink(PATH);
		CHECK(symlink("/dev/null", PATH) == 0 && sharetie_hold(PATH, TIE_HOME) < 0);
		us = start();
		hand(us);                               /* and the sender puts its own there */
		port = sharetie_hold(PATH, TIE_PORT);
		CHECK(port >= 0 && turn(1) && T.by == TIE_LENT);
		close(port);
	}
	sharetie_end(&T);
	if (fails) { printf("sharetie-check: %d failed\n", fails); return 1; }
	printf("sharetie-check: ok\n");
	return 0;
}

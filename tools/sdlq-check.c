/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SDL's queue as a poll and a flush of the launcher on a computer read it
 * (src/device/sdlq.h). A poll takes what waited as it began and no more,
 * though each event it takes brings the next one, as an answer to tools/desk
 * lets it ask again: what the screen does between two polls, it does between
 * two commands. And SDL's own mark, which a wait that ran out and a loop of
 * SDL_PollEvent left before its end leave in the queue, hides nothing that
 * comes after it from either.
 *
 *     make check-menu-twice */
#define SDL_MAIN_HANDLED
#include "device/sdlq.h"
#include <stdio.h>

#define MANY 1000      /* a poll with no end stops here */

static int checks, fails;
static Uint32 ours;

static void ck(bool ok, const char *what)
{
	checks++;
	if (!ok) { fails++; printf("  FAIL %s\n", what); }
}

/* The computer's own events (a sound card, a keyboard's map) stay out */
static int SDLCALL only_ours(void *ctx, SDL_Event *e)
{
	(void)ctx;
	return e->type == ours || e->type == SDL_POLLSENTINEL;
}

static void put(int n)
{
	SDL_Event e;

	SDL_zero(e);
	e.type = ours;
	e.user.code = n;
	if (SDL_PushEvent(&e) != 1) ck(false, "an event goes into the queue");
}

/* A poll as plat_input_poll's: how many it took, each in its order from
 * `first` on. With `more`, each one taken puts the next into the queue. */
static int poll_all(int first, bool more)
{
	SDL_Event e;
	int took = 0;

	for (int n = sdlq_waiting(); n > 0 && took < MANY && sdlq_next(&e); n--) {
		if (e.type != ours || e.user.code != first + took) return -1;
		took++;
		if (more) put(first + 1);
	}
	return took;
}

int main(void)
{
	SDL_Event e;
	int i;

	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_EVENTS) != 0) {
		printf("sdlq-check: no SDL events (%s)\n", SDL_GetError());
		return 1;
	}
	ours = SDL_RegisterEvents(1);
	SDL_SetEventFilter(only_ours, NULL);
	while (sdlq_next(&e)) { }

	/* One client, which asks again as it is answered */
	put(0);
	ck(poll_all(0, true) == 1, "one command a poll, though its answer brings the next");
	ck(poll_all(1, true) == 1, "...and the next one is the next poll's");
	ck(poll_all(2, false) == 1 && sdlq_waiting() == 0, "...to the last");

	/* All that waited is one poll's */
	for (i = 0; i < 50; i++) put(i);
	ck(poll_all(0, false) == 50 && sdlq_waiting() == 0, "what waited together is taken together, in order");

	/* A wait that ran out leaves SDL's mark */
	ck(SDL_WaitEventTimeout(NULL, 1) == 0, "a wait runs out");
	put(0);
	put(1);
	ck(sdlq_waiting() == 2, "its mark is not counted");
	ck(poll_all(0, false) == 2, "and a poll passes it: what came after it is taken");

	/* So does a loop of SDL_PollEvent left before its end */
	put(0);
	put(1);
	ck(SDL_PollEvent(&e) == 1 && e.user.code == 0, "a loop of SDL_PollEvent begins, and is left");
	put(2);
	ck(sdlq_waiting() == 2 && poll_all(1, false) == 2, "a poll takes the rest and what came after the loop's mark");
	put(0);
	put(1);
	ck(SDL_PollEvent(&e) == 1, "a loop is left again");
	put(2);
	for (i = 0; sdlq_next(&e); i++) { }
	ck(i == 2 && sdlq_waiting() == 0, "a flush leaves nothing");

	SDL_Quit();
	printf("sdlq-check: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}

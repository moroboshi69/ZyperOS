/* SPDX-License-Identifier: GPL-3.0-only */
/* The card that names the next episode (src/nextcard.h): up for the last 20
 * seconds alone, its seconds counted down to 1; hidden, hidden to the end,
 * and back after a seek before them or on another video; none with nothing
 * after, no length, or a video hardly longer than the card. */
#include <stdio.h>

#include "../src/nextcard.h"

static int fails;

#define CHECK(cond, ...) do { \
	if (!(cond)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
	               fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } \
} while (0)

int main(void)
{
	nextcard c;

	nc_reset(&c);
	CHECK(!nc_see(&c, 0, 100, 1400, true) && !nc_hide(&c), "a card in the middle of a video");
	CHECK(!nc_see(&c, 0, 1379.9, 1400, true), "up before the last 20 seconds");
	CHECK(nc_see(&c, 0, 1380, 1400, true) && c.left == 20, "20 s before the end: %d", c.left);
	CHECK(nc_see(&c, 0, 1387.5, 1400, true) && c.left == 13, "12.5 s before the end: %d", c.left);
	CHECK(nc_see(&c, 0, 1399.9, 1400, true) && c.left == 1 && nc_see(&c, 0, 1400.2, 1400, true) && c.left == 1,
	      "the last second: %d", c.left);

	/* Hidden to the end; a seek back takes it back */
	CHECK(nc_see(&c, 0, 1390, 1400, true) && nc_hide(&c) && c.hidden && !nc_hide(&c), "B hides it once");
	CHECK(!nc_see(&c, 0, 1395, 1400, true) && c.hidden, "hidden: up again");
	CHECK(!nc_see(&c, 0, 1300, 1400, true) && !c.hidden && nc_see(&c, 0, 1385, 1400, true), "not back after a seek");
	/* The lock, or a page over the player, is no answer: hidden still, and
	 * one that was up comes up again */
	CHECK(nc_hide(&c), "B again");
	nc_away(&c);
	CHECK(!nc_see(&c, 0, 1390, 1400, true) && c.hidden, "hidden, and back from the lock: up again");
	CHECK(!nc_see(&c, 0, 1300, 1400, true) && nc_see(&c, 0, 1385, 1400, true), "not back after a seek");
	nc_away(&c);
	CHECK(!c.hidden && nc_see(&c, 0, 1386, 1400, true) && c.left == 14, "up, and gone after the lock");
	/* ...and so does the next video */
	nc_hide(&c);
	CHECK(!nc_see(&c, 1, 0, 0, true) && !c.hidden && nc_see(&c, 1, 1385, 1400, true), "another video: still hidden");

	CHECK(!nc_see(&c, 1, 1385, 1400, false) && !nc_hide(&c), "a card with nothing after");
	CHECK(!nc_see(&c, 2, 500, 0, true), "a card with no length known");
	CHECK(!nc_see(&c, 3, 25, 39, true) && nc_see(&c, 3, 25, 40, true), "a video hardly longer than the card");
	if (fails) { fprintf(stderr, "nextcard-check: %d failed\n", fails); return 1; }
	printf("nextcard-check: up for the last 20 seconds, counted to 1, hidden to the end, back after a seek or on another "
	       "video, none with nothing after\n");
	return 0;
}

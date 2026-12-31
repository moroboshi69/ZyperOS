/* SPDX-License-Identifier: GPL-3.0-only */
/* check-vidwatch: what is watched, what comes next, Continue Watching's rows
 * and the too-big mark (src/vidwatch.h). */
#include <stdio.h>
#include <string.h>

#include "../src/vidwatch.h"

static int fails;

static void check(bool ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

int main(void)
{
	vw_state s[4] = { { 0 } }, one = { 0 }, back = { 0 };
	vw_row r[3] = { { 0 } };
	char val[32];

	printf("watched\n");
	check(!vw_into_the_end(1000, 1320), "in the middle: not watched");
	check(vw_into_the_end(1261, 1320), "into the last minute: watched");
	check(!vw_into_the_end(30, 80), "a clip of 80 s has no last minute: its end counts");
	check(!vw_into_the_end(5000, 0), "no length known: not watched");
	check(!vw_into_the_end(5000, 1320), "a place past the end is another file's: not watched");

	printf("the next episode\n");
	check(vw_next(s, 4) == 0 && vw_last(s, 4) == -1, "a show never touched: its first");
	s[0] = (vw_state){ 300, false, 1 };
	check(vw_next(s, 4) == 0, "one started: it");
	s[0] = (vw_state){ 0, true, 2 };
	check(vw_next(s, 4) == 1, "one watched: the one after it");
	s[2] = (vw_state){ 0, true, 3 };
	check(vw_next(s, 4) == 3 && vw_watched(s, 4) == 2, "one watched out of order: the one after that");
	s[0].at = 500; s[0].turn = 4;
	check(vw_next(s, 4) == 0, "a watched one started again: it");
	s[0].at = 0;
	s[3] = (vw_state){ 0, true, 5 };
	check(vw_next(s, 4) == -1, "its last watched: none");
	{
		vw_state old[3] = { { 70, false, 0 }, { 0 }, { 200, false, 0 } };

		check(vw_next(old, 3) == 2, "places kept before turns were: the last of them");
	}

	{
		/* By hand: watched, with no turn (src/vidstate.c) */
		vw_state m[6] = { { 0 } };

		m[0] = (vw_state){ 0, true, 1 };
		m[4] = (vw_state){ 300, false, 9 };
		m[2] = (vw_state){ 0, true, 0 };
		check(vw_next(m, 6) == 4, "an older one marked by hand: the one that is started is next still");
		m[4] = (vw_state){ 0, true, 9 };
		check(vw_next(m, 6) == 5, "the one that is started marked by hand: the one after it");
		m[0] = m[4] = (vw_state){ 0 };
		m[0].watched = m[1].watched = true;
		check(vw_next(m, 6) == 3 && !vw_continue(m, 6, true, 0, &r[0]) && vw_watched(m, 6) == 3,
		      "the first three by hand, none played: the fourth, and not in Continue Watching");
		m[0] = (vw_state){ 0, true, 2 };
		check(vw_next(m, 6) == 3, "played on to ones marked by hand: past them");
		m[1] = (vw_state){ 0, true, 1 };
		check(vw_next(m, 6) == 1, "the show watched again from its start: its second, watched before");
	}

	printf("Continue Watching\n");
	check(!vw_continue(s, 4, true, 7, &r[0]), "a finished show is not there");
	s[3] = (vw_state){ 0 };
	check(vw_continue(s, 4, true, 7, &r[0]) && r[0].item == 7 && r[0].episode == 1,
	      "a show in progress is there with its next episode");
	one = (vw_state){ 0 };
	check(!vw_continue(&one, 1, false, 1, &r[1]), "a film never started is not");
	one.at = 900; one.turn = 9;
	check(vw_continue(&one, 1, false, 1, &r[1]), "a film started is");
	one = (vw_state){ 0, true, 10 };
	check(!vw_continue(&one, 1, false, 1, &r[2]), "a film watched is not");
	vw_sort(r, 2);
	check(r[0].item == 1 && r[1].item == 7, "the newest first");

	printf("as it is kept\n");
	one = (vw_state){ 0, true, 12 };
	vw_write(&one, val, sizeof val);
	vw_read(val, &back);
	check(!strcmp(val, "12 1") && back.watched && back.turn == 12, "a watched one, there and back");
	one.watched = false;
	vw_write(&one, val, sizeof val);
	vw_read(val, &back);
	check(!strcmp(val, "12") && !back.watched && back.turn == 12, "one that is not");
	vw_read("", &back);
	check(!back.turn && !back.watched, "nothing kept");
	vw_read("x1", &back);
	check(!back.turn && !back.watched, "something else");

	printf("too big\n");
	{
		const double hd60 = vw_load(1920, 1080, 60000), hd30 = vw_load(1920, 1080, 30000);
		double most = 0;

		check(vw_load(0, 0, 0) == 0 && !vw_too_big(hd30, 0), "a video not read yet is not marked");
		check(!vw_too_big(most, hd60), "nothing known: not marked");
		most = vw_limit(most, hd60, true);
		check(vw_too_big(most, hd60) && !vw_too_big(most, hd30), "1080p60 said too big: it is, 1080p30 is not");
		check(vw_limit(most, hd30, false) == most, "1080p30 plays: nothing changes");
		most = vw_limit(most, hd30, true);
		check(vw_too_big(most, hd30) && vw_too_big(most, hd60), "then 1080p30 too big: both");
		check(vw_limit(most, hd60, true) == most, "a bigger one says nothing new");
		check(vw_limit(most, hd60, false) == 0, "one as big plays fine: the mark goes");
	}
	{
		vw_minute m = { .index = -1 };

		check(!vw_minute_passed(&m, true, 0, 1, 1000) && !vw_minute_passed(&m, true, 0, 1, 60999) &&
		      vw_minute_passed(&m, true, 0, 1, 61000) && !vw_minute_passed(&m, true, 0, 1, 61010), "a minute with its pictures: once");
		check(!vw_minute_passed(&m, true, 0, 2, 200000) && !vw_minute_passed(&m, true, 0, 2, 259000) &&
		      vw_minute_passed(&m, true, 0, 2, 260000), "a minute under a panel says nothing of it");
		check(!vw_minute_passed(&m, false, 0, 2, 400000) && !vw_minute_passed(&m, true, 0, 2, 459000) &&
		      !vw_minute_passed(&m, true, 1, 2, 460001), "nor one that was paused, or another video");
	}
	{
		vw_limits l = { 0 };
		char codec[16];
		double most = -1;
		int i;

		printf("the limits, kept as they were read\n");
		check(!vw_limits_get(&l, "hevc", &most) && most == -1, "one not read yet");
		vw_limits_put(&l, "hevc", 0);
		check(vw_limits_get(&l, "hevc", &most) && most == 0, "none known is kept too");
		vw_limits_put(&l, "hevc", 5e7);
		vw_limits_put(&l, "av1", 6e7);
		check(vw_limits_get(&l, "hevc", &most) && most == 5e7 && vw_limits_get(&l, "av1", &most) && most == 6e7,
		      "each format its own, the last said");
		for (i = 0; i < 2 * VW_LIMITS; i++) {
			snprintf(codec, sizeof codec, "c%d", i);
			vw_limits_put(&l, codec, i);
		}
		check(vw_limits_get(&l, codec, &most) && most == 2 * VW_LIMITS - 1, "more formats than it holds: the newest are there");
	}
	if (fails) { printf("check-vidwatch: %d failed\n", fails); return 1; }
	printf("ok\n");
	return 0;
}

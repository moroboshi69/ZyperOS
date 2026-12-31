/* SPDX-License-Identifier: GPL-3.0-only */
/* MP4's lock rules (src/mp4lock.h), walked through what a pocket and a hand
 * actually do: every button blocked, power included, but the volume keys;
 * SELECT and START held together for hold-unlock unlock; a pair already held
 * when locking does not count until it is let go; the lock panel lit when it
 * locks, for a moment at every press of a blocked button, and while the pair
 * is held; the screen on for the volume bar's life after a volume key, and as
 * long as one is held; with music playing, POWER down lights it for as long
 * as it is held and the pill's life after. The hold for the settings pill
 * that fills over it (mp4lock_held_ms): none until the pair is down, its ms
 * while it is, up to Hold to Unlock's time, none again let go or opened.
 * And the pair, unlocked: SELECT + START locks, and SELECT alone is a press
 * as it is let go. */
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "../src/mp4lock.h"

static int failures;

#define CHECK(c, ...) do { if (!(c)) { failures++; printf("  FAIL: "); \
	printf(__VA_ARGS__); printf("\n        at %s:%d\n", __FILE__, __LINE__); } } while (0)

static bool down[IN_COUNT], pressed[IN_COUNT];

/* Steps from `from` to `to` ms in 10 ms passes, the buttons as they are.
 * True if any pass unlocked. */
static bool run(mp4lock *l, unsigned from, unsigned to)
{
	bool any = false;
	unsigned t;

	for (t = from; t <= to; t += 10) {
		any |= mp4lock_step(l, t, down, pressed);
		memset(pressed, 0, sizeof pressed);
	}
	return any;
}

static void press(in_button b) { down[b] = true; pressed[b] = true; }
static void let_go(in_button b) { down[b] = false; }

/* Tick zero is a real start time. Poll at exact offsets: the ten-ms
 * run() helper above assumes its endpoints do not straddle a wrap. */
static void timed_hold(unsigned start)
{
	mp4lock l = { .hold_ms = 500 };
	bool pair[IN_COUNT] = { [MP4_UNLOCK_A] = true, [MP4_UNLOCK_B] = true };
	bool none[IN_COUNT] = { false };

	mp4lock_engage(&l, start - 200, false);
	CHECK(!mp4lock_step(&l, start, pair, pair) && mp4lock_held_ms(&l) == 0,
	      "start at %u: both down, no time elapsed", start);
	CHECK(!mp4lock_step(&l, start + 250, pair, none) && mp4lock_held_ms(&l) == 250 &&
	      mp4lock_progress(&l) == .5f && mp4lock_ring(&l) == .5f && mp4lock_moving(&l) && mp4lock_next(&l) == 0,
	      "start at %u: half full and still moving at 250 ms", start);
	CHECK(!mp4lock_step(&l, start + 499, pair, none) && l.locked && mp4lock_held_ms(&l) == 499,
	      "start at %u: still locked at 499 ms", start);
	CHECK(mp4lock_step(&l, start + 500, pair, none) && !l.locked && mp4lock_held_ms(&l) == -1,
	      "start at %u: unlock exactly at 500 ms", start);
	CHECK(!mp4lock_step(&l, start + 501, pair, none), "start at %u: no repeat unlock", start);
}

static void repeat_at_zero(void)
{
	mp4lock l = { .hold_ms = 500 };
	bool pair[IN_COUNT] = { [MP4_UNLOCK_A] = true, [MP4_UNLOCK_B] = true };
	bool one[IN_COUNT] = { [MP4_UNLOCK_A] = true };
	bool none[IN_COUNT] = { false };

	mp4lock_engage(&l, UINT_MAX - 500, false);
	CHECK(!mp4lock_step(&l, UINT_MAX - 499, pair, pair), "first hold starts before wrap");
	CHECK(!mp4lock_step(&l, UINT_MAX, one, none) && mp4lock_held_ms(&l) == -1,
	      "release START at 499 ms cancels the hold");
	CHECK(!mp4lock_step(&l, 0, pair, none) && mp4lock_held_ms(&l) == 0 &&
	      mp4lock_progress(&l) == 0 && mp4lock_ring(&l) > 0, "re-press at zero keeps only the visual progress");
	CHECK(!mp4lock_step(&l, 499, pair, none) && mp4lock_step(&l, 500, pair, none),
	      "the second hold still takes 500 ms");

	l.hold_ms = 5000;
	mp4lock_engage(&l, 0, false);
	CHECK(!mp4lock_step(&l, 0, pair, pair) && !mp4lock_step(&l, MP4_SHOW_MS, pair, none) &&
	      mp4lock_lit(&l) && mp4lock_awake(&l), "a hold from zero outlasts the wake timer");
	CHECK(!mp4lock_step(&l, 4999, none, none) && l.locked && !mp4lock_lit(&l),
	      "release a hold from zero before it finishes");
}

int main(void)
{
	mp4lock l;
	int b;

	printf("mp4lock: the lock screen's rules\n");

	timed_hold(300);
	timed_hold(UINT_MAX - 249);  /* the halfway poll is at zero */
	timed_hold(0);
	repeat_at_zero();

	memset(&l, 0, sizeof l);
	mp4lock_engage(&l, 1000, false);
	CHECK(l.locked && mp4lock_lit(&l) && mp4lock_awake(&l), "locking lights the screen with the way out");
	run(&l, 1000, 1000 + MP4_SHOW_MS + 20);
	CHECK(!mp4lock_lit(&l) && !mp4lock_awake(&l), "and it goes dark after a moment");

	/* A release resets the real timer at once. The ring drains in turn,
	 * even if a second hold interrupts its return. */
	{
		mp4lock r = { .hold_ms = 1000 };
		float left;

		mp4lock_engage(&r, 100, false);
		press(MP4_UNLOCK_A);
		run(&r, 100, 180);
		CHECK(mp4lock_key(&r, 0) == 1 && mp4lock_key(&r, 1) == 0, "independent key feedback");
		press(MP4_UNLOCK_B);
		run(&r, 200, 700);
		CHECK(mp4lock_ring(&r) == .5f, "half a second, half full");
		let_go(MP4_UNLOCK_A);
		run(&r, 710, 800);
		left = mp4lock_ring(&r);
		CHECK(left > 0 && left < .51f && mp4lock_progress(&r) == 0, "smooth return, timer reset");
		press(MP4_UNLOCK_A);
		run(&r, 800, 800);
		CHECK(mp4lock_ring(&r) == left && mp4lock_progress(&r) == 0, "re-press starts where the ring was");
		CHECK(!run(&r, 810, 1790) && run(&r, 1800, 1800), "full second still necessary after re-press");
		let_go(MP4_UNLOCK_A);
		let_go(MP4_UNLOCK_B);
	}

	/* Only the volume keys get through. */
	for (b = 0; b < IN_COUNT; b++)
		CHECK(mp4lock_passes((in_button)b) == (b == IN_VOLUP || b == IN_VOLDN),
		      "button %d %s", b, mp4lock_passes((in_button)b) ? "gets through" : "is blocked");

	/* Every other button: blocked, and the way out shown for a moment as it
	 * goes down - every time, not once - and dark after, held or not. */
	for (b = 0; b < IN_COUNT; b++) {
		if (b == MP4_UNLOCK_A || b == MP4_UNLOCK_B || mp4lock_passes((in_button)b)) continue;
		press((in_button)b);
		run(&l, 6000, 6000);
		CHECK(l.locked && mp4lock_lit(&l) && mp4lock_awake(&l),
		      "button %d shows the lock panel as it goes down", b);
		CHECK(mp4lock_next(&l) == MP4_SHOW_MS, "for a moment: %u ms", mp4lock_next(&l));
		CHECK(!run(&l, 6010, 10010), "button %d held four seconds does not unlock", b);
		CHECK(l.locked && !mp4lock_awake(&l), "still locked, and dark again, after button %d", b);
		let_go((in_button)b);
	}

	/* A volume tap: the screen on for the bar's whole life, then dark. */
	press(IN_VOLUP);
	run(&l, 10100, 10100);
	let_go(IN_VOLUP);
	CHECK(l.locked && mp4lock_awake(&l), "a volume press lights the screen");
	CHECK(!mp4lock_lit(&l), "volume uses the lifetime of the bar, not the four-second wake");
	CHECK(mp4lock_next(&l) == MP4_VOLUME_LIT_MS, "and says when it goes dark: %u",
	      mp4lock_next(&l));
	run(&l, 10110, 10100 + MP4_VOLUME_LIT_MS - 10);
	CHECK(mp4lock_awake(&l), "lit while the bar holds and fades");
	run(&l, 10100 + MP4_VOLUME_LIT_MS, 10100 + MP4_VOLUME_LIT_MS);
	CHECK(l.locked && !mp4lock_awake(&l), "dark again once the bar is gone");
	CHECK(MP4_VOLUME_LIT_MS == DS_MS_HOLD_BAR + DS_MS_FADE_OUT,
	      "the light lasts exactly the bar's life: %u ms", MP4_VOLUME_LIT_MS);

	/* A POWER tap can be shorter than a poll. A volume key extends only
	 * its own bar, never the POWER instruction. */
	{
		mp4lock m = { .music = true };
		mp4lock_engage(&m, 1000, false);
		mp4lock_power(&m, 6000);
		run(&m, 6000, 6000);
		CHECK(mp4lock_power_hint(&m) && mp4lock_awake(&m), "short POWER tap shows the instruction");
		press(IN_VOLUP);
		run(&m, 6100, 6100);
		let_go(IN_VOLUP);
		run(&m, 6000 + MP4_VOLUME_LIT_MS, 6000 + MP4_VOLUME_LIT_MS);
		CHECK(!mp4lock_power_hint(&m) && mp4lock_awake(&m), "volume does not prolong the POWER hint");
	}
	/* A tap let go inside one pass still counts. */
	pressed[IN_VOLDN] = true;
	run(&l, 12000, 12000);
	CHECK(mp4lock_awake(&l), "a quick tap of volume down lights it too");
	run(&l, 12010, 12000 + MP4_VOLUME_LIT_MS);
	CHECK(!mp4lock_awake(&l), "and goes dark after the bar");

	/* Held, it stays lit, and goes dark the bar's life after it is let go. */
	press(IN_VOLDN);
	run(&l, 14000, 18000);
	CHECK(mp4lock_awake(&l), "a volume key held four seconds keeps it lit");
	let_go(IN_VOLDN);
	run(&l, 18010, 18000 + MP4_VOLUME_LIT_MS - 10);
	CHECK(mp4lock_awake(&l), "still lit just inside the bar's life after letting go");
	run(&l, 18000 + MP4_VOLUME_LIT_MS, 18000 + MP4_VOLUME_LIT_MS + 10);
	CHECK(l.locked && !mp4lock_awake(&l), "dark after it, and still locked");

	/* Volume never unlocks, held with one of the pair or not. */
	press(IN_VOLUP);
	press(MP4_UNLOCK_A);
	CHECK(!run(&l, 20000, 24000) && l.locked, "volume with SELECT does not unlock");
	let_go(IN_VOLUP);
	let_go(MP4_UNLOCK_A);
	run(&l, 24010, 24010 + MP4_VOLUME_LIT_MS);
	CHECK(!mp4lock_awake(&l), "and the screen goes dark after");

	/* The old way out and the other shoulder pair are nothing now. */
	press(IN_L1);
	press(IN_R1);
	CHECK(!run(&l, 30200, 34210) && l.locked && !mp4lock_awake(&l),
	      "L1+R1 held does nothing but show the way out a moment");
	let_go(IN_L1);
	let_go(IN_R1);

	/* One of the pair is not the pair. */
	press(MP4_UNLOCK_A);
	CHECK(!run(&l, 34300, 38310) && l.locked && !mp4lock_awake(&l), "SELECT alone does nothing");
	CHECK(mp4lock_held_ms(&l) == -1, "and fills no pill");
	let_go(MP4_UNLOCK_A);
	press(MP4_UNLOCK_B);
	CHECK(!run(&l, 38400, 42000) && l.locked, "START alone does nothing");
	let_go(MP4_UNLOCK_B);

	/* Both, let go too soon. */
	press(MP4_UNLOCK_A);
	press(MP4_UNLOCK_B);
	CHECK(!run(&l, 43000, 43000 + MP4_UNLOCK_MS * 3 / 4) && l.locked,
	      "both for three quarters of the hold does not unlock");
	CHECK(mp4lock_progress(&l) > 0.7f && mp4lock_progress(&l) < 0.8f,
	      "and the bar is three quarters full: %.2f", mp4lock_progress(&l));
	CHECK(mp4lock_hold(&l) == MP4_UNLOCK_MS && mp4lock_held_ms(&l) == (int)(MP4_UNLOCK_MS * 3 / 4 / 10 * 10),
	      "the pill's hold: %d ms of %u", mp4lock_held_ms(&l), mp4lock_hold(&l));
	CHECK(mp4lock_lit(&l) && mp4lock_next(&l) == 0, "lit, and moving, while held");
	let_go(MP4_UNLOCK_B);
	run(&l, 45000, 45010);
	CHECK(mp4lock_progress(&l) == 0 && l.locked, "let go, the bar empties");
	CHECK(mp4lock_held_ms(&l) == -1, "and the pill's hold is gone at once");
	run(&l, 45020, 47010);
	CHECK(l.locked && !mp4lock_awake(&l), "and the screen is dark again after its moment");

	/* Both, for the whole hold, a volume key held through it too. */
	press(IN_VOLDN);
	press(MP4_UNLOCK_B);
	CHECK(run(&l, 48000, 48000 + MP4_UNLOCK_MS) && !l.locked, "both for the whole hold unlocks");
	CHECK(!mp4lock_lit(&l) && !mp4lock_awake(&l), "and the lock screen is gone");
	CHECK(mp4lock_held_ms(&l) == -1, "and no hold is under way once open");
	let_go(IN_VOLDN);
	let_go(MP4_UNLOCK_A);
	let_go(MP4_UNLOCK_B);

	/* Locked with the pair still down: it has to be let go first. */
	press(MP4_UNLOCK_A);
	press(MP4_UNLOCK_B);
	mp4lock_engage(&l, 50000, true);
	CHECK(!run(&l, 50000, 54000) && l.locked, "a pair held through the lock does not unlock");
	CHECK(mp4lock_held_ms(&l) == -1, "nor fills the pill");
	let_go(MP4_UNLOCK_A);
	let_go(MP4_UNLOCK_B);
	run(&l, 54010, 54020);
	press(MP4_UNLOCK_A);
	press(MP4_UNLOCK_B);
	CHECK(run(&l, 54030, 54030 + MP4_UNLOCK_MS) && !l.locked, "let go and held again, it does");

	/* Unlocked, nothing happens. */
	press(IN_VOLUP);
	CHECK(!run(&l, 60000, 63000) && !l.locked && !mp4lock_awake(&l),
	      "unlocked, the rules stay out of the way, volume and all");
	let_go(IN_VOLUP);

	/* Every press of a blocked key shows the way out again, POWER too, and
	 * a tap let go inside one pass as well. */
	memset(&l, 0, sizeof l);
	memset(down, 0, sizeof down);
	memset(pressed, 0, sizeof pressed);
	mp4lock_engage(&l, 100000, false);
	run(&l, 100000, 100000 + MP4_SHOW_MS + 10);
	CHECK(l.locked && !mp4lock_awake(&l), "a fresh lock, dark");
	press(IN_POWER);
	run(&l, 110000, 110000);
	CHECK(l.locked && mp4lock_lit(&l), "POWER is blocked, and shows the way out");
	let_go(IN_POWER);
	run(&l, 110010, 110000 + MP4_SHOW_MS);
	CHECK(l.locked && !mp4lock_awake(&l), "then dark");
	press(IN_ACCEPT);
	run(&l, 120000, 120000);
	let_go(IN_ACCEPT);
	CHECK(mp4lock_lit(&l), "and a second press shows it again");
	run(&l, 120010, 120000 + MP4_SHOW_MS);
	CHECK(l.locked && !mp4lock_awake(&l), "and goes dark again");
	pressed[IN_BACK] = true;
	run(&l, 130000, 130000);
	CHECK(mp4lock_lit(&l), "a quick tap of B shows it");
	run(&l, 130010, 130000 + MP4_SHOW_MS);
	CHECK(l.locked && !mp4lock_awake(&l), "for the same moment");

	/* Music playing (src/powerhold.h): POWER down is no press until its
	 * hold is done, and it lights the lock screen with how to turn off as
	 * it goes down, for as long as it is held and the pill's life after */
	l.music = true;
	CHECK(!mp4lock_power_hint(&l), "music alone has no power hint");
	down[IN_POWER] = true;
	run(&l, 140000, 140000);
	CHECK(l.locked && mp4lock_awake(&l) && mp4lock_power_hint(&l), "music: POWER down lights the lock screen");
	run(&l, 140010, 140000 + 3 * MP4_VOLUME_LIT_MS);
	CHECK(l.locked && mp4lock_awake(&l), "music: lit for as long as POWER is held");
	let_go(IN_POWER);
	run(&l, 140000 + 3 * MP4_VOLUME_LIT_MS + 10, 140000 + 4 * MP4_VOLUME_LIT_MS - 10);
	CHECK(l.locked && mp4lock_awake(&l), "music: and for the pill's life after it is let go");
	run(&l, 140000 + 4 * MP4_VOLUME_LIT_MS, 140000 + 4 * MP4_VOLUME_LIT_MS + 10);
	CHECK(l.locked && !mp4lock_awake(&l) && !mp4lock_power_hint(&l), "music: then dark, still locked");
	down[IN_POWER] = true;
	CHECK(!run(&l, 150000, 150000 + 3 * MP4_UNLOCK_MS) && l.locked, "music: POWER held never unlocks");
	let_go(IN_POWER);
	l.music = false;
	run(&l, 160000, 160000 + MP4_VOLUME_LIT_MS + 10);
	down[IN_POWER] = true;
	run(&l, 170000, 170000);
	CHECK(l.locked && !mp4lock_awake(&l), "no music: POWER down with no press is nothing, as in Hold mode");
	let_go(IN_POWER);

	/* Unlocked: the pair locks, SELECT alone counts as it is let go */
	{
		mp4chord c = { 0 };

		memset(down, 0, sizeof down);
		memset(pressed, 0, sizeof pressed);
		press(IN_SELECT);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "SELECT down is nothing yet");
		memset(pressed, 0, sizeof pressed);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "nor held");
		let_go(IN_SELECT);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_SELECT, "SELECT let go alone closes MP4");
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "once");

		press(IN_SELECT);
		mp4chord_step(&c, down, pressed);
		memset(pressed, 0, sizeof pressed);
		press(IN_START);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_LOCK, "START joining SELECT locks");
		memset(pressed, 0, sizeof pressed);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "once, held or not");
		let_go(IN_SELECT);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "and SELECT let go then closes nothing");
		let_go(IN_START);

		press(IN_START);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "START down turns nothing yet");
		memset(pressed, 0, sizeof pressed);
		press(IN_SELECT);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_LOCK, "SELECT joining START locks");
		memset(pressed, 0, sizeof pressed);
		let_go(IN_SELECT);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "and SELECT let go closes nothing");
		let_go(IN_START);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "nor START let go turns anything");

		/* START alone turns, as it is let go (DESIGN.md 11.67) */
		press(IN_START);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "START down alone turns nothing yet");
		memset(pressed, 0, sizeof pressed);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "nor held");
		let_go(IN_START);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_START, "START let go alone turns");
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "once");

		press(IN_SELECT);
		press(IN_START);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_LOCK, "both in one pass lock");
		memset(pressed, 0, sizeof pressed);
		let_go(IN_SELECT);
		let_go(IN_START);
		mp4chord_step(&c, down, pressed);

		/* A SELECT already down as the screen opens is the one that opened
		 * it, not this screen's */
		c = (mp4chord){ 0 };
		down[IN_SELECT] = true;
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "a SELECT held from before");
		let_go(IN_SELECT);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "closes nothing let go");

		/* A lid opened over the dark lock lights it as a press does */
		{
			mp4lock l = { 0 };
			bool none[IN_COUNT] = { false };

			mp4lock_engage(&l, 1000, false);
			mp4lock_step(&l, 1000 + MP4_SHOW_MS, none, none);
			CHECK(!mp4lock_awake(&l), "dark after its time");
			mp4lock_wake(&l, 90000);
			mp4lock_step(&l, 90000, none, none);
			CHECK(mp4lock_awake(&l) && l.locked, "the lid opened: lit, still locked");
			mp4lock_step(&l, 90000 + MP4_SHOW_MS, none, none);
			CHECK(!mp4lock_awake(&l), "...and dark again");
		}

		/* A tap inside one pass */
		pressed[IN_SELECT] = true;
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_SELECT, "a SELECT tap closes");
		memset(pressed, 0, sizeof pressed);
		pressed[IN_START] = true;
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_START, "a START tap turns");
		memset(pressed, 0, sizeof pressed);

		/* A START already down as the screen opens is not this screen's */
		c = (mp4chord){ 0 };
		down[IN_START] = true;
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "a START held from before");
		let_go(IN_START);
		CHECK(mp4chord_step(&c, down, pressed) == MP4C_NONE, "turns nothing let go");
	}

	if (failures) {
		printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s");
		return 1;
	}
	printf("ok\n");
	return 0;
}

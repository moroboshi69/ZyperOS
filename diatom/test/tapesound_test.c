/* A tape's sound (src/tapesound.h): what a frame sounded found again, back
 * and forward and at other speeds, a rewind landed and undone, a core that
 * hands its sound over in lumps, and faults that come, go and leave the
 * game's sound as it was. How it sounds is the ear's to judge. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tapesound.h"

#define RATE 48000
#define SPF  800
static int g_fail, g_pass;
static void ck(int cond, const char *what)
{
	if (cond) { g_pass++; return; }
	g_fail++;
	printf("  FAIL %s\n", what);
}

/* Frame f's samples: its number, and where in it */
static long f_no;
static void play(int frames, int lump, int tag)
{
	int i, k;

	for (i = 0; i < frames; i++, f_no++) {
		static int16_t b[SPF * 4 * 2];
		const int n = lump == 2 ? (f_no & 1 ? SPF * 2 : 0) : SPF;

		for (k = 0; k < n; k++) { b[2 * k] = (int16_t)((f_no % 200) * 100 + tag); b[2 * k + 1] = (int16_t)k; }
		if (n) ts_put(b, (size_t)n);
		ts_frame();
	}
}
/* The most the pitch of a 1 kHz tone is played at, by its crossings */
static double tone(double speed)
{
	static int16_t in[SPF * 2], out[RATE / 2 * 2];
	int i, k, up = 0;

	ts_open(30, 60, RATE);
	for (i = 0; i < 600; i++) {
		for (k = 0; k < SPF; k++) in[2 * k] = in[2 * k + 1] = (int16_t)(9000 * sin(2 * 3.14159265358979 * 1000 * (i * SPF + k) / RATE));
		ts_put(in, SPF);
		ts_frame();
	}
	ts_cue(speed < 0 ? 0 : 590);
	ts_play(out, RATE / 2, speed, RATE);
	for (i = 1; i < RATE / 2; i++) up += out[2 * i - 2] < 0 && out[2 * i] >= 0;
	return up * 2.0;
}

/* Last Time On...'s turns, two frames in each, as audio.c plays them, with
 * each turn `slow` refreshes long and every third `jolt` longer: the silent
 * samples inside the sound, and the pitch a 440 Hz tone came out at */
static int chased(double slow, double jolt, double *hz)
{
	static int16_t in[SPF * 2], o[SPF * 8 * 2];
	const double us = 1e6 / 60, cap = 4096;
	double queued = cap / 2, ph = 0;
	ts_chase c = { 0 };
	long heard = 0, ups = 0;
	int silent = 0, run = 0, prev = 0, t, i, k;

	ts_open(20, 60, RATE);
	ts_cue(0);
	for (t = 0; t < 300; t++) {
		const double turn = us * (slow + (t % 3 ? 0 : jolt));
		double v, n;

		for (k = 0; k < 2; k++) {
			for (i = 0; i < SPF; i++, ph += 2 * M_PI * 440 / RATE) in[2 * i] = in[2 * i + 1] = (int16_t)lrint(9000 * sin(ph));
			ts_put(in, SPF);
			ts_frame();
		}
		v = ts_chase_speed(&c, 2, 2, turn, us);
		n = fmin(fmax(turn * RATE * 1e-6 + (cap / 2 - queued) * .1, 0), cap - queued);
		n = fmin(n, SPF * 8);
		if (v > 0) ts_play(o, (size_t)n, v, RATE);
		else memset(o, 0, sizeof o);
		for (i = 0; t >= 60 && i < (int)n; i++) {
			/* A tone is at nothing for a sample at a time, never for four */
			run = o[2 * i] ? 0 : run + 1;
			silent += run >= 4;
			ups += prev < 0 && o[2 * i] >= 0;
			prev = o[2 * i];
			heard++;
		}
		queued = fmax(queued + (size_t)n - turn * RATE * 1e-6, 0);
	}
	*hz = (double)ups * RATE / heard;
	ts_close();
	return silent;
}

int main(void)
{
	static int16_t out[RATE * 4], was[SPF * 2];
	int i, bad;

	ck(ts_open(30, 60, RATE), "opened");
	play(1000, 1, 0);
	ts_cue(0);
	ts_play(out, SPF * 3, -1, RATE);
	ck(out[0] == 999 % 200 * 100 && out[2 * (SPF + 5)] == 998 % 200 * 100 && out[2 * (2 * SPF + 5)] == 997 % 200 * 100, "back over the frames");
	ck(out[1] == SPF - 1 && out[2 * 10 + 1] == SPF - 11, "and back inside them");
	{
		static int16_t last[SPF + 40][2];

		ts_last(last, SPF + 40);
		ck(last[SPF + 39][1] == SPF - 1 && last[40][1] == 0 && last[39][1] == SPF - 1 && last[39][0] == 998 % 200 * 100, "the newest samples");
		ck(fabs(ts_frames_of(400) - .5) < 1e-9, "samples as frames");
	}
	ts_cue(100);
	ts_play(out, SPF * 2, 1, RATE);
	ck(out[0] == 900 % 200 * 100 && out[2 * (SPF + 5)] == 901 % 200 * 100 && out[2 * 10 + 1] == 10, "forward from a hundred back");
	ck(fabs(ts_behind() - 98) < .01, "the head is where it played to");
	ts_play(out, SPF * 2, .5, RATE);
	ck(fabs(ts_behind() - 97) < .01, "half as far at half the speed");
	ts_play(out, SPF, 6, RATE);
	ck(fabs(ts_behind() - 91) < .01, "six times as far at six");
	ts_cue(1);
	ts_play(out, SPF * 3, 1, RATE);
	ck(!out[2 * (2 * SPF)] && !out[2 * (2 * SPF) + 1] && ts_behind() == 0, "silence past the newest");
	play(2000, 1, 0);
	ts_cue(1e9);
	ts_play(out, SPF, -1, RATE);
	ck(!out[0] && !out[2 * SPF - 1], "and before the oldest");

	/* A rewind lands, plays on, and is undone */
	ts_keep();
	ts_land(300);
	f_no -= 300;
	play(100, 1, 50);
	ts_cue(0);
	ts_play(out, SPF * 101, -1, RATE);
	ck(out[0] % 100 == 50 && out[2 * (SPF * 99 + 9)] % 100 == 50 && out[2 * (SPF * 100 + 9)] % 100 == 0, "the new sound, then the old it went on from");
	ts_undo();
	ts_cue(0);
	for (bad = 0, i = 0; i < 300; i++) { ts_play(out, SPF, -1, RATE); bad += out[20] != (2999 - i) % 200 * 100; }
	ck(!bad, "undone, all of it is back");

	/* Two frames' sound at once, every other frame */
	ts_open(30, 60, RATE);
	f_no = 0;
	play(400, 2, 0);
	ts_cue(0);
	ts_play(out, SPF * 4, -1, RATE);
	for (bad = 0, i = 1; i < SPF * 4; i++) bad += !out[2 * i] || (out[2 * i + 1] != out[2 * i - 1] - 1 && out[2 * i + 1] != SPF * 2 - 1);
	ck(!bad, "lumps play whole");

	ck(fabs(tone(-1) - 1000) < 6, "a tone back at its own speed");
	ck(fabs(tone(.5) - 500) < 6 && fabs(tone(.25) - 250) < 6, "an octave down at half, two at a quarter");
	ck(fabs(tone(-3) - 3000) < 12, "and up at three times");
	/* 131 kHz, kept at a third */
	ts_open(10, 60, 131072);
	for (i = 0; i < 300; i++) {
		static int16_t b[2184 * 2];
		int k;

		for (k = 0; k < 2184; k++) b[2 * k] = b[2 * k + 1] = (int16_t)(i * 50);
		ts_put(b, 2184);
		ts_frame();
	}
	ts_cue(10);
	ts_play(out, SPF, 1, RATE);
	ck(abs(out[2 * 400] - 290 * 50) <= 1, "a fast core's sound, thinned");

	{
		double hz;
		int gaps = chased(1, 0, &hz);

		ck(!gaps && fabs(hz - 880) < 15, "played as it is made, in time: an octave up, and whole");
		gaps = chased(1.25, 0, &hz);
		ck(!gaps && hz > 680 && hz < 730, "each turn a quarter late: whole, and as much lower");
		gaps = chased(.8, .6, &hz);
		ck(!gaps && hz > 840 && hz < 900, "every third one late and made up: whole, an octave up");
		gaps = chased(2, 0, &hz);
		ck(!gaps, "at half the speed asked for: whole");
	}

	/* The faults come over silence, and leave a sound untouched after */
	ts_fault_reset();
	ck(!ts_faulty(), "none to start with");
	{
		ts_worn w = { .much = 1, .worn = 1, .speed = 6, .back = true, .slips = 1 };
		double sq = 0;
		int top = 0;

		ts_wear(&w);
		for (i = 0; i < 300; i++) {
			int k;

			memset(out, 0, SPF * 4);
			w.slips = (unsigned)i / 40;
			ts_wear(&w);
			ts_fault(out, SPF, RATE);
			for (k = 0; k < SPF * 2; k++) { sq += out[k] * (double)out[k]; if (abs(out[k]) > top) top = abs(out[k]); }
		}
		sq = sqrt(sq / (300.0 * SPF * 2)) / 32768;
		ck(sq > .003 && sq < .15 && top < 32000, "a worn tape is heard, and is no louder than a game");
		w = (ts_worn){ 0 };
		ts_wear(&w);
		for (i = 0; i < 200 && ts_faulty(); i++) { memset(out, 0, SPF * 4); ts_fault(out, SPF, RATE); }
		ck(!ts_faulty() && i < 90, "it goes within a second and a half");
	}
	ts_clunk();
	ck(ts_faulty(), "the keys");
	for (i = 0; i < 20 && ts_faulty(); i++) { memset(out, 0, SPF * 4); ts_fault(out, SPF, RATE); if (!i) memcpy(was, out, SPF * 4); }
	ck(!ts_faulty() && i <= 8 && (was[40] || was[41]), "are heard once");
	ts_close();
	ts_put(out, 10);
	ts_frame();
	ts_cue(0);
	ts_play(out, 10, -1, RATE);
	ck(!out[0], "closed, there is nothing");
	printf("tapesound: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail != 0;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* libzyvideo's decoder with no SDL in the build, so it runs under the
 * sanitizers anywhere (tools/zyvideo-check.sh): whole streams, a stream with
 * units lost and damaged, and two threads.
 *
 *   zyvideo-check STREAMS        every row but the damaged ones
 *   zyvideo-check STREAMS NAME N N damaged copies of the stream NAME
 *   zyvideo-check STREAMS -t     one thread puts and another takes, videos
 *                                opened and closed meanwhile, the whole
 *                                program stopped and let go on
 *
 * STREAMS is tools/zyvideo, whose make-streams.py says what each has: 24
 * pictures, each one gray that is its number. */
#include "../sdk/video/internal.h"

#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PICTURES 24
#define W 160
#define H 120

static int g_fails;

static void row(bool good, const char *what)
{
	printf("  %s %s\n", good ? "ok  " : "FAIL", what);
	if (!good) g_fails++;
}

typedef struct {
	zy_codec codec;
	uint8_t *data;
	size_t   at[PICTURES + 2];   /* where each unit begins, and the end */
	int      n;
} stream;

static stream load(const char *dir, const char *name)
{
	stream s = { strstr(name, "hevc") ? ZY_CODEC_HEVC : ZY_CODEC_H264, NULL, { 0 }, 0 };
	char path[600];
	size_t bytes, i;
	FILE *in;

	snprintf(path, sizeof path, "%s/%s", dir, name);
	if (!(in = fopen(path, "rb")) || !(s.data = malloc(1 << 20)) || !(bytes = fread(s.data, 1, 1 << 20, in))) {
		fprintf(stderr, "zyvideo-check: %s cannot be read\n", path);
		exit(2);
	}
	fclose(in);
	for (i = 0; i + 4 < bytes; i++) {
		const uint8_t *p = s.data + i;
		const bool cut = p[0] == 0 && p[1] == 0 && p[2] == 1 &&
		                 (s.codec == ZY_CODEC_HEVC ? ((p[3] >> 1) & 0x3f) == 35 : (p[3] & 0x1f) == 9);

		if (cut && s.n <= PICTURES) s.at[s.n++] = i && !p[-1] ? i - 1 : i;
	}
	s.at[s.n] = bytes;
	if (s.n != PICTURES) {
		fprintf(stderr, "zyvideo-check: %s has %d units, not %d\n", path, s.n, PICTURES);
		exit(2);
	}
	return s;
}

static bool put(zyv_decoder *d, const stream *s, int i)
{
	return zyv__put(d, s->data + s->at[i], s->at[i + 1] - s->at[i], 1000 + i);
}

/* The number a picture says it has, or -1 */
static int number(const zyv_frame *f)
{
	const int gray = f->plane[0][2 * f->pitch[0] + 2], n = (gray - 40 + 3) / 6;

	return abs(gray - (40 + 6 * n)) <= 2 ? n : -1;
}

static void low(const char *dir, const char *name)
{
	const stream s = load(dir, name);
	zyv_decoder *d = zyv__open(s.codec, W, H, true);
	zyv_frame f;
	int i, good = 0;
	char say[160];

	for (i = 0; d && i < s.n; i++)
		if (put(d, &s, i) && zyv__take(d, &f) && number(&f) == i && f.pts == 1000 + i && f.w == W && f.h == H &&
		    f.pixel_w == 1.0f && !f.full && !f.bt709 && !zyv__take(d, &f))
			good++;
	snprintf(say, sizeof say, "%s, low delay: each of the %d units gives its own picture at once (%d)", name, s.n, good);
	row(good == s.n, say);
	/* The newest alone: three in, one out */
	good = d && put(d, &s, 0) && put(d, &s, 1) && put(d, &s, 2) && zyv__take(d, &f) && number(&f) == 2 && !zyv__take(d, &f);
	snprintf(say, sizeof say, "%s, low delay: three units and then one take give the newest alone", name);
	row(good, say);
	zyv__close(d);
	free(s.data);
}

static void file(const char *dir, const char *name)
{
	const stream s = load(dir, name);
	zyv_decoder *d = zyv__open(s.codec, W, H, false);
	zyv_frame f;
	int i, round, want = 0, bad = 0;
	char say[160];

	for (round = 0; d && round < 2; round++) {
		want = 0;
		for (i = 0; i < s.n; i++) {
			if (!put(d, &s, i)) bad++;
			while (zyv__take(d, &f))
				if (number(&f) != want++) bad++;
		}
		zyv__put(d, NULL, 0, 0);
		while (zyv__take(d, &f))
			if (number(&f) != want++) bad++;
		if (want != s.n) bad++;
	}
	snprintf(say, sizeof say, "%s: all %d pictures in their order, the last ones after the end, and again (%d wrong)", name, want, bad);
	row(d && !bad, say);
	zyv__close(d);
	free(s.data);
}

/* A unit that is lost or cut: false from there to the next key picture,
 * nothing given meanwhile, and right again from it on */
static void broken(const char *dir, const char *name, bool cut)
{
	const stream s = load(dir, name);
	zyv_decoder *d = zyv__open(s.codec, W, H, true);
	zyv_frame f;
	char say[200];
	int i, wrong = 0, no = 0;

	for (i = 0; d && i < s.n; i++) {
		bool good;

		if (i == 10) {
			if (!cut) continue;
			good = zyv__put(d, s.data + s.at[i], (s.at[i + 1] - s.at[i]) / 2, 1000 + i);
		} else {
			good = put(d, &s, i);
		}
		if (!good) no++;
		if (good != zyv__take(d, &f)) wrong++;
		if (good && (number(&f) != i || (i >= 10 && i < 16))) wrong++;
		if (!good && !*zy_video_error()) wrong++;
	}
	snprintf(say, sizeof say, "%s: unit 10 %s: said (%d times) up to the key picture at 16, no picture meanwhile, right from there (%d wrong)",
	         name, cut ? "cut in half" : "lost", no, wrong);
	row(d && no >= 5 && !wrong, say);
	zyv__close(d);
	free(s.data);
}

static void refusals(const char *dir)
{
	const stream s = load(dir, "low.h264"), big = load(dir, "large.h264"), ten = load(dir, "ten.hevc");
	zyv_decoder *d = zyv__open(ZY_CODEC_H264, W, H, true);
	zyv_frame f;
	uint8_t *sets;
	int i, good = 0;

	row(d && !put(d, &s, 3) && !zyv__take(d, &f), "a stream begun at a picture that is no key: refused");
	row(d && put(d, &s, 8) && zyv__take(d, &f) && number(&f) == 8, "and begun at the next key picture");
	row(d && !zyv__put(d, (const uint8_t *)"no part of a stream", 19, 0) && strstr(zy_video_error(), "start code"),
	    "bytes with no start code: refused in words");
	row(d && !put(d, &big, 0) && !zyv__take(d, &f), "a stream of 320 x 240 in a video opened for 160 x 120: refused");
	row(d && put(d, &s, 0) && zyv__take(d, &f) && number(&f) == 0, "and the next good key picture goes on after all of them");

	/* The parameter sets by themselves, as some senders have them, before
	 * the picture that needs them: cut unit 0 at its picture's start code */
	for (i = 4; i < (int)s.at[1] - 4 && !(!s.data[i] && !s.data[i + 1] && s.data[i + 2] == 1 && (s.data[i + 3] & 0x1f) == 5); i++) continue;
	zyv__close(d);
	d = zyv__open(ZY_CODEC_H264, W, H, false);
	row(d && zyv__put(d, s.data, (size_t)i, 0) && zyv__put(d, s.data + i, s.at[1] - (size_t)i, 7) && zyv__put(d, NULL, 0, 0) &&
	    zyv__take(d, &f) && number(&f) == 0 && f.pts == 7, "parameter sets in a unit of their own go before the picture after them");
	if ((sets = calloc(1, 60000))) {
		memcpy(sets, s.data, (size_t)i);
		row(d && zyv__put(d, sets, 60000, 0) && !zyv__put(d, sets, 60000, 0), "and are held to a length");
		free(sets);
	}
	zyv__close(d);

	d = zyv__open(ZY_CODEC_HEVC, W, H, true);
	for (i = 0; d && i < ten.n; i++)
		if (put(d, &ten, i) && zyv__take(d, &f) && number(&f) == i) good++;
	row(good == ten.n, "ten bits a color come out as eight");
	zyv__close(d);
	free(s.data);
	free(big.data);
	free(ten.data);
}

static void units(void)
{
	static const uint8_t idr[] = { 0, 0, 0, 1, 0x67, 1, 2, 0, 0, 1, 0x65, 9 }, p[] = { 0, 0, 1, 0x41, 9 },
		sei[] = { 0, 0, 1, 0x06, 6, 1, 0xc4, 0x80, 0, 0, 1, 0x41, 9 }, sps[] = { 0, 0, 1, 0x67, 1 },
		cra[] = { 0, 0, 1, 21 << 1, 1, 9 }, trail[] = { 0, 0, 1, 1 << 1, 1, 9 }, cut[] = { 0, 0, 1 };

	row(zyv__unit(ZY_CODEC_H264, idr, sizeof idr) == (ZYV_PARTS | ZYV_PICTURE | ZYV_KEY) &&
	    zyv__unit(ZY_CODEC_H264, p, sizeof p) == (ZYV_PARTS | ZYV_PICTURE) &&
	    zyv__unit(ZY_CODEC_H264, sei, sizeof sei) == (ZYV_PARTS | ZYV_PICTURE | ZYV_KEY) &&
	    zyv__unit(ZY_CODEC_H264, sps, sizeof sps) == ZYV_PARTS && zyv__unit(ZY_CODEC_H264, cut, sizeof cut) == 0 &&
	    zyv__unit(ZY_CODEC_H264, cut, 0) == 0,
	    "an H.264 unit's kind: a key picture, one that needs others, a recovery point, parameter sets, nothing");
	row(zyv__unit(ZY_CODEC_HEVC, cra, sizeof cra) == (ZYV_PARTS | ZYV_PICTURE | ZYV_KEY) &&
	    zyv__unit(ZY_CODEC_HEVC, trail, sizeof trail) == (ZYV_PARTS | ZYV_PICTURE), "and an HEVC unit's");
}

/* The pictures' numbers, on parameter sets written by hand: numbers of four
 * bits, so they go round after 15 */
static void order(void)
{
	static const uint8_t sets[] = { 0, 0, 1, 0x67, 66, 0, 10, 0xda, 0x40, 0, 0, 1, 0x68, 0xc0 };
	/* sps: id 0 (1), 4 bits (1), order by type 2 (011), one reference (010), no gaps (0) */
	uint8_t slice[] = { 0, 0, 1, 0x61, 0, 0 };
	zyv_order o;
	int n, wrong = 0;

	memset(&o, 0, sizeof o);
	zyv__follows(&o, sets, sizeof sets, false);
	for (n = 0; n < 40; n++) {
		/* first block 0 (1), a P slice (1), set 0 (1), the number */
		slice[4] = (uint8_t)(0xe0 | (n & 15) << 1);
		if (!zyv__follows(&o, slice, sizeof slice, n == 0)) wrong++;
	}
	slice[4] = 0xe0 | 9 << 1;
	row(o.sps[0].length == 4 && !o.sps[0].thinned && !wrong && !zyv__follows(&o, slice, sizeof slice, false) &&
	    zyv__follows(&o, slice, sizeof slice, true) && o.last == 9,
	    "an H.264 picture's number: each follows the last, round the end too, and one left out is seen");
	slice[3] = 0x01;
	slice[4] = 0xe0 | 10 << 1;
	row(zyv__follows(&o, slice, sizeof slice, false) && zyv__follows(&o, slice, sizeof slice, false) && o.last == 9,
	    "and pictures that no other needs have the same one");
}

static void facts(const char *file)
{
	FILE *out = fopen(file, "w");

	if (!out) {
		row(false, "a facts file of the check's own");
		return;
	}
	fputs("zyper-facts 1\nid x\nvideo h264 1280 720 60\nvideo h264 640 480 60 low-delay\nvideo h264 1280 720 30 low-delay\n"
	      "video hevc 854 480 30 later-word\nvideo h264 9 9\n", out);
	fclose(out);
	row(zyv__facts_can(file, ZY_CODEC_H264, 1280, 720, 60, false) && zyv__facts_can(file, ZY_CODEC_H264, 720, 1280, 30, false) &&
	    !zyv__facts_can(file, ZY_CODEC_H264, 1282, 720, 60, false) && !zyv__facts_can(file, ZY_CODEC_H264, 640, 360, 61, false),
	    "a measured size covers no more pixels and no higher a rate");
	row(zyv__facts_can(file, ZY_CODEC_H264, 640, 480, 60, true) && !zyv__facts_can(file, ZY_CODEC_H264, 1280, 720, 60, true) &&
	    zyv__facts_can(file, ZY_CODEC_H264, 1280, 720, 0, true), "low delay has lines of its own");
	row(!zyv__facts_can(file, ZY_CODEC_HEVC, 64, 64, 1, false) && !zyv__facts_can(file, ZY_CODEC_HEVC, 64, 64, 1, true) &&
	    !zyv__facts_can("/nonexistent", ZY_CODEC_H264, 64, 64, 1, false), "no line, a later level's word or no file is no");
	remove(file);
}

static int g_shown;
static double g_now, g_takes, g_waited, g_later, g_stop;

static double clock_now(void)
{
	return g_now;
}

static void clock_until(double ms)
{
	if (ms <= g_now) return;
	g_waited += ms - g_now;
	g_now = ms;
}

/* The handheld's time for a picture, in a made-up clock: how fast this
 * computer is, and what else it does, decides nothing. From picture 100 on
 * g_later, where that is given, and after picture 100 a stop of g_stop */
static bool seen(void *with, const zyv_frame *f)
{
	(void)with;
	g_shown += f->w == 640 && f->h == 480;
	g_now += g_later > 0 && g_shown > 100 ? g_later : g_takes;
	if (g_shown == 100) g_now += g_stop;
	return true;
}

static bool refuses(void *with, const zyv_frame *f)
{
	(void)with;
	(void)f;
	return false;
}

static int takes(double ms, double later, double stop)
{
	static const zyv_clock made_up = { clock_now, clock_until };

	g_shown = 0;
	g_now = 1000;
	g_waited = 0;
	g_takes = ms;
	g_later = later;
	g_stop = stop;
	return zyv__measure("sdk/video/measure.h264", &made_up, seen, NULL);
}

/* A handheld that measures itself (sdk/video/measure.c) */
/* A file of a devfreq folder that stands in for the kernel's */
static void clock_file(const char *dir, const char *name, const char *file, const char *line)
{
	char path[700];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", dir, name);
	mkdir(path, 0755);
	snprintf(path, sizeof path, "%s/%s/%s", dir, name, file);
	if ((f = fopen(path, "w"))) {
		fprintf(f, "%s\n", line);
		fclose(f);
	}
}

/* Whose answer it is: the memory's clock is part of the board */
static void clocks(const char *kept)
{
	static const char *const made[] = { "dmc/available_frequencies", "dmc/cur_freq", "dmc", "gpu/available_frequencies", "gpu/cur_freq", "gpu", "npu/cur_freq", "npu", "" };
	char dir[600], path[700], was[256], now[256], none[8] = "?";
	size_t i;

	snprintf(dir, sizeof dir, "%s.devfreq", kept);
	mkdir(dir, 0755);
	clock_file(dir, "dmc", "available_frequencies", "924000000 ");
	clock_file(dir, "dmc", "cur_freq", "528000000");
	clock_file(dir, "gpu", "available_frequencies", "200000000 520000000");
	clock_file(dir, "gpu", "cur_freq", "200000000");
	clock_file(dir, "npu", "cur_freq", "100");
	zyv__clocks(dir, was, sizeof was);
	clock_file(dir, "gpu", "cur_freq", "520000000");
	clock_file(dir, "npu", "cur_freq", "200");
	zyv__clocks(dir, now, sizeof now);
	row(!strcmp(was, " dmc 924000000 at 528000000 gpu 200000000 520000000 npu") && !strcmp(was, now),
	    "...a memory that the boot left at another clock than its one step is named with it, a clock that moves with the work is not");
	clock_file(dir, "dmc", "cur_freq", "924000000");
	zyv__clocks(dir, now, sizeof now);
	zyv__clocks("/nonexistent", none, sizeof none);
	for (i = 0; i < sizeof made / sizeof *made; i++) {
		snprintf(path, sizeof path, "%s/%s", dir, made[i]);
		remove(path);
	}
	row(strcmp(was, now) && !none[0], "...so the same board with another memory clock measures anew, and no folder is no clock");
}

static void measures(const char *kept, const char *dir)
{
	char junk[600];
	bool sure = true;

	row(takes(10.3, 0, 0) == 60 && g_shown == 60 + 120 && g_waited > 119 * 6.3 && g_waited < 119 * 6.5,
	    "a handheld that measures itself: 60 a second in three quarters of a picture's time with a stream's work beside it, at the stream's own pace");
	row(takes(10.5, 0, 0) == 30 && g_shown == 60 + 6 + 120 && takes(20.7, 0, 0) == 30, "...a little slower is 30, and the sixth late picture tells");
	row(takes(21, 0, 0) == 0 && g_shown == 60 + 6 + 6, "...slower than that is none, and said after six pictures of each");
	row(takes(9, 20, 0) == 30, "...and as the CPU's clock comes down, what it does then is what counts");
	row(takes(9, 0, 3000) == 60 && g_waited > 117 * 7.6, "...after a stop it does not hurry: the film goes on at its pace, and the stop is one late picture");
	row(zyv__measured_can(30, ZY_CODEC_H264, 640, 480, 30, true) && zyv__measured_can(30, ZY_CODEC_H264, 480, 640, 0, true) &&
	        !zyv__measured_can(30, ZY_CODEC_H264, 642, 480, 30, true) && !zyv__measured_can(30, ZY_CODEC_H264, 640, 480, 31, true) &&
	        !zyv__measured_can(60, ZY_CODEC_H264, 640, 480, 30, false) && !zyv__measured_can(60, ZY_CODEC_HEVC, 64, 64, 1, true) &&
	        !zyv__measured_can(0, ZY_CODEC_H264, 64, 64, 0, true) && !zyv__measured_can(-1, ZY_CODEC_H264, 64, 64, 0, true),
	    "...the answer covers H.264 with low delay, no more pixels and no higher a rate, and a no covers nothing");
	remove(kept);
	row(zyv__kept(kept, "/facts/one.txt", &sure) == -1 && !sure && zyv__keep(kept, "/facts/one.txt", 30, false) &&
	        zyv__kept(kept, "/facts/one.txt", &sure) == 30 && !sure && zyv__keep(kept, "/facts/one.txt", 0, true) &&
	        zyv__kept(kept, "/facts/one.txt", &sure) == 0 && sure,
	    "...it is kept with whether it is sure, a no too");
	row(zyv__kept(kept, "/facts/two.txt", &sure) == -1 && !sure, "...and is no answer for another handheld's facts");
	clocks(kept);
	remove(kept);
	snprintf(junk, sizeof junk, "%s/make-streams.py", dir);
	row(zyv__measure("/nonexistent", NULL, seen, NULL) == -1 && zyv__measure(junk, NULL, seen, NULL) == -1 &&
	        zyv__measure("sdk/video/measure.h264", NULL, refuses, NULL) == -1 && !zyv__keep("/nonexistent/kept", "/facts/one.txt", 60, true) &&
	        zyv__kept(kept, "/facts/one.txt", &sure) == -1,
	    "...no film, a file that is none or a picture that cannot be shown is no answer, and nowhere to write leaves nothing behind");
}

/* Changed copies: whatever they do, the decoder stays within its memory and
 * goes on at the next good key picture */
static void damaged(const char *dir, const char *name, int copies, bool low_delay)
{
	const stream s = load(dir, name);
	const size_t bytes = s.at[s.n];
	uint8_t *hurt = malloc(bytes);
	zyv_decoder *d = zyv__open(s.codec, W, H, low_delay);
	unsigned r = 12345;
	char say[200];
	int c, i, lost = 0, said = 0;

	for (c = 0; hurt && d && c < copies; c++) {
		const int hits = 1 + c % 9;
		zyv_frame f;
		bool came = false;

		memcpy(hurt, s.data, bytes);
		for (i = 0; i < hits; i++) {
			r = r * 1103515245u + 12345u;
			/* A quarter of them in the parameter sets, which say
			 * how large everything is */
			hurt[(r >> 8) % (r & 0xc0 ? bytes : s.at[1] < 120 ? s.at[1] : 120)] = (uint8_t)(r >> 24);
		}
		for (i = 0; i < s.n; i++) {
			if (!zyv__put(d, hurt + s.at[i], s.at[i + 1] - s.at[i], i)) said++;
			while (zyv__take(d, &f))
				if (f.w > W || f.h > H) lost++;
		}
		/* Then the stream as it is */
		if (!put(d, &s, 0) && !put(d, &s, 0)) lost++;
		zyv__put(d, NULL, 0, 0);
		/* Its own picture, not one left of the damaged stream */
		while (zyv__take(d, &f))
			if (f.pts == 1000) came = true;
		if (!came) lost++;
	}
	snprintf(say, sizeof say, "%s%s: %d changed copies, %d units refused, the good stream decoded after each (%d not)", name,
	         low_delay ? ", low delay" : "", copies, said, lost);
	row(hurt && d && !lost && said, say);
	zyv__close(d);
	free(hurt);
	free(s.data);
}

static struct { zyv_decoder *d; stream s; int refused; } g_put;

static void *putter(void *arg)
{
	int round, i;

	(void)arg;
	for (round = 0; round < 40; round++) {
		for (i = 0; i < g_put.s.n; i++)
			if (!put(g_put.d, &g_put.s, i)) g_put.refused++;
		if (round % 4 == 3) zyv__put(g_put.d, NULL, 0, 0);
	}
	return NULL;
}

static void two_threads(const char *dir, const char *name, bool low_delay)
{
	pthread_t th;
	zyv_frame f;
	long seen = 0, sum = 0;
	char say[160];
	int i;

	g_put.s = load(dir, name);
	g_put.refused = 0;
	g_put.d = zyv__open(g_put.s.codec, W, H, low_delay);
	if (!g_put.d || pthread_create(&th, NULL, putter, NULL) != 0) {
		row(false, "a decoder and a thread");
		return;
	}
	for (i = 0; i < 200000; i++)
		if (zyv__take(g_put.d, &f)) {
			seen++;
			sum += f.plane[0][0] + f.plane[2][(f.h / 2 - 1) * f.pitch[2]];
		}
	pthread_join(th, NULL);
	zyv__close(g_put.d);
	free(g_put.s.data);
	snprintf(say, sizeof say, "%s%s: one thread put 960 units while another took (%d refused)", name, low_delay ? ", low delay" : "", g_put.refused);
	row(!g_put.refused && sum >= 0 && seen >= 0, say);
}

/* A receiver as an app has one: it puts until it is told to stop */
typedef struct {
	zyv_decoder *d;
	stream       s;
	atomic_bool  stop;
	atomic_int   put, refused;
	pthread_t    th;
} receiver;

static void *receive(void *arg)
{
	receiver *r = arg;
	int i;

	for (i = 0; !atomic_load(&r->stop); i = (i + 1) % r->s.n) {
		if (!put(r->d, &r->s, i)) atomic_fetch_add(&r->refused, 1);
		atomic_fetch_add(&r->put, 1);
	}
	return NULL;
}

static bool begin(receiver *r, bool low_delay)
{
	atomic_store(&r->stop, false);
	return (r->d = zyv__open(r->s.codec, W, H, low_delay)) && pthread_create(&r->th, NULL, receive, r) == 0;
}

/* zyper/video.h's rule: the thread is ended and waited for, then the close */
static void end(receiver *r)
{
	atomic_store(&r->stop, true);
	pthread_join(r->th, NULL);
	zyv__close(r->d);
}

/* One video opened, taken from and closed 40 times, its thread ended at any
 * unit, while another decodes on */
static void closing(const char *dir)
{
	static receiver one, on;
	int round, i, begun = 0;
	zyv_frame f;
	char say[200];

	one.s = load(dir, "file.h264");
	on.s = load(dir, "low.hevc");
	if (!begin(&on, true)) {
		row(false, "a video and its thread");
		return;
	}
	for (round = 0; round < 40; round++) {
		if (!begin(&one, round & 1)) break;
		begun++;
		while (atomic_load(&one.put) < round % 7) sched_yield();
		for (i = 0; i < 50 * (round % 5); i++) {
			zyv__take(one.d, &f);
			zyv__take(on.d, &f);
		}
		end(&one);
		atomic_store(&one.put, 0);
	}
	/* The other one is still what it was */
	for (i = atomic_load(&on.put); atomic_load(&on.put) < i + 5;) sched_yield();
	while (!zyv__take(on.d, &f)) sched_yield();
	i = number(&f);
	end(&on);
	snprintf(say, sizeof say, "one video opened and closed %d times, its thread ended first, while another decodes on (%d and %d refused)",
	         begun, atomic_load(&one.refused), atomic_load(&on.refused));
	row(begun == 40 && !atomic_load(&one.refused) && !atomic_load(&on.refused) && i >= 0, say);
	free(one.s.data);
	free(on.s.data);
}

/* Two threads that are each told no, each about its own video */
static void *no_key(void *arg)
{
	const stream *s = arg;
	zyv_decoder *d = zyv__open(s->codec, W, H, true);
	long i, wrong = !d;

	for (i = 0; d && i < 20000; i++)
		if (put(d, s, 3) || !strstr(zy_video_error(), "key picture")) wrong++;
	zyv__close(d);
	return (void *)wrong;
}

static void sentences(const char *dir)
{
	stream s = load(dir, "low.h264");
	zyv_decoder *d = zyv__open(s.codec, W, H, true);
	void *theirs = NULL;
	long i, wrong = 0;
	pthread_t th;

	if (!d || pthread_create(&th, NULL, no_key, &s) != 0) {
		row(false, "a video and a thread");
		return;
	}
	for (i = 0; i < 20000; i++)
		if (zyv__put(d, (const uint8_t *)"none", 4, 0) || !strstr(zy_video_error(), "start code")) wrong++;
	pthread_join(th, &theirs);
	zyv__close(d);
	free(s.data);
	row(!wrong && !theirs, "two threads told no at once: each reads its own sentence");
}

/* The menu over an app: the whole program stopped wherever its threads are,
 * and let go on, 25 times */
static void stopped(const char *dir)
{
	static receiver r;
	const pid_t me = getpid();
	int seen = 0, status = 1;
	zyv_frame f;
	char say[160];
	pid_t menu = fork();

	if (menu == 0) {
		int i, bad = 0;

		for (i = 0; i < 25; i++) {
			usleep(9000 + 700 * (unsigned)i);
			bad |= kill(me, SIGSTOP);
			usleep(15000);
			bad |= kill(me, SIGCONT);
		}
		_exit(bad != 0);
	}
	r.s = load(dir, "low.h264");
	if (menu < 0 || !begin(&r, true)) {
		row(false, "a video, its thread and a second program");
		return;
	}
	while (waitpid(menu, &status, WNOHANG) == 0)
		if (zyv__take(r.d, &f)) seen += number(&f) >= 0;
	/* And it plays on */
	while (!zyv__take(r.d, &f)) sched_yield();
	snprintf(say, sizeof say, "stopped whole in the middle of its work and let go on, 25 times: it plays on (%d refused)", atomic_load(&r.refused));
	row(status == 0 && seen > 0 && number(&f) >= 0 && !atomic_load(&r.refused), say);
	end(&r);
	free(r.s.data);
}

int main(int argc, char **argv)
{
	if (argc < 2) return 2;
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc > 2 && strcmp(argv[2], "-t") == 0) {
		two_threads(argv[1], "low.h264", true);
		two_threads(argv[1], "file.h264", false);
		closing(argv[1]);
		sentences(argv[1]);
		stopped(argv[1]);
	} else if (argc > 3) {
		damaged(argv[1], argv[2], atoi(argv[3]), true);
		damaged(argv[1], argv[2], atoi(argv[3]), false);
	} else {
		units();
		order();
		facts("zyvideo-check.facts");
		measures("zyvideo-check.measured", argv[1]);
		low(argv[1], "low.h264");
		low(argv[1], "low.hevc");
		file(argv[1], "file.h264");
		file(argv[1], "file.hevc");
		file(argv[1], "low.h264");
		broken(argv[1], "low.h264", false);
		broken(argv[1], "low.hevc", false);
		broken(argv[1], "low.hevc", true);
		refusals(argv[1]);
	}
	return g_fails != 0;
}

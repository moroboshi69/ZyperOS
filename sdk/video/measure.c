/* SPDX-License-Identifier: MIT */
/* A handheld whose facts have no `video` line measures itself: the film the
 * image has for it (tools/zyvideo/make-measure.py) is decoded once, as a
 * game's stream is, and what it kept up with is written as `video` lines
 * into the app's cache, where facts.c reads them like the measured ones.
 *
 * The film is the first second of the one the profiles' lines were measured
 * with (tools/zyvideo-bench.c): H.264, 640 x 480, 60 a second, 5 Mbit/s,
 * four slices, so a board's own answer and a profile's line mean the same. */
#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FILM_W     640
#define FILM_H     480
#define FILM_MOST  (4u << 20)
#define UNITS_MOST 256
/* The CPU's clock comes up with the work: the first rounds are not counted */
#define ROUNDS_WARM 2
#define ROUNDS      4

/* What a stream has beside the decoder, in hundredths of its time. The same
 * R36S, 95 units in 100: 8.8 ms with next to nothing beside it, 10.2 ms with
 * the sound, the packets and the drawing (tools/zyvideo-bench.c). */
#define BESIDE 116

static double now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static int by_size(const void *a, const void *b)
{
	const double x = *(const double *)a, y = *(const double *)b;

	return (x > y) - (x < y);
}

int zyv__rate(double ms95)
{
	/* A picture has three quarters of its time, the rule of the profiles'
	 * lines: the rest is for what comes at once now and then */
	const double ms = ms95 * BESIDE / 100.0;

	return ms <= 0 ? 0 : ms <= 1000.0 / 60 * 0.75 ? 60 : ms <= 1000.0 / 30 * 0.75 ? 30 : 0;
}

/* Where each unit of the film begins: at its delimiter */
static int units_of(const uint8_t *film, size_t bytes, size_t *at)
{
	size_t b;
	int n = 0;

	for (b = 0; b + 3 < bytes && n < UNITS_MOST; b++)
		if (film[b] == 0 && film[b + 1] == 0 && film[b + 2] == 1 && (film[b + 3] & 0x1f) == 9)
			at[n++] = b && !film[b - 1] ? b - 1 : b;
	at[n] = bytes;
	return n;
}

static uint8_t *film_read(const char *path, size_t *bytes)
{
	FILE *in = fopen(path, "rb");
	uint8_t *film = in ? malloc(FILM_MOST) : NULL;

	*bytes = film ? fread(film, 1, FILM_MOST, in) : 0;
	if (in) fclose(in);
	if (*bytes) return film;
	free(film);
	return NULL;
}

/* The time 95 units in 100 stay under; 0 where the film is not there, or a
 * unit of it gave no picture */
static double measure(const char *path, bool (*show)(void *with, const zyv_frame *f), void *with)
{
	static double took[UNITS_MOST * ROUNDS];
	size_t at[UNITS_MOST + 1], bytes;
	uint8_t *film = film_read(path, &bytes);
	const int units = film ? units_of(film, bytes, at) : 0;
	zyv_decoder *d = units ? zyv__open(ZY_CODEC_H264, FILM_W, FILM_H, true) : NULL;
	bool good = d != NULL;
	int round, i, n = 0;

	for (round = 0; good && round < ROUNDS_WARM + ROUNDS; round++)
		for (i = 0; good && i < units; i++) {
			const double begun = now_ms();
			zyv_frame f;

			good = zyv__put(d, film + at[i], at[i + 1] - at[i], i) && zyv__take(d, &f) && show(with, &f);
			if (round >= ROUNDS_WARM) took[n++] = now_ms() - begun;
		}
	if (d) zyv__close(d);
	free(film);
	if (!good) return 0;
	qsort(took, (size_t)n, sizeof *took, by_size);
	return took[n * 95 / 100];
}

/* The cache's first line: whose lines they are. A card goes from one
 * handheld to another, and a board may begin to wear other facts. */
static void head_of(char *out, size_t n, const char *facts)
{
	snprintf(out, n, "# zyvideo 1, measured as %s\n", facts);
}

bool zyv__measured_have(const char *kept, const char *facts)
{
	char want[512], line[512];
	FILE *in = fopen(kept, "r");
	bool same;

	if (!in) return false;
	head_of(want, sizeof want, facts);
	same = fgets(line, sizeof line, in) && !strcmp(line, want);
	fclose(in);
	return same;
}

bool zyv__measure(const char *film, const char *kept, const char *facts, bool (*show)(void *with, const zyv_frame *f), void *with)
{
	const double ms95 = measure(film, show, with);
	const int fps = zyv__rate(ms95);
	char head[512], part[520];
	FILE *out;
	bool good;

	if (ms95 > 0)
		fprintf(stderr, "zyvideo: measured here, 95 pictures in 100 inside %.1f ms: %s\n", ms95,
		        fps == 60 ? "640 x 480 at 60" : fps == 30 ? "640 x 480 at 30" : "too slow for video");
	/* A no is not kept: something else may have had the CPU, and the next
	 * start asks again */
	if (!fps) return false;
	if (snprintf(part, sizeof part, "%s.part", kept) >= (int)sizeof part || !(out = fopen(part, "w"))) return false;
	head_of(head, sizeof head, facts);
	fprintf(out, "%s# 95 pictures in 100 inside %.2f ms\nvideo h264 %d %d %d low-delay\n", head, ms95, FILM_W, FILM_H, fps);
	good = !ferror(out);
	good = fclose(out) == 0 && good && rename(part, kept) == 0;
	if (!good) remove(part);
	return good;
}

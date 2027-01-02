/* SPDX-License-Identifier: MIT */
/* A handheld whose facts have no `video` line measures itself: the film the
 * image has for it (tools/zyvideo/make-measure.py) is decoded as a game's
 * stream is, and what the handheld kept up with is its answer, kept in the
 * app's cache for the next start.
 *
 * The film is half a second of the one the profiles' lines were measured with
 * (tools/zyvideo-bench.c): H.264, 640 x 480, 60 a second, 5 Mbit/s, four
 * slices, so a board's own answer and a profile's line mean the same. */
#include "internal.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* The system's own, from mk/cross.mk. A computer's build measures only in a check */
#ifndef ZYPEROS_VERSION
#define ZYPEROS_VERSION "none"
#endif
#define MODEL "/sys/firmware/devicetree/base/model"

#define FILM_W     640
#define FILM_H     480
#define FILM_MOST  (4u << 20)
#define UNITS_MOST 256
/* The film's rounds at each rate, and of 20 pictures one may be late. Each
 * round begins with a key picture, the longest there is, and a stream has one
 * a second: that of every other round is not counted. */
#define ROUNDS  4
#define WARM    2
#define LATE_IN 20

/* What a stream has beside the decoder, in hundredths of its time: the sound,
 * the packets and the drawing. Of 95 units in 100 the longest, at 60 a second:
 * on a Pixel 2 9.4 ms alone, on an R36S 8.8, and in ten minutes with all of it
 * the worst ten seconds had 11.1 and 10.4 (tools/zyvideo-bench.c). So a
 * handheld that passes here passes the profiles' measure too. */
#define BESIDE 120

static double real_now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static void real_until(double ms)
{
	double left;

	while ((left = ms - real_now()) > 0) {
		const struct timespec t = { (time_t)(left / 1000), (long)((left - 1000.0 * (double)(time_t)(left / 1000)) * 1e6) };

		nanosleep(&t, NULL);
	}
}

static const zyv_clock real = { real_now, real_until };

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

static int by_name(const void *a, const void *b)
{
	return strcmp(a, b);
}

/* A file's first line, without its end; "" where there is none */
static void line_of(char *out, int n, const char *dir, const char *name, const char *file)
{
	char path[512];
	FILE *in;

	out[0] = 0;
	if (snprintf(path, sizeof path, "%s/%s/%s", dir, name, file) >= (int)sizeof path || !(in = fopen(path, "r"))) return;
	if (!fgets(out, n, in)) out[0] = 0;
	fclose(in);
	out[strcspn(out, "\n")] = 0;
	while (out[0] && out[strlen(out) - 1] == ' ') out[strlen(out) - 1] = 0;
}

/* A hot CPU is held below its clock, and its owner may hold it too. The answer
 * is right for what it can do then; the log says that it was so. */
static void held(void)
{
	const char *dir = "/sys/devices/system/cpu/cpu0";
	char may[32], can[32];

	line_of(may, sizeof may, dir, "cpufreq", "scaling_max_freq");
	line_of(can, sizeof can, dir, "cpufreq", "cpuinfo_max_freq");
	if (may[0] && can[0] && atol(may) < atol(can)) fprintf(stderr, "zyvideo: the CPU is held at %ld of its %ld MHz\n", atol(may) / 1000, atol(can) / 1000);
}

int zyv__measure(const char *path, const zyv_clock *clock, bool (*show)(void *with, const zyv_frame *f), void *with)
{
	static const int rates[] = { 60, 30 };
	size_t at[UNITS_MOST + 1], bytes;
	uint8_t *film = film_read(path, &bytes);
	const int units = film ? units_of(film, bytes, at) : 0, all = units * ROUNDS - ROUNDS / 2;
	zyv_decoder *d = units ? zyv__open(ZY_CODEC_H264, FILM_W, FILM_H, true) : NULL;
	bool good = d != NULL;
	int r, i, got = -1;

	if (!clock) clock = &real;
	if (good) held();
	for (r = 0; good && got <= 0 && r < 2; r++) {
		/* A picture has three quarters of its time, the rule of the
		 * profiles' lines: the rest is for what comes at once now
		 * and then. The units come at the stream's own pace, since
		 * between them the CPU rests and its clock comes down. */
		const double each = 1000.0 / rates[r], room = each * 0.75 * 100 / BESIDE;
		double next = 0;
		int late = 0, counted = 0;

		/* Two rounds before, as fast as they go, so that the clock is
		 * up and every table of the decoder is made */
		for (i = r ? 0 : -units * WARM; good && late * LATE_IN <= all && i < units * ROUNDS; i++) {
			const int u = (i + units * WARM) % units;
			double begun;
			zyv_frame f;

			if (i == 0) next = clock->now();
			if (i >= 0) clock->until(next);
			begun = clock->now();
			/* A picture too late to catch up with, or MENU stopped
			 * the app: no hurry after it, which would be another
			 * measure, of a CPU that never rests */
			if (begun > next + each) next = begun;
			next += each;
			good = zyv__put(d, film + at[u], at[u + 1] - at[u], u) && zyv__take(d, &f) && show(with, &f);
			if (i < 0 || (u == 0 && i / units % 2)) continue;
			counted++;
			late += clock->now() - begun > room;
		}
		got = late * LATE_IN <= all ? rates[r] : 0;
		if (good)
			fprintf(stderr, "zyvideo: measured here, %d x %d at %d: %d of %d pictures took longer than %.1f ms\n", FILM_W, FILM_H, rates[r], late, counted, room);
	}
	if (d) zyv__close(d);
	free(film);
	return good ? got : -1;
}

bool zyv__measured_can(int measured, zy_codec codec, int w, int h, int fps, bool low_delay)
{
	return measured > 0 && codec == ZY_CODEC_H264 && low_delay && fps <= measured && (long long)w * h <= FILM_W * FILM_H;
}

void zyv__clocks(const char *dir, char *out, size_t n)
{
	char names[16][64], steps[256], now[32];
	DIR *d = opendir(dir);
	struct dirent *e;
	size_t at = 0;
	int count = 0, i;

	out[0] = 0;
	while (d && count < 16 && (e = readdir(d)))
		if (e->d_name[0] != '.' && strlen(e->d_name) < sizeof names[0]) strcpy(names[count++], e->d_name);
	if (d) closedir(d);
	qsort(names, (size_t)count, sizeof names[0], by_name);
	for (i = 0; i < count && at < n; i++) {
		line_of(steps, sizeof steps, dir, names[i], "available_frequencies");
		now[0] = 0;
		/* With one step the clock is where the boot left it. With no list
		 * it may move with the work, which would be another answer at
		 * every start: the name alone then */
		if (steps[0] && !strchr(steps, ' ')) line_of(now, sizeof now, dir, names[i], "cur_freq");
		at += (size_t)snprintf(out + at, n - at, " %s%s%s%s%s", names[i], steps[0] ? " " : "", steps, now[0] ? " at " : "", now);
	}
}

/* The file's first line: whose answer it is. A card goes from one handheld to
 * another, boards with the same facts are of several makers and have memory
 * of several clocks, and with another system the same board may be faster. */
static void head_of(char *out, size_t n, const char *facts)
{
	FILE *in = fopen(MODEL, "r");
	char model[128], clocks[1024];
	size_t got = in ? fread(model, 1, sizeof model - 1, in) : 0, i;

	if (in) fclose(in);
	for (i = 0; i < got && (unsigned char)model[i] >= ' '; i++) {}
	model[i] = 0;
	zyv__clocks("/sys/class/devfreq", clocks, sizeof clocks);
	snprintf(out, n, "# zyvideo 1, ZyperOS %s on %s, measured as %s with%s\n", ZYPEROS_VERSION, model[0] ? model : "a board with no name", facts, clocks[0] ? clocks : " no other clock");
}

int zyv__kept(const char *path, const char *facts, bool *sure)
{
	char want[2048], line[2048], last = 0;
	FILE *in = fopen(path, "r");
	int fps = -1;

	*sure = false;
	if (!in) return -1;
	head_of(want, sizeof want, facts);
	if (fgets(line, sizeof line, in) && !strcmp(line, want) && fgets(line, sizeof line, in) &&
	    (sscanf(line, "video %d sure%c", &fps, &last) == 2 || sscanf(line, "video %d once%c", &fps, &last) == 2) && last == '\n' &&
	    (fps == 0 || fps == 30 || fps == 60))
		*sure = strstr(line, "sure") != NULL;
	else
		fps = -1;
	fclose(in);
	return fps;
}

bool zyv__keep(const char *path, const char *facts, int fps, bool sure)
{
	char head[2048], part[1040];
	FILE *out;
	bool good;

	if (snprintf(part, sizeof part, "%s.part", path) >= (int)sizeof part || !(out = fopen(part, "w"))) return false;
	head_of(head, sizeof head, facts);
	fprintf(out, "%svideo %d %s\n", head, fps, sure ? "sure" : "once");
	good = !ferror(out);
	good = fclose(out) == 0 && good && rename(part, path) == 0;
	if (!good) remove(part);
	return good;
}

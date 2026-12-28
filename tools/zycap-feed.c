/* SPDX-License-Identifier: GPL-3.0-only */
/* A stand-in for the capture on a computer: writes the capture's shared memory
 * (src/capshare.h) into FILE as the capture will, for `zystream --cap-file`.
 *
 *     zycap-feed FILE [--fps N] [--secs N] [--flip S]
 *
 * NV12 pictures of 640x480 with the time in the top strip, as zystream's own
 * test picture has it (tools/zystream-test/ reads it), a tone each second, and
 * the clock's pair, each with the word that a share's sign is up: there is no
 * panel here to have one. --flip S goes to half size and back every S seconds, as
 * the capture does when a reader asks. Ends after --secs, or on a signal. */
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>

#include "zycap-write.h"

static volatile sig_atomic_t stop;
static void on_sig(int s) { (void)s; stop = 1; }

static int64_t mono_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void draw(uint8_t *px, int w, int h, int n)
{
	struct timespec t;
	uint32_t stamp;
	uint64_t bits;
	const int cell = w / 40, strip = cell * 2;

	clock_gettime(CLOCK_REALTIME, &t);
	stamp = (uint32_t)((int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000);
	bits = (uint64_t)stamp << 8 | ((stamp ^ stamp >> 8 ^ stamp >> 16 ^ stamp >> 24 ^ 0xa5) & 0xff);
	for (int r = 0; r < h; r++)
		for (int c = 0; c < w; c++)
			px[r * w + c] = r < strip ? ((bits >> (39 - c / cell) & 1) ? 235 : 16) : (uint8_t)(40 + (((c + n * 3) >> 4 ^ (r >> 4)) & 1) * 80 + ((c + r + n) & 15));
	for (int r = 0; r < h / 2; r++)
		for (int c = 0; c < w / 2; c++) {
			px[w * h + r * w + 2 * c] = (uint8_t)(r < strip / 2 ? 128 : 128 + 40 * ((c + n) >> 5 & 1));
			px[w * h + r * w + 2 * c + 1] = (uint8_t)(r < strip / 2 ? 128 : 128 - 30 * ((r + n / 2) >> 5 & 1));
		}
}

int main(int argc, char **argv)
{
	int fps = 30, secs = 0, flip = 0;
	int64_t t0, sound = 0;
	zcw z;

	if (argc < 2) { fprintf(stderr, "usage: zycap-feed FILE [--fps N] [--secs N] [--flip S]\n"); return 2; }
	for (int i = 2; i + 1 < argc; i += 2) {
		if (!strcmp(argv[i], "--fps")) fps = atoi(argv[i + 1]);
		else if (!strcmp(argv[i], "--secs")) secs = atoi(argv[i + 1]);
		else if (!strcmp(argv[i], "--flip")) flip = atoi(argv[i + 1]);
	}
	if (fps < 1 || fps > 60 || !zcw_open(&z, argv[1])) { fprintf(stderr, "zycap-feed: cannot write %s\n", argv[1]); return 1; }
	signal(SIGTERM, on_sig);
	signal(SIGINT, on_sig);
	t0 = mono_us();
	for (int n = 0; !stop && (!secs || n < secs * fps); n++) {
		const int64_t due = t0 + (int64_t)n * 1000000 / fps, now_at = (int64_t)n * 48000 / fps;
		const bool half = flip && (n / (fps * flip)) % 2;
		const int w = half ? 320 : 640, h = half ? 240 : 480;
		int16_t pcm[48000 / 1 * 2 / 30 + 64];
		uint32_t k = 0;

		while (mono_us() < due) usleep(500);
		for (; sound < now_at && k < sizeof pcm / 4; sound++, k++)
			pcm[2 * k] = pcm[2 * k + 1] = sound % 48000 < 2400 ? (int16_t)(3000 * sin((double)sound * 2 * M_PI * 880 / 48000)) : 0;
		zcw_sound(&z, pcm, k);
		zcw_tick(&z, now_at);
		draw(zcw_pixels(&z), w, h, n);
		zcw_picture(&z, (uint32_t)w, (uint32_t)h, CAP_NV12, CAP_SIGNED, now_at);
	}
	return 0;
}

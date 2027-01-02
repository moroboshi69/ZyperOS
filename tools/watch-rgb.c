/* SPDX-License-Identifier: GPL-3.0-only */
/* A controlled display. The browser must receive each approved pixel,
 * including high-entropy colors across many SCTP messages. The 16 rows at the
 * top are the picture's number, as 16 blocks of black and white: that can be
 * read from H.264 too. */
#include <stdio.h>
#include "zycap-write.h"

int main(int argc, char **argv)
{
	zcw cap;
	unsigned flags, seed, w, h;
	if (argc != 2 || !zcw_open(&cap, argv[1])) return 1;
	while (scanf("%u %u %u %u", &flags, &seed, &w, &h) == 4) {
		struct timespec t;
		if (!w || !h || w > CAP_MAX_W || h > CAP_MAX_H) return 2;
		uint32_t *out = (uint32_t *)(void *)zcw_pixels(&cap);
		for (unsigned i = 0; i < w * h; i++)
			out[i] = !seed ? 0 : i >= 16 * w ? (seed + i * 2654435761u) & 0xffffffu
			       : seed >> (15 - i % w * 16 / w) & 1 ? 0xffffffu : 0;
		clock_gettime(CLOCK_MONOTONIC, &t);
		const int64_t at = (int64_t)t.tv_sec * 48000 + t.tv_nsec * 48 / 1000000;
		zcw_tick(&cap, at);
		zcw_picture(&cap, w, h, CAP_XRGB8888, flags, at);
		puts("frame");
		fflush(stdout);
	}
	return 0;
}

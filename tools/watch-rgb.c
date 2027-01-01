/* SPDX-License-Identifier: GPL-3.0-only */
/* A controlled display. The browser must receive each approved pixel,
 * including high-entropy colors across many SCTP messages. */
#include <stdio.h>
#include "zycap-write.h"

int main(int argc, char **argv)
{
	zcw cap;
	unsigned flags, seed, w, h;
	if (argc != 2 || !zcw_open(&cap, argv[1])) return 1;
	while (scanf("%u %u %u %u", &flags, &seed, &w, &h) == 4) {
		if (!w || !h || w > CAP_MAX_W || h > CAP_MAX_H) return 2;
		uint32_t *out = (uint32_t *)(void *)zcw_pixels(&cap);
		for (unsigned i = 0; i < w * h; i++)
			out[i] = seed ? (seed + i * 2654435761u) & 0xffffffu : 0;
		zcw_tick(&cap, seed);
		zcw_picture(&cap, w, h, CAP_XRGB8888, flags, seed);
		puts("frame");
		fflush(stdout);
	}
	return 0;
}

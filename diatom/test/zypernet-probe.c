/* SPDX-License-Identifier: GPL-3.0-only */
/* Linked only into the Linux probe executable. The production path never
 * writes any part of emulated RAM or the framebuffer to its log. A core with
 * one console in its memory, in a game alone before a match, has no numbers. */
#include "netplay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void __real_diatom_core_stop(diatom_core *c);
void __real_diatom_on_video(const void *data, unsigned w, unsigned h, size_t pitch);

static uint16_t pixel;

void __wrap_diatom_on_video(const void *data, unsigned w, unsigned h, size_t pitch)
{
	if (data && w == 240 && h == 160 && pitch == 480) memcpy(&pixel, data, 2);
	__real_diatom_on_video(data, w, h, pitch);
}

static unsigned word(const uint8_t *p) { return p[0] | p[1] << 8; }

void __wrap_diatom_core_stop(diatom_core *c)
{
	const uint8_t *p = c->get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
	size_t size = c->get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
	if (!p || size < 32) exit(1);
	if (getenv("DIATOM_TEST_RADIO")) {
		/* The synthetic ARM7 writes peer keys, count, then its own keys. */
		if (size < 0x10000c) exit(1);
		uint32_t keys[3];
		memcpy(keys, p + 0x100000, sizeof keys);
		printf("PROBE %u %u %u\n", keys[0], keys[1], keys[2]);
	} else if (getenv("DIATOM_TEST_LINK_GB")) {
		printf("PROBE");
		for (int i = 0; size == 0x10000 && i < 2; i++, p += 0x8000)
			printf(" %u %u %u", word(p + 10), word(p + 14), word(p + 16));
		puts("");
	} else if (getenv("DIATOM_TEST_LINK_GBA")) {
		printf("PROBE %u", (pixel >> 4) & 1);
		for (int i = 0; size == 0x90000 && i < 2; i++, p += 0x48000)
			printf(" %u %u %u %u %u", word(p), word(p + 2), word(p + 4), word(p + 6), word(p + 8));
		puts("");
	} else {
		printf("PROBE %u %u %u %u\n", word(p + 16), word(p + 18), word(p + 20), word(p + 22));
	}
	__real_diatom_core_stop(c);
}

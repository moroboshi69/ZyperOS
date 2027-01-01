/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_N64_H
#define ZYPERNET_N64_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Same physical button layout as config/systems.cfg. The stock N64
 * control map uses RetroPad R2 as the C-button modifier. */
#define ZN_N64_MAP "select:r2,r2:none,a:b,b:y,y:none,select+a:a,select+b:b,select+y:y,select+x:x"

/* Local devices share one renderer. Match the handheld defaults, with
 * both controller ports available and no persistent accessory saves. */
#define ZN_N64_LOCAL_OPTIONS(X) \
	X("parallel-n64-cpucore", "dynamic_recompiler") \
	X("parallel-n64-gfxplugin", "glide64") \
	X("parallel-n64-gfxplugin-accuracy", "medium") \
	X("parallel-n64-rspplugin", "hle") \
	X("parallel-n64-screensize", "320x240") \
	X("parallel-n64-alt-map", "disabled") \
	X("parallel-n64-pak1", "none") \
	X("parallel-n64-pak2", "none") \
	X("parallel-n64-framerate", "fullspeed")

/* ParallelN64 334998e. Software frames on both ends, one RDP worker,
 * no Controller Pak file, normal video timing. X(key, value) per entry. */
#define ZN_N64_OPTIONS(X) \
	X("parallel-n64-cpucore", "dynamic_recompiler") \
	X("parallel-n64-gfxplugin", "angrylion") \
	X("parallel-n64-rspplugin", "cxd4") \
	X("parallel-n64-angrylion-multithread", "1") \
	X("parallel-n64-angrylion-vioverlay", "Unfiltered") \
	X("parallel-n64-screensize", "320x240") \
	X("parallel-n64-alt-map", "disabled") \
	X("parallel-n64-astick-deadzone", "15") \
	X("parallel-n64-astick-sensitivity", "100") \
	X("parallel-n64-pak1", "none") \
	X("parallel-n64-pak2", "none") \
	X("parallel-n64-framerate", "original")

/* The boot block is 4 KiB. The core reads 32-bit words. Only canonical
 * big-endian cartridge bytes enter a room, independent of the filename. */
static inline bool zn_n64_valid(const void *data, size_t size)
{
	return data && size >= 4096 && size <= 64u * 1024 * 1024 && !(size & 3) &&
	       !memcmp(data, "\x80\x37\x12\x40", 4);
}

/* A private, writable copy of a local cartridge, before computing its
 * digest. Reject unknown layouts without modifying any byte. */
static inline bool zn_n64_normalize(void *data, size_t size)
{
	uint8_t *p = data;
	if (zn_n64_valid(data, size)) return true;
	if (!p || size < 4096 || size > 64u * 1024 * 1024 || (size & 3)) return false;
	bool little = !memcmp(data, "\x40\x12\x37\x80", 4);
	if (!little && memcmp(data, "\x37\x80\x40\x12", 4)) return false;
	for (size_t i = 0; i < size; i += 4) {
		uint8_t a = p[i], b = p[i + 1], c = p[i + 2], d = p[i + 3];
		p[i] = little ? d : b;
		p[i + 1] = little ? c : a;
		p[i + 2] = little ? b : d;
		p[i + 3] = little ? a : c;
	}
	return true;
}

#endif

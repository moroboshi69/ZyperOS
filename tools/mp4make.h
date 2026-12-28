/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_TOOLS_MP4MAKE_H
#define ZYPEROS_TOOLS_MP4MAKE_H

/* A recording's boxes without a recording, for the checks */
#include <stddef.h>
#include <string.h>

static inline size_t w32(unsigned char *p, unsigned long v)
{
	p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
	return 4;
}

/* A box begun at b + *n, its length written by box_end */
static inline size_t box(unsigned char *b, size_t *n, const char *name)
{
	const size_t at = *n;

	memcpy(b + at + 4, name, 4);
	*n += 8;
	return at;
}

static inline void box_end(unsigned char *b, size_t *n, size_t at) { w32(b + at, *n - at); }

/* An MP4 as zyrec writes one, but with no frame in it: the sound's track
 * first, `ms` long, 7:6 pixels, and a still of `still` bytes (0 for none) */
static inline size_t mp4_make(unsigned char *b, unsigned ms, size_t still, bool wide)
{
	size_t n = 0, moov, t, k, u, m, i, c, d;

	k = box(b, &n, "ftyp"); memset(b + n, 0, 16); n += 16; box_end(b, &n, k);
	/* The frames, their length in 64 bits, as a file past 4 GB has it */
	if (wide) {
		w32(b + n, 1); memcpy(b + n + 4, "mdat", 4); w32(b + n + 8, 0); w32(b + n + 12, 5016);
		memset(b + n + 16, 0x6d, 5000); n += 5016;
	} else {
		k = box(b, &n, "mdat"); memset(b + n, 0x6d, 5000); n += 5000; box_end(b, &n, k);
	}
	moov = box(b, &n, "moov");
	k = box(b, &n, "mvhd"); memset(b + n, 0, 100); w32(b + n + 12, 1000); w32(b + n + 16, ms); n += 100; box_end(b, &n, k);
	for (int v = 0; v < 2; v++) {
		t = box(b, &n, "trak");
		k = box(b, &n, "tkhd"); memset(b + n, 0, 84);
		if (v) { w32(b + n + 76, 298667ul * 65536 / 1000); w32(b + n + 80, 224ul << 16); }
		n += 84; box_end(b, &n, k);
		box_end(b, &n, t);
	}
	if (still) {
		u = box(b, &n, "udta"); m = box(b, &n, "meta"); n += w32(b + n, 0);
		i = box(b, &n, "ilst"); c = box(b, &n, "covr"); d = box(b, &n, "data");
		n += w32(b + n, 14); n += w32(b + n, 0);
		memset(b + n, 0x89, still); n += still;
		box_end(b, &n, d); box_end(b, &n, c); box_end(b, &n, i); box_end(b, &n, m); box_end(b, &n, u);
	}
	box_end(b, &n, moov);
	return n;
}

#endif

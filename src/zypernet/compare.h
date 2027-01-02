/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_COMPARE_H
#define ZYPERNET_COMPARE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Whether two consoles still hold the same memory. Both are ours and neither
 * hides anything from the other, so the sum has to catch an accident, not a
 * forger: four lanes of 64 bits, each step a turn that can be undone. So one
 * word that differs always shows, and several cancel once in 2^64.
 *
 * A Nintendo 64 has 8.7 MB, and a whole pass takes longer than a frame has
 * left. zn_sum_part adds one part of `parts`: one each frame, and every byte
 * has been looked at once an interval. A lane keeps what it saw, so consoles
 * that parted stay parted in every sum after it. */
typedef struct { uint64_t lane[4]; } zn_sum;

static inline uint64_t zn_sum_turn(uint64_t x, const uint8_t *p)
{
	uint64_t v;

	memcpy(&v, p, sizeof v);
	x = (x ^ v) * UINT64_C(0x9E3779B97F4A7C15);
	return x ^ x >> 32;
}

static inline void zn_sum_add(zn_sum *s, const void *data, size_t n)
{
	const uint8_t *p = (const uint8_t *)data;
	uint8_t last[32] = {0};
	uint64_t a = s->lane[0], b = s->lane[1], c = s->lane[2], d = s->lane[3];

	for (size_t left = n; left; p += 32, left -= left < 32 ? left : 32) {
		if (left < 32) p = (const uint8_t *)memcpy(last, p, left);
		a = zn_sum_turn(a, p);
		b = zn_sum_turn(b, p + 8);
		c = zn_sum_turn(c, p + 16);
		d = zn_sum_turn(d, p + 24);
	}
	*s = (zn_sum){ { a, b, c, d } };
}

/* Part `part` of `parts` of the n bytes, cut at whole steps of 32 */
static inline void zn_sum_part(zn_sum *s, const void *data, size_t n, unsigned part, unsigned parts)
{
	const size_t from = (size_t)((uint64_t)n * part / parts) & ~(size_t)31;
	const size_t to = part + 1 == parts ? n : (size_t)((uint64_t)n * (part + 1) / parts) & ~(size_t)31;

	zn_sum_add(s, (const uint8_t *)data + from, to - from);
}

#endif

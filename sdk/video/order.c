/* SPDX-License-Identifier: MIT */
/* Whether an H.264 unit follows the one before it, from the pictures' own
 * numbers.
 *
 * With slices decoded side by side FFmpeg says nothing of a unit that never
 * came: it makes up a picture for each number left out and goes on from it
 * (and what a slice's thread found wrong it drops: h264_slice.c gives
 * execute no place for the results). A stream's sender then never hears that a
 * key picture is wanted. Each slice's header has the number (frame_num,
 * ITU-T H.264, 7.4.3): the last reference picture's, or one more. HEVC has no
 * such number: there decode.c counts the pictures a unit asks room for.
 *
 * Read here: of the parameter sets what stands before that number and how
 * many bits it has (7.3.2.1.1, 7.3.2.2), and the slice header up to it
 * (7.3.3). The bytes are a stranger's: a reader past the end gives zeros
 * and says so. */
#include "internal.h"

#include <string.h>

typedef struct {
	const uint8_t *at, *end;
	int            zeros;    /* zero bytes just read */
	unsigned       byte;
	int            left;     /* bits of `byte` not read yet */
	bool           over;     /* read past the end */
} bits;

static unsigned bit(bits *b)
{
	if (!b->left) {
		/* 00 00 03: the 3 is there so that no start code is */
		if (b->zeros >= 2 && b->at < b->end && *b->at == 3) {
			b->at++;
			b->zeros = 0;
		}
		if (b->at >= b->end) {
			b->over = true;
			return 0;
		}
		b->byte = *b->at++;
		b->zeros = b->byte ? 0 : b->zeros + 1;
		b->left = 8;
	}
	return b->byte >> --b->left & 1;
}

static unsigned take(bits *b, int n)
{
	unsigned v = 0;

	while (n-- > 0) v = v << 1 | bit(b);
	return v;
}

/* An Exp-Golomb number (9.1), and a signed one (9.1.1) */
static unsigned ue(bits *b)
{
	int n = 0;

	while (n < 31 && !b->over && !bit(b)) n++;
	return (1u << n) - 1 + take(b, n);
}

static int se(bits *b)
{
	const unsigned v = ue(b);

	return v & 1 ? (int)(v / 2 + 1) : -(int)(v / 2);
}

static void scaling_list(bits *b, int size)
{
	int j, last = 8, following = 8;

	for (j = 0; j < size && !b->over; j++) {
		if (following) following = (last + se(b)) & 0xff;
		if (following) last = following;
	}
}

static void sps(zyv_order *o, bits *b)
{
	static const uint8_t HIGH[] = { 100, 110, 122, 244, 44, 83, 86, 118, 128, 138, 139, 134, 135 };
	const unsigned profile = take(b, 8);
	unsigned id, chroma = 1, poc, n;
	bool planes = false;
	uint8_t length;

	take(b, 16);
	if ((id = ue(b)) >= ZYV_SPS) return;
	if (memchr(HIGH, (int)profile, sizeof HIGH)) {
		chroma = ue(b);
		if (chroma == 3) planes = bit(b);
		ue(b);
		ue(b);
		bit(b);
		if (bit(b))
			for (n = 0; n < (chroma == 3 ? 12u : 8u); n++)
				if (bit(b)) scaling_list(b, n < 6 ? 16 : 64);
	}
	n = ue(b);
	if (n > 12) return;
	length = (uint8_t)(n + 4);
	poc = ue(b);
	if (poc == 0) {
		ue(b);
	} else if (poc == 1) {
		bit(b);
		se(b);
		se(b);
		for (n = ue(b); n > 0 && !b->over; n--) se(b);
	}
	ue(b);
	/* A stream made to be thinned out leaves numbers out by itself */
	n = bit(b);
	if (b->over) return;
	o->sps[id].length = length;
	o->sps[id].planes = planes;
	o->sps[id].thinned = n;
}

bool zyv__follows(zyv_order *o, const uint8_t *unit, size_t bytes, bool key)
{
	const uint8_t *const end = unit + bytes, *at = zyv__part(unit, end), *stop;

	for (; end - at > 3; at = stop) {
		const int kind = at[3] & 0x1f;
		const bool reference = (at[3] & 0x60) != 0;
		bits b = { .at = at + 4 };
		unsigned id, number, most;

		if (kind >= 1 && kind <= 5) {
			/* The header alone, which is short: no look for its end */
			b.end = end;
			ue(&b);
			ue(&b);
			id = ue(&b);
			if (id >= ZYV_PPS || !o->sps[o->sps_of[id]].length) return true;
			id = o->sps_of[id];
			if (o->sps[id].planes) take(&b, 2);
			number = take(&b, o->sps[id].length);
			most = 1u << o->sps[id].length;
			if (b.over) return true;
			if (!key && !o->sps[id].thinned && number != o->last && number != (o->last + 1) % most) return false;
			if (reference || key) o->last = number;
			return true;
		}
		stop = zyv__part(at + 4, end);
		b.end = stop;
		if (kind == 7) {
			sps(o, &b);
		} else if (kind == 8) {
			const unsigned pps = ue(&b), of = ue(&b);

			if (!b.over && pps < ZYV_PPS && of < ZYV_SPS) o->sps_of[pps] = (uint8_t)of;
		}
	}
	return true;
}

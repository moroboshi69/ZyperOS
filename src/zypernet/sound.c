/* SPDX-License-Identifier: GPL-3.0-only */
/* IMA ADPCM, the two halves. See sound.h for the message. The encoder keeps
 * the decoder's own state, so the two never drift apart. */
#include "sound.h"

static const int16_t STEP[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21,
	23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
	73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209,
	230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
	724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
	2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
	7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
	22385, 24623, 27086, 29794, 32767
};
static const int8_t MOVE[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

/* What code `c` does to the state, as both ends do it */
static void step(zn_snd *s, unsigned c)
{
	int st = STEP[s->index], d = st >> 3;

	if (c & 4u) d += st;
	if (c & 2u) d += st >> 1;
	if (c & 1u) d += st >> 2;
	s->pred += c & 8u ? -d : d;
	if (s->pred > 32767) s->pred = 32767;
	if (s->pred < -32768) s->pred = -32768;
	s->index += MOVE[c & 7u];
	if (s->index < 0) s->index = 0;
	if (s->index > 88) s->index = 88;
}

static unsigned code(zn_snd *s, int v)
{
	int st = STEP[s->index], d = v - s->pred;
	unsigned c = 0;

	if (d < 0) { c = 8u; d = -d; }
	if (d >= st) { c |= 4u; d -= st; }
	if (d >= st >> 1) { c |= 2u; d -= st >> 1; }
	if (d >= st >> 2) c |= 1u;
	step(s, c);
	return c;
}

size_t zn_snd_pack(zn_snd *s, const int16_t *in, size_t n, uint32_t rate, bool lost, uint8_t *out)
{
	uint16_t p = (uint16_t)(int16_t)s->pred;

	n &= ~(size_t)1;
	if (n > ZN_SND_SAMPLES) n = ZN_SND_SAMPLES;
	if (!n || !rate || rate > 0xFFFFu) return 0;
	out[0] = 'U';
	out[1] = lost ? 1 : 0;
	out[2] = (uint8_t)rate; out[3] = (uint8_t)(rate >> 8);
	out[4] = (uint8_t)p; out[5] = (uint8_t)(p >> 8);
	out[6] = (uint8_t)s->index;
	out[7] = 0;
	for (size_t i = 0; i < n; i += 2) {
		unsigned lo = code(s, in[i]);

		out[ZN_SND_HEAD + i / 2] = (uint8_t)(lo | code(s, in[i + 1]) << 4);
	}
	return ZN_SND_HEAD + n / 2;
}

size_t zn_snd_unpack(const uint8_t *msg, size_t len, int16_t *out, size_t cap, uint32_t *rate, bool *lost)
{
	zn_snd s;
	size_t n;

	if (len <= ZN_SND_HEAD || msg[0] != 'U' || msg[1] > 1 || msg[6] > 88 || msg[7]) return 0;
	*rate = (uint32_t)msg[2] | (uint32_t)msg[3] << 8;
	n = (len - ZN_SND_HEAD) * 2;
	if (!*rate || n > cap) return 0;
	*lost = msg[1] != 0;
	s.pred = (int16_t)(uint16_t)(msg[4] | msg[5] << 8);
	s.index = msg[6];
	for (size_t i = 0; i < n; i++) {
		step(&s, msg[ZN_SND_HEAD + i / 2] >> (i & 1u ? 4 : 0) & 15u);
		out[i] = (int16_t)s.pred;
	}
	return n;
}

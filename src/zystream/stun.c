/* SPDX-License-Identifier: GPL-3.0-only */
/* See stun.h. */
#include <string.h>

#include "../sha1.h"
#include "stun.h"

#define MAGIC        0x2112a442u
#define BINDING      0x0001
#define BINDING_OK   0x0101
#define A_USERNAME   0x0006
#define A_INTEGRITY  0x0008
#define A_XOR_ADDR   0x0020
#define A_USE        0x0025
#define A_FINGER     0x8028

static uint32_t r16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t r32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void w32(uint8_t *p, uint32_t v) { w16(p, v >> 16); w16(p + 2, v); }

bool zs_same(const uint8_t *a, const uint8_t *b, size_t n)
{
	uint8_t d = 0;

	for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i];
	return d == 0;
}

bool zs_hmac_sha1(const void *key, size_t kn, const void *msg, size_t n, uint8_t out[20])
{
	uint8_t in[64 + STUN_IN_MAX], outer[64 + 20];

	if (kn > 64 || n > STUN_IN_MAX) return false;
	memset(in, 0x36, 64);
	memset(outer, 0x5c, 64);
	for (size_t i = 0; i < kn; i++) {
		in[i] ^= ((const uint8_t *)key)[i];
		outer[i] ^= ((const uint8_t *)key)[i];
	}
	memcpy(in + 64, msg, n);
	sha1(in, 64 + n, outer + 64);
	sha1(outer, sizeof outer, out);
	return true;
}

/* The CRC-32 of a zip file. A request is a few hundred bytes, so no table. */
static uint32_t crc32_of(const uint8_t *d, size_t n)
{
	uint32_t c = 0xffffffffu;

	for (size_t i = 0; i < n; i++) {
		c ^= d[i];
		for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & -(c & 1));
	}
	return ~c;
}

/* The message's tag over its first `upto` bytes, as if it ended with the
 * tag's own attribute (RFC 8489 14.5: the length counts up to there) */
static bool tag(const uint8_t *msg, size_t upto, const char *pwd, uint8_t out[20])
{
	uint8_t copy[STUN_IN_MAX];

	if (upto < 20 || upto > sizeof copy) return false;
	memcpy(copy, msg, upto);
	w16(copy + 2, (uint32_t)(upto + 24 - 20));
	return zs_hmac_sha1(pwd, strlen(pwd), copy, upto, out);
}

int stun_answer(const uint8_t *in, size_t n, const char *ufrag, const char *pwd,
                const stun_addr *from, uint8_t out[STUN_OUT], bool *use)
{
	const size_t ul = strlen(ufrag);
	size_t at = 20, sign_at = 0, finger_at = 0;
	bool ours = false, picked = false;
	uint8_t mac[20];

	*use = false;
	if (n < 20 || n > STUN_IN_MAX || !ul || !pwd[0] || strlen(pwd) > 64) return 0;
	if (r16(in) != BINDING || r32(in + 4) != MAGIC) return 0;
	if (r16(in + 2) != n - 20 || (n & 3)) return 0;
	while (at < n) {
		uint32_t type, len;
		size_t pad;

		if (n - at < 4) return 0;
		type = r16(in + at);
		len = r16(in + at + 2);
		pad = (len + 3u) & ~(size_t)3;
		if (pad > n - at - 4) return 0;
		/* Nothing but the fingerprint may follow the tag, and nothing it */
		if (finger_at || (sign_at && type != A_FINGER)) return 0;
		if (type == A_USERNAME) {
			/* "ours:theirs", as the browser was told by the answer it got */
			ours = len > ul + 1 && !memcmp(in + at + 4, ufrag, ul) && in[at + 4 + ul] == ':';
		} else if (type == A_INTEGRITY) {
			if (len != 20) return 0;
			sign_at = at;
		} else if (type == A_FINGER) {
			if (len != 4) return 0;
			finger_at = at;
		} else if (type == A_USE) {
			picked = true;
		}
		at += 4 + pad;
	}
	if (!ours || !sign_at) return 0;
	if (finger_at && (crc32_of(in, finger_at) ^ 0x5354554eu) != r32(in + finger_at + 4)) return 0;
	if (!tag(in, sign_at, pwd, mac) || !zs_same(mac, in + sign_at + 4, 20)) return 0;

	/* The answer: where we saw it come from, our tag, the fingerprint */
	memset(out, 0, STUN_OUT);
	w16(out, BINDING_OK);
	w32(out + 4, MAGIC);
	memcpy(out + 8, in + 8, 12);
	w16(out + 20, A_XOR_ADDR);
	w16(out + 22, 8);
	out[25] = 1;                                   /* IPv4 */
	w16(out + 26, from->port ^ (MAGIC >> 16));
	w32(out + 28, r32(from->ip) ^ MAGIC);
	w16(out + 32, A_INTEGRITY);
	w16(out + 34, 20);
	if (!tag(out, 32, pwd, out + 36)) return 0;
	w16(out + 56, A_FINGER);
	w16(out + 58, 4);
	w16(out + 2, STUN_OUT - 20);
	w32(out + 60, crc32_of(out, 56) ^ 0x5354554eu);
	*use = picked;
	return STUN_OUT;
}

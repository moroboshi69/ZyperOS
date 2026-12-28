/* SPDX-License-Identifier: GPL-3.0-only */
/* See srtp.h. */
#include <string.h>

#include <openssl/evp.h>
#include <openssl/hmac.h>

#include "srtp.h"
#include "stun.h"

static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void w32(uint8_t *p, uint32_t v) { w16(p, v >> 16); w16(p + 2, v); }
static uint32_t r16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t r32(const uint8_t *p) { return r16(p) << 16 | r16(p + 2); }

/* AES-128 in counter mode over d, in place */
static bool ctr(const uint8_t key[16], const uint8_t iv[16], uint8_t *d, size_t n)
{
	EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
	int o = 0;
	bool ok;

	if (!c) return false;
	ok = EVP_EncryptInit_ex(c, EVP_aes_128_ctr(), NULL, key, iv) == 1 &&
	     EVP_EncryptUpdate(c, d, &o, d, (int)n) == 1;
	EVP_CIPHER_CTX_free(c);
	return ok;
}

/* A session key from the master's (RFC 3711 4.3.1, with no key change) */
static bool derive(const uint8_t mk[16], const uint8_t ms[14], int label, uint8_t *out, size_t n)
{
	uint8_t iv[16] = { 0 };

	memcpy(iv, ms, 14);
	iv[7] ^= (uint8_t)label;
	memset(out, 0, n);
	return ctr(mk, iv, out, n);
}

static void iv_for(uint8_t iv[16], const uint8_t salt[14], uint32_t ssrc, uint64_t index)
{
	memset(iv, 0, 16);
	w32(iv + 4, ssrc);
	w16(iv + 8, (uint32_t)(index >> 32));
	w32(iv + 10, (uint32_t)index);
	for (int i = 0; i < 14; i++) iv[i] ^= salt[i];
}

/* The tag over n bytes: HMAC-SHA1 with a session key */
static bool tag(const uint8_t key[20], const uint8_t *d, size_t n, uint8_t out[20])
{
	unsigned len = 0;

	return HMAC(EVP_sha1(), key, 20, d, n, out, &len) && len == 20;
}

bool srtp_keys(srtp *s, const uint8_t m[SRTP_MATERIAL])
{
	/* The client's key, ours, the client's salt, ours (RFC 5764 4.2) */
	const uint8_t *ck = m, *sk = m + 16, *cs = m + 32, *ss = m + 46;

	memset(s, 0, sizeof *s);
	return derive(sk, ss, 0, s->ek, 16) && derive(sk, ss, 1, s->ak, 20) && derive(sk, ss, 2, s->es, 14) &&
	       derive(sk, ss, 3, s->cek, 16) && derive(sk, ss, 4, s->cak, 20) && derive(sk, ss, 5, s->ces, 14) &&
	       derive(ck, cs, 3, s->pek, 16) && derive(ck, cs, 4, s->pak, 20) && derive(ck, cs, 5, s->pes, 14);
}

size_t srtp_seal(const srtp *s, uint8_t *pkt, size_t n, uint32_t roc)
{
	uint8_t iv[16], mac[20];

	if (n < 12) return 0;
	iv_for(iv, s->es, r32(pkt + 8), (uint64_t)roc << 16 | r16(pkt + 2));
	if (!ctr(s->ek, iv, pkt + 12, n - 12)) return 0;
	/* The tag covers the packet and the count it was numbered under, which
	 * is not sent: it stands in the tag's place while the tag is made */
	w32(pkt + n, roc);
	if (!tag(s->ak, pkt, n + 4, mac)) return 0;
	memcpy(pkt + n, mac, SRTP_TAIL);
	return n + SRTP_TAIL;
}

size_t srtcp_seal(srtp *s, uint8_t *pkt, size_t n)
{
	const uint32_t i = s->out_i++ & 0x7fffffffu;
	uint8_t iv[16], mac[20];

	if (n < 8) return 0;
	iv_for(iv, s->ces, r32(pkt + 4), i);
	if (!ctr(s->cek, iv, pkt + 8, n - 8)) return 0;
	w32(pkt + n, 0x80000000u | i);
	if (!tag(s->cak, pkt, n + 4, mac)) return 0;
	memcpy(pkt + n + 4, mac, 10);
	return n + SRTCP_TAIL;
}

size_t srtcp_open(srtp *s, uint8_t *pkt, size_t n)
{
	uint8_t iv[16], mac[20];
	uint32_t word, i;

	if (n < 8 + SRTCP_TAIL) return 0;
	n -= SRTCP_TAIL;
	if (!tag(s->pak, pkt, n + 4, mac) || !zs_same(mac, pkt + n + 4, 10)) return 0;
	word = r32(pkt + n);
	i = word & 0x7fffffffu;
	/* Each of the browser's is newer than the last we took: an old one is a
	 * copy somebody sent again */
	if (s->in_any && i <= s->in_i) return 0;
	s->in_any = true;
	s->in_i = i;
	if (word & 0x80000000u) {
		iv_for(iv, s->pes, r32(pkt + 4), i);
		if (!ctr(s->pek, iv, pkt + 8, n - 8)) return 0;
	}
	return n;
}

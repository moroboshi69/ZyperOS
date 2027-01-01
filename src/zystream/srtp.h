/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zystream/srtp.h: the seal on what leaves (SRTP, RFC 3711, the suite
 * every browser has: AES-128 in counter mode with an HMAC-SHA1 tag of 80
 * bits), and the opening of what a browser sends back (SRTCP). The keys come
 * from the DTLS handshake (RFC 5764); zystream's main does that with OpenSSL.
 * AES is OpenSSL's here too. */
#ifndef ZYSTREAM_SRTP_H
#define ZYSTREAM_SRTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SRTP_MATERIAL 60     /* what the handshake gives: two keys of 16, two salts of 14 */
#define SRTP_TAIL     10     /* a sealed RTP packet is this much longer */
#define SRTCP_TAIL    14     /* and an RTCP one this much */

typedef struct {
	uint8_t  ek[16], ak[20], es[14];       /* ours, for RTP */
	uint8_t  cek[16], cak[20], ces[14];    /* ours, for RTCP */
	uint8_t  pek[16], pak[20], pes[14];    /* the browser's, for its RTCP */
	uint32_t out_i;                        /* our RTCP packets so far */
	uint32_t in_i;                         /* the newest of the browser's taken */
	bool     in_any;
} srtp;

/* The keys from the handshake's material; we are the DTLS server */
bool srtp_keys(srtp *s, const uint8_t material[SRTP_MATERIAL]);

/* Seals an RTP packet of n bytes in place (room for SRTP_TAIL more); the new length */
size_t srtp_seal(const srtp *s, uint8_t *pkt, size_t n, uint32_t roc);

/* Seals an RTCP packet in place (room for SRTCP_TAIL more); the new length */
size_t srtcp_seal(srtp *s, uint8_t *pkt, size_t n);

/* Opens the browser's RTCP in place: the plain length, or 0 for one whose tag
 * is wrong, that is too short, or that was taken before (a replay) */
size_t srtcp_open(srtp *s, uint8_t *pkt, size_t n);

#endif

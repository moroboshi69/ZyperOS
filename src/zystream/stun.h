/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zystream/stun.h: the one STUN message Share Screen answers (RFC 8445's
 * ICE-lite side, RFC 8489's Binding). No sockets here, so a host check can be
 * the stranger on the network (tools/zystream-check.c).
 *
 * A browser that was let in (the key in the QR code, or the four digits) is
 * told a name and a password made for it alone. It then sends Binding requests
 * to the handheld's UDP port, each signed with that password. Only such a
 * request gets an answer, and only its sender's address is sent anything
 * after it: whoever has no password learns nothing from this port, not even
 * that it is open. */
#ifndef ZYSTREAM_STUN_H
#define ZYSTREAM_STUN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STUN_IN_MAX  1280    /* a request longer than this is not a browser's */
#define STUN_OUT     64      /* the answer's size, always */

typedef struct {
	uint8_t  ip[4];
	uint16_t port;
} stun_addr;

/* True for a datagram that says it is STUN (RFC 7983: a first byte under 4) */
static inline bool stun_is(const uint8_t *in, size_t n) { return n >= 20 && in[0] < 4; }

/* The answer to `in`, a Binding request from `from` signed for `ufrag` with
 * `pwd`: STUN_OUT bytes in out, and *use says the browser picked this path
 * (USE-CANDIDATE). 0 for anything else, which is to be met with silence. */
int stun_answer(const uint8_t *in, size_t n, const char *ufrag, const char *pwd,
                const stun_addr *from, uint8_t out[STUN_OUT], bool *use);

/* HMAC-SHA1 (RFC 2104) of a message of STUN_IN_MAX bytes at most, with a key
 * of 64 at most; false for more. SRTP's tag is the same (srtp.c). */
bool zs_hmac_sha1(const void *key, size_t kn, const void *msg, size_t n, uint8_t out[20]);

/* Equal, in a time that does not tell where they differ */
bool zs_same(const uint8_t *a, const uint8_t *b, size_t n);

#endif

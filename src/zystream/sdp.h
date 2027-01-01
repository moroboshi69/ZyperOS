/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zystream/sdp.h: a browser's offer read, and our answer written (RFC
 * 8866, as WebRTC uses it: RFC 8829). No sockets here.
 *
 * The viewer's page asks for picture, sound and optionally an RGB channel.
 * We read only what the answer must repeat from the browser's offer:
 * each part's name (mid), the number the browser gave to H.264 as every
 * browser can take it (constrained baseline, level 3.1, one NAL or pieces:
 * RFC 7742) and to Opus, and the fingerprint of the browser's certificate.
 * Everything in it is a stranger's until proven: what is copied into the
 * answer is checked letter by letter, so an offer cannot write lines of its
 * own into our text. */
#ifndef ZYSTREAM_SDP_H
#define ZYSTREAM_SDP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define SDP_OFFER_MAX 16384   /* a browser's is 3 to 7 KB */
#define SDP_PARTS     3
#define SDP_FP        96      /* a SHA-256 fingerprint, "AB:CD:...", and its end */

typedef struct {
	int  n;                    /* parts, in the offer's order */
	bool data;                 /* negotiated SCTP, false if unsupported or absent */
	struct {
		bool video, data;           /* otherwise audio */
		char mid[16];
		int  pt;
	} part[SDP_PARTS];
	char fp[SDP_FP];           /* the browser's certificate, in capitals */
} sdp_offer;

typedef struct {
	const char *ufrag, *pwd;   /* made for this viewer (stun.h) */
	const char *fp;            /* our certificate's SHA-256 */
	const char *ip;            /* where the browser reached us, "192.168.1.45" */
	int         port;          /* our UDP port */
	unsigned    video_ssrc, sound_ssrc;
} sdp_ours;

/* False for an offer we cannot serve: not one picture (and at most one sound),
 * no H.264 or Opus as above, no SHA-256 fingerprint, or a letter out of place */
bool sdp_read(const char *offer, size_t n, sdp_offer *o);

/* The answer's length without its end, or -1 where it does not fit `cap`.
 * The picture and the sound are told as two streams that the browser does not
 * hold in step: held in step, a browser shows each picture as late as its
 * sound buffer is deep, some 150 ms; apart, the picture is shown at once. */
int sdp_answer(const sdp_offer *o, const sdp_ours *us, char *out, size_t cap);

/* A certificate's SHA-256 as the letters of its fingerprint. The last pair has no colon behind it and room for three */
static inline void sdp_fp_text(char fp[SDP_FP], const uint8_t md[32])
{
	for (int i = 0; i < 32; i++) snprintf(fp + i * 3, (size_t)(SDP_FP - i * 3), "%02X%s", md[i], i < 31 ? ":" : "");
}

#endif

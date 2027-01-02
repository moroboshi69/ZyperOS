/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zystream/rtp.h: the pictures and the sound as RTP packets (RFC 3550),
 * H.264 as RFC 6184 has it (one NAL a packet, or FU-A pieces: what every
 * browser must take, RFC 7742), and the little of RTCP a sender needs. No
 * sockets and no keys here: srtp.h seals what this makes. */
#ifndef ZYSTREAM_RTP_H
#define ZYSTREAM_RTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A packet's most, head and all, before its seal: under the smallest path a
 * home network has (1280), with room for the seal, UDP and IP */
#define RTP_MTU   1200
/* What a packet's buffer must hold: the seal comes after it (SRTP_TAIL) */
#define RTP_ROOM  (RTP_MTU + 16)

typedef struct {
	uint32_t ssrc;
	uint8_t  pt;
	uint16_t seq;
	uint32_t roc;            /* how often seq went round: SRTP counts with it */
	uint32_t packets, octets;
} rtp_stream;

/* One packet of `n` bytes in a buffer of RTP_ROOM; `roc` is the stream's
 * count as this packet was numbered */
typedef void (*rtp_send)(void *ctx, uint8_t *pkt, size_t n, uint32_t roc);

/* A picture: its NALs one after the other, each after its length in 4 bytes
 * (x264 with b_annexb 0), shown at `ts` (90000 a second). False for a picture
 * whose lengths do not add up; what came before the fault was sent. */
bool rtp_h264(rtp_stream *s, const uint8_t *au, size_t n, uint32_t ts, rtp_send send, void *ctx);

/* A piece of sound, one Opus packet of RTP_MTU - 12 bytes at most, at `ts`
 * (48000 a second) */
bool rtp_sound(rtp_stream *s, const uint8_t *opus, size_t n, uint32_t ts, rtp_send send, void *ctx);

/* The sender's report (RTCP SR, then its name): `ts` is the stream's time at
 * `ntp` (seconds since 1900 in the high half). RTCP_SR bytes in out. */
#define RTCP_SR 40
void rtcp_report(const rtp_stream *s, uint64_t ntp, uint32_t ts, uint8_t out[RTCP_SR]);

/* What a browser's RTCP asks for: a whole new picture (PLI, FIR), or packets
 * again (NACK; none is kept to send again, so that is a new picture too).
 * Call only with the plaintext returned by srtcp_open. A compound packet
 * can also report on the video stream. Keep its most advanced report;
 * the caller tracks sequence progress between packets for each viewer.
 * False and an empty answer if the packet is malformed. */
typedef struct {
	int pli, nack;
	bool report;
	uint8_t loss;            /* fraction lost this interval, in units of 1/256 */
	uint32_t highest;        /* extended highest video sequence number received */
	uint32_t jitter;         /* interarrival jitter in 90 kHz video ticks */
	uint32_t lost;           /* packets lost since the stream began, 24 bits of it */
	uint32_t sr, since;      /* our last report it had, the middle of its time, and how long ago: 1/65536 s */
} rtcp_asks;
bool rtcp_read(const uint8_t *in, size_t n, uint32_t video_ssrc, rtcp_asks *asks);

#endif

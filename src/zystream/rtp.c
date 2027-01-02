/* SPDX-License-Identifier: GPL-3.0-only */
/* See rtp.h. */
#include <string.h>

#include "rtp.h"

static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void w32(uint8_t *p, uint32_t v) { w16(p, v >> 16); w16(p + 2, v); }
static uint32_t r16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t r32(const uint8_t *p) { return r16(p) << 16 | r16(p + 2); }

static void head(const rtp_stream *s, uint8_t *pkt, bool last, uint32_t ts)
{
	pkt[0] = 0x80;
	pkt[1] = (uint8_t)((last ? 0x80 : 0) | (s->pt & 0x7f));
	w16(pkt + 2, s->seq);
	w32(pkt + 4, ts);
	w32(pkt + 8, s->ssrc);
}

static void sent(rtp_stream *s, uint8_t *pkt, size_t n, rtp_send send, void *ctx)
{
	const uint32_t roc = s->roc;

	s->packets++;
	s->octets += (uint32_t)(n - 12);
	if (++s->seq == 0) s->roc++;
	send(ctx, pkt, n, roc);
}

bool rtp_h264(rtp_stream *s, const uint8_t *au, size_t n, uint32_t ts, rtp_send send, void *ctx)
{
	uint8_t pkt[RTP_ROOM];

	while (n) {
		size_t len;
		const uint8_t *nal;
		bool last;

		if (n < 4) return false;
		len = (size_t)au[0] << 24 | (size_t)au[1] << 16 | (size_t)au[2] << 8 | au[3];
		if (!len || len > n - 4) return false;
		nal = au + 4;
		last = len == n - 4;
		if (len <= RTP_MTU - 12) {
			head(s, pkt, last, ts);
			memcpy(pkt + 12, nal, len);
			sent(s, pkt, 12 + len, send, ctx);
		} else {
			/* FU-A: the NAL's first byte is told in each piece's two */
			for (size_t at = 1; at < len;) {
				const size_t part = len - at > RTP_MTU - 14 ? RTP_MTU - 14 : len - at;
				const bool end = at + part == len;

				head(s, pkt, last && end, ts);
				pkt[12] = (uint8_t)((nal[0] & 0xe0) | 28);
				pkt[13] = (uint8_t)((at == 1 ? 0x80 : 0) | (end ? 0x40 : 0) | (nal[0] & 0x1f));
				memcpy(pkt + 14, nal + at, part);
				sent(s, pkt, 14 + part, send, ctx);
				at += part;
			}
		}
		au += 4 + len;
		n -= 4 + len;
	}
	return true;
}

bool rtp_sound(rtp_stream *s, const uint8_t *opus, size_t n, uint32_t ts, rtp_send send, void *ctx)
{
	uint8_t pkt[RTP_ROOM];

	if (!n || n > RTP_MTU - 12) return false;
	head(s, pkt, false, ts);
	memcpy(pkt + 12, opus, n);
	sent(s, pkt, 12 + n, send, ctx);
	return true;
}

void rtcp_report(const rtp_stream *s, uint64_t ntp, uint32_t ts, uint8_t out[RTCP_SR])
{
	memset(out, 0, RTCP_SR);
	out[0] = 0x80;
	out[1] = 200;
	w16(out + 2, 6);
	w32(out + 4, s->ssrc);
	w32(out + 8, (uint32_t)(ntp >> 32));
	w32(out + 12, (uint32_t)ntp);
	w32(out + 16, ts);
	w32(out + 20, s->packets);
	w32(out + 24, s->octets);
	/* Its name, the same for the picture and the sound: one source */
	out[28] = 0x81;
	out[29] = 202;
	w16(out + 30, 2);
	w32(out + 32, s->ssrc);
	out[36] = 1;
	out[37] = 1;
	out[38] = 'z';
}

bool rtcp_read(const uint8_t *in, size_t n, uint32_t video_ssrc, rtcp_asks *asks)
{
	rtcp_asks result = {0};

	*asks = result;
	if (n < 8) return false;
	while (n) {
		size_t len, body;
		unsigned pt, fmt;

		if (n < 4 || (in[0] & 0xc0) != 0x80) return false;
		len = 4 * (r16(in + 2) + 1);
		if (len > n) return false;
		pt = in[1];
		fmt = in[0] & 31;
		if (pt < 192 || pt > 223) return false;
		body = len;
		if (in[0] & 0x20) {
			unsigned pad = in[len - 1];

			if (len != n || !pad || pad % 4 || pad > len - 4) return false;
			body -= pad;
		}
		if (pt == 200 || pt == 201) {
			/* RFC 3550 section 6.4: SR adds 20 bytes of sender info.
			 * Profile extensions after the counted blocks are not reports. */
			const size_t at = pt == 200 ? 28 : 8;

			if (body < at + 24 * fmt) return false;
			for (unsigned i = 0; i < fmt; i++) {
				const uint8_t *block = in + at + 24 * i;
				uint32_t highest, advance;

				if (r32(block) != video_ssrc) continue;
				highest = r32(block + 8);
				advance = highest - result.highest;
				if (result.report && (!advance || advance >= 0x80000000u)) continue;
				result.report = true;
				result.loss = block[4];
				result.highest = highest;
				result.jitter = r32(block + 12);
				result.lost = r32(block + 4) & 0xffffff;
				result.sr = r32(block + 16);
				result.since = r32(block + 20);
			}
		} else if (pt == 205 || pt == 206) {
			if (body < 12) return false;
			if (pt == 206 && (fmt == 1 || fmt == 4)) {
				if (fmt == 1 && body != 12) return false;
				if (fmt == 4 && (body < 20 || (body - 12) % 8)) return false;
				result.pli++;
			}
			if (pt == 205 && fmt == 1) {
				if (body < 16) return false;
				result.nack++;
			}
		}
		in += len;
		n -= len;
	}
	*asks = result;
	return true;
}

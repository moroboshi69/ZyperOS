/* SPDX-License-Identifier: GPL-3.0-only */
/* See caststream.h. */
#include <stdio.h>
#include <string.h>

#include <openssl/evp.h>

#include "../rajson.h"
#include "caststream.h"

static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void w32(uint8_t *p, uint32_t v) { w16(p, v >> 16); w16(p + 2, v); }
static uint32_t r16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t r32(const uint8_t *p) { return r16(p) << 16 | r16(p + 2); }

static void hex(char out[33], const uint8_t d[16])
{
	for (int i = 0; i < 16; i++) snprintf(out + i * 2, 3, "%02x", d[i]);
}

size_t cast_offer(char *out, size_t room, int seq, const cast_stream *video, const cast_stream *sound,
                  int w, int h, int fps, int kbps, int delay_ms)
{
	char vk[33], vm[33], sk[33], sm[33];
	int n;

	if (seq < 1 || w < 320 || h < 240 || fps < 1 || fps > 60 || kbps < 100 || delay_ms < 0 || delay_ms > 5000) return 0;
	hex(vk, video->key); hex(vm, video->mask); hex(sk, sound->key); hex(sm, sound->mask);
	n = snprintf(out, room,
		"{\"type\":\"OFFER\",\"seqNum\":%d,\"offer\":{\"castMode\":\"mirroring\",\"supportedStreams\":["
		"{\"index\":0,\"type\":\"audio_source\",\"codecName\":\"opus\",\"rtpProfile\":\"cast\",\"rtpPayloadType\":%d,"
		"\"ssrc\":%u,\"targetDelay\":%d,\"bitRate\":96000,\"timeBase\":\"1/48000\",\"channels\":2,"
		"\"aesKey\":\"%s\",\"aesIvMask\":\"%s\"},"
		"{\"index\":1,\"type\":\"video_source\",\"codecName\":\"h264\",\"codecParameter\":\"avc1.42E01F\",\"rtpProfile\":\"cast\","
		"\"rtpPayloadType\":%d,\"ssrc\":%u,\"targetDelay\":%d,\"maxFrameRate\":\"%d000/1000\",\"timeBase\":\"1/90000\","
		"\"maxBitRate\":%d,\"profile\":\"baseline\",\"level\":\"3.1\",\"aesKey\":\"%s\",\"aesIvMask\":\"%s\","
		"\"resolutions\":[{\"width\":%d,\"height\":%d}]}]}}",
		seq, sound->pt, (unsigned)sound->ssrc, delay_ms, sk, sm,
		video->pt, (unsigned)video->ssrc, delay_ms, fps, kbps * 1000, vk, vm, w, h);
	return n > 0 && (size_t)n < room ? (size_t)n : 0;
}

bool cast_answer(const char *json, size_t n, int seq, cast_reply *r)
{
	jsv root = js_root(json, n), v, ans, idx, ssrcs, it = { 0 }, it2 = { 0 }, one, two;
	char text[16];
	long port;

	memset(r, 0, sizeof *r);
	if (!js_member(root, "type", &v) || !js_str(v, text, sizeof text) || strcmp(text, "ANSWER")) return false;
	if (!js_member(root, "seqNum", &v) || js_int(v) != seq) return false;
	if (!js_member(root, "result", &v) || !js_str(v, text, sizeof text) || strcmp(text, "ok")) return false;
	if (!js_member(root, "answer", &ans) || !js_member(ans, "udpPort", &v)) return false;
	port = js_int(v);
	if (port < 1 || port > 65535) return false;
	r->port = (uint16_t)port;
	if (!js_member(ans, "sendIndexes", &idx) || !js_member(ans, "ssrcs", &ssrcs)) return false;
	/* The two lists go together: the stream taken, and the receiver's own number for it */
	while (js_next(idx, &it, &one)) {
		const long i = js_int(one);
		long theirs;

		if (!js_next(ssrcs, &it2, &two)) return false;
		theirs = js_int(two);
		if (theirs < 0 || theirs > 0xffffffffL) return false;
		if (i == 0) { r->sound = true; r->sound_theirs = (uint32_t)theirs; }
		else if (i == 1) { r->video = true; r->video_theirs = (uint32_t)theirs; }
	}
	return r->video || r->sound;
}

bool cast_annexb(uint8_t *au, size_t n)
{
	size_t at = 0;

	while (at < n) {
		uint32_t len;

		if (n - at < 4) return false;
		len = r32(au + at);
		if (!len || len > n - at - 4) return false;
		at += 4 + len;
	}
	for (at = 0; at < n;) {
		const uint32_t len = r32(au + at);

		w32(au + at, 1);
		at += 4 + len;
	}
	return n > 0;
}

bool cast_seal(const cast_stream *s, uint32_t frame, uint8_t *d, size_t n)
{
	EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
	uint8_t iv[16] = { 0 };
	int o = 0;
	bool ok;

	if (!c) return false;
	w32(iv + 8, frame);
	for (int i = 0; i < 16; i++) iv[i] ^= s->mask[i];
	ok = EVP_EncryptInit_ex(c, EVP_aes_128_ctr(), NULL, s->key, iv) == 1 &&
	     (n == 0 || EVP_EncryptUpdate(c, d, &o, d, (int)n) == 1);
	EVP_CIPHER_CTX_free(c);
	return ok;
}

int cast_pieces(size_t n)
{
	return n ? (int)((n + CAST_PIECE - 1) / CAST_PIECE) : 1;
}

size_t cast_packet(cast_stream *s, const uint8_t *sealed, size_t n, uint32_t frame, bool whole, uint32_t from,
                   uint32_t ts, int piece, uint8_t out[CAST_PACKET])
{
	const int pieces = cast_pieces(n);
	size_t at, len;

	if (piece < 0 || piece >= pieces || pieces > 0x10000) return 0;
	at = (size_t)piece * CAST_PIECE;
	len = piece + 1 < pieces ? CAST_PIECE : n - at;
	out[0] = 0x80;
	out[1] = (uint8_t)((piece + 1 == pieces ? 0x80 : 0) | (s->pt & 0x7f));
	w16(out + 2, s->seq++);
	w32(out + 4, ts);
	w32(out + 8, s->ssrc);
	out[12] = (uint8_t)((whole ? 0x80 : 0) | 0x40);
	out[13] = (uint8_t)frame;
	w16(out + 14, (uint32_t)piece);
	w16(out + 16, (uint32_t)(pieces - 1));
	out[18] = (uint8_t)from;
	if (len) memcpy(out + CAST_HEAD, sealed + at, len);
	s->packets++;
	s->octets += (uint32_t)len;
	return CAST_HEAD + len;
}

void cast_report(const cast_stream *s, uint64_t ntp, uint32_t ts, uint8_t out[CAST_REPORT])
{
	out[0] = 0x80;
	out[1] = 200;
	w16(out + 2, 6);
	w32(out + 4, s->ssrc);
	w32(out + 8, (uint32_t)(ntp >> 32));
	w32(out + 12, (uint32_t)ntp);
	w32(out + 16, ts);
	w32(out + 20, s->packets);
	w32(out + 24, s->octets);
}

bool cast_rtcp_read(const uint8_t *in, size_t n, const cast_stream *s, cast_feedback *f)
{
	memset(f, 0, sizeof *f);
	if (n < 8) return false;
	while (n) {
		size_t len;
		int fmt;

		if (n < 4 || (in[0] & 0xc0) != 0x80) return false;
		len = 4 * (r16(in + 2) + 1);
		if (len > n) return false;
		fmt = in[0] & 31;
		/* The receiver's report on this stream: when it heard our last
		 * report, and how long ago that was for it (RFC 3550 6.4.1) */
		if (in[1] == 201 && fmt >= 1 && len >= 32 && r32(in + 4) == s->theirs && r32(in + 8) == s->ssrc && r32(in + 24)) {
			f->timed = true;
			f->lsr = r32(in + 24);
			f->dlsr = r32(in + 28);
		}
		/* Feedback: the receiver's number, then the stream's it speaks of */
		if (in[1] == 206 && len >= 12 && r32(in + 4) == s->theirs && r32(in + 8) == s->ssrc) {
			if (fmt == 1) f->pli = true;
			else if (fmt == 15 && len >= 20 && !memcmp(in + 12, "CAST", 4)) {
				const int count = in[17];

				if (len - 20 < (size_t)count * 4) return false;
				f->has = true;
				f->checkpoint = in[16];
				f->delay_ms = (uint16_t)r16(in + 18);
				f->losses = 0;
				for (int i = 0; i < count && f->losses < CAST_LOSSES; i++) {
					const uint8_t *l = in + 20 + i * 4;

					f->loss[f->losses++] = (cast_loss){ l[0], (uint16_t)r16(l + 1), l[3] };
				}
			}
		}
		in += len;
		n -= len;
	}
	return true;
}

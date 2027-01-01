/* SPDX-License-Identifier: GPL-3.0-only */
/* Cast's stream with no socket (src/zycast/caststream.c): the OFFER read
 * back as JSON, a receiver's ANSWER, a frame's seal against bytes made with
 * `openssl enc -aes-128-ctr`, a frame in packets and put together again, the
 * sender's report, the receiver's feedback, and all readers against cut,
 * changed and random bytes under the sanitizers. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/rajson.h"
#include "../src/zycast/castsend.h"
#include "../src/zypernet/rate.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static uint32_t rnd_state = 0x77aa1357u;
static uint32_t rnd(void)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return rnd_state;
}

static cast_stream video(void)
{
	cast_stream s = { .ssrc = 50001, .theirs = 50002, .pt = CAST_PT_VIDEO, .seq = 0xfffe };

	for (int i = 0; i < 16; i++) s.key[i] = (uint8_t)i;
	/* with frame 0x102 the counter starts at a0 a1 ... ab 0c 0d 0e 0f */
	memcpy(s.mask, "\xa0\xa1\xa2\xa3\xa4\xa5\xa6\xa7\xa8\xa9\xab\xa9\x0c\x0d\x0e\x0f", 16);
	return s;
}

static void offer_and_answer(void)
{
	cast_stream v = video(), a = { .ssrc = 7, .pt = CAST_PT_SOUND };
	char j[2048], t[64];
	jsv root, o, list = { 0 }, it = { 0 }, one, x;
	cast_reply r;
	size_t n = cast_offer(j, sizeof j, 3, &v, &a, 640, 480, 30, 2500, 200);
	int streams = 0;

	CHECK(n > 0 && n == strlen(j));
	root = js_root(j, n);
	CHECK(js_member(root, "seqNum", &x) && js_int(x) == 3);
	CHECK(js_member(root, "offer", &o) && js_member(o, "supportedStreams", &list));
	while (js_next(list, &it, &one)) {
		CHECK(js_member(one, "aesKey", &x) && js_str(x, t, sizeof t) && strlen(t) == 32);
		CHECK(js_member(one, "aesIvMask", &x) && js_str(x, t, sizeof t) && strlen(t) == 32);
		CHECK(js_member(one, "rtpPayloadType", &x) && js_int(x) == (streams ? 96 : 127));
		CHECK(js_member(one, "targetDelay", &x) && js_int(x) == 200);
		if (streams) {
			CHECK(js_member(one, "aesKey", &x) && js_str(x, t, sizeof t) && !strcmp(t, "000102030405060708090a0b0c0d0e0f"));
			CHECK(js_member(one, "maxFrameRate", &x) && js_str(x, t, sizeof t) && !strcmp(t, "30000/1000"));
			CHECK(js_member(one, "maxBitRate", &x) && js_int(x) == 2500000);
			CHECK(js_member(one, "ssrc", &x) && js_int(x) == 50001);
		}
		streams++;
	}
	CHECK(streams == 2);
	CHECK(cast_offer(j, 100, 3, &v, &a, 640, 480, 30, 2500, 200) == 0);
	CHECK(cast_offer(j, sizeof j, 3, &v, &a, 160, 120, 30, 2500, 200) == 0 && cast_offer(j, sizeof j, 0, &v, &a, 640, 480, 30, 2500, 200) == 0);

#define ANS(s) cast_answer(s, strlen(s), 3, &r)
	CHECK(ANS("{\"type\":\"ANSWER\",\"seqNum\":3,\"result\":\"ok\",\"answer\":{\"udpPort\":2344,\"sendIndexes\":[0,1],\"ssrcs\":[8,50002]}}"));
	CHECK(r.port == 2344 && r.video && r.sound && r.video_theirs == 50002 && r.sound_theirs == 8);
	CHECK(ANS("{\"type\":\"ANSWER\",\"seqNum\":3,\"result\":\"ok\",\"answer\":{\"udpPort\":9,\"sendIndexes\":[1],\"ssrcs\":[77]}}") && r.video && !r.sound && r.video_theirs == 77);
	CHECK(!ANS("{\"type\":\"ANSWER\",\"seqNum\":4,\"result\":\"ok\",\"answer\":{\"udpPort\":2344,\"sendIndexes\":[0,1],\"ssrcs\":[8,50002]}}"));
	CHECK(!ANS("{\"type\":\"ANSWER\",\"seqNum\":3,\"result\":\"error\",\"error\":{\"code\":1,\"description\":\"no\"}}"));
	CHECK(!ANS("{\"type\":\"ANSWER\",\"seqNum\":3,\"result\":\"ok\",\"answer\":{\"udpPort\":0,\"sendIndexes\":[0,1],\"ssrcs\":[8,50002]}}"));
	CHECK(!ANS("{\"type\":\"ANSWER\",\"seqNum\":3,\"result\":\"ok\",\"answer\":{\"udpPort\":70000,\"sendIndexes\":[0],\"ssrcs\":[8]}}"));
	CHECK(!ANS("{\"type\":\"ANSWER\",\"seqNum\":3,\"result\":\"ok\",\"answer\":{\"udpPort\":2344,\"sendIndexes\":[0,1],\"ssrcs\":[8]}}"));
	CHECK(!ANS("{\"type\":\"ANSWER\",\"seqNum\":3,\"result\":\"ok\",\"answer\":{\"udpPort\":2344,\"sendIndexes\":[5],\"ssrcs\":[8]}}"));
	CHECK(!ANS("{\"type\":\"OFFER\",\"seqNum\":3,\"result\":\"ok\"}") && !ANS("") && !ANS("[]"));
}

static void seal_and_packets(void)
{
	static const uint8_t SEALED[42] = { 0xfe,0x6f,0x95,0x3b,0x67,0x16,0x20,0x25,0xc7,0xbe,0x9b,0xd6,0xc4,0xe4,0x49,0x2b,0x03,0x0a,0xf1,0xc4,0xe5,
		0x4a,0xb2,0xe0,0x1a,0xf7,0xcc,0xb9,0x87,0x4a,0x7e,0x1c,0xb0,0x63,0xe4,0xe8,0x06,0xb8,0xd0,0xe9,0xc1,0xbb };
	cast_stream s = video();
	uint8_t d[64], pk[CAST_PACKET], au[] = { 0, 0, 0, 2, 0x67, 1, 0, 0, 0, 3, 0x65, 2, 3 }, bad[] = { 0, 0, 0, 9, 1, 2 };
	static uint8_t frame[5000], back[5000];
	size_t n, got = 0;

	memcpy(d, "the frame that is sealed, forty-one bytes.", 42);
	CHECK(cast_seal(&s, 0x102, d, 42) && !memcmp(d, SEALED, 42));
	CHECK(cast_seal(&s, 0x102, d, 42) && !memcmp(d, "the frame that is sealed, forty-one bytes.", 42));
	CHECK(cast_seal(&s, 0x103, d, 42) && memcmp(d, SEALED, 42));
	CHECK(cast_annexb(au, sizeof au) && !memcmp(au, "\0\0\0\1\x67\1\0\0\0\1\x65\2\3", 13));
	CHECK(!cast_annexb(bad, sizeof bad) && bad[3] == 9 && !cast_annexb(bad, 3) && !cast_annexb(bad, 0));

	/* 5000 bytes: four packets, numbered through the count's turn, the mark on the last */
	for (size_t i = 0; i < sizeof frame; i++) frame[i] = (uint8_t)rnd();
	CHECK(cast_pieces(0) == 1 && cast_pieces(1) == 1 && cast_pieces(CAST_PIECE) == 1 && cast_pieces(CAST_PIECE + 1) == 2 && cast_pieces(5000) == 4);
	for (int i = 0; i < 4; i++) {
		n = cast_packet(&s, frame, sizeof frame, 0x1ff, i == 0, 0x1fe, 90000, i, pk);
		CHECK(n == (i < 3 ? CAST_PACKET - 4 : CAST_HEAD + 5000 - 3 * CAST_PIECE) && n <= CAST_PACKET);
		CHECK(pk[0] == 0x80 && pk[1] == (i == 3 ? 0x80 | 96 : 96));
		CHECK(pk[2] == (uint8_t)((0xfffe + i) >> 8) && pk[3] == (uint8_t)(0xfffe + i));
		CHECK(!memcmp(pk + 4, "\0\1\x5f\x90", 4) && !memcmp(pk + 8, "\0\0\xc3\x51", 4));
		CHECK(pk[12] == (i == 0 ? 0xc0 : 0x40) && pk[13] == 0xff && pk[14] == 0 && pk[15] == i && pk[16] == 0 && pk[17] == 3 && pk[18] == 0xfe);
		memcpy(back + got, pk + CAST_HEAD, n - CAST_HEAD);
		got += n - CAST_HEAD;
	}
	CHECK(got == sizeof frame && !memcmp(back, frame, got));
	CHECK(s.packets == 4 && s.octets == 5000 && s.seq == 2);
	CHECK(cast_packet(&s, frame, sizeof frame, 1, false, 0, 0, 4, pk) == 0 && cast_packet(&s, frame, sizeof frame, 1, false, 0, 0, -1, pk) == 0);
	CHECK(cast_packet(&s, frame, 0, 1, false, 0, 0, 0, pk) == CAST_HEAD && (pk[1] & 0x80));
	cast_report(&s, 0x0102030405060708ull, 0x11223344, pk);
	CHECK(!memcmp(pk, "\x80\xc8\0\6\0\0\xc3\x51\1\2\3\4\5\6\7\x08\x11\x22\x33\x44\0\0\0\5\0\0\x13\x88", CAST_REPORT));
}

static void feedback(void)
{
	cast_stream s = video();
	cast_feedback f;
	/* a receiver's report with nobody in it, a PLI, and CAST: checkpoint 9,
	 * two losses (frame 10 packets 2, 3 and 5; all of frame 11), 200 ms */
	uint8_t p[] = {
		0x80, 201, 0, 1, 0, 0, 0xc3, 0x52,
		0x81, 206, 0, 2, 0, 0, 0xc3, 0x52, 0, 0, 0xc3, 0x51,
		0x8f, 206, 0, 6, 0, 0, 0xc3, 0x52, 0, 0, 0xc3, 0x51, 'C', 'A', 'S', 'T', 9, 2, 0, 200,
		10, 0, 2, 0x05, 11, 0xff, 0xff, 0,
	};

	CHECK(cast_rtcp_read(p, sizeof p, &s, &f));
	CHECK(f.pli && f.has && f.checkpoint == 9 && f.delay_ms == 200 && f.losses == 2);
	CHECK(f.loss[0].frame == 10 && f.loss[0].piece == 2 && f.loss[0].more == 5 && f.loss[1].frame == 11 && f.loss[1].piece == 0xffff);
	/* for another stream: read, and nothing in it for this one */
	s.ssrc = 7;
	CHECK(cast_rtcp_read(p, sizeof p, &s, &f) && !f.pli && !f.has);
	s = video();
	/* more losses said than there are bytes */
	p[37] = 3;
	CHECK(!cast_rtcp_read(p, sizeof p, &s, &f));
	p[37] = 2;
	for (size_t cut = 0; cut < sizeof p; cut++) {
		uint8_t *c = malloc(cut ? cut : 1);

		memcpy(c, p, cut);
		if (cast_rtcp_read(c, cut, &s, &f)) CHECK(cut == 8 || cut == 20);
		free(c);
	}
	for (int i = 0; i < 200000; i++) {
		const size_t n = rnd() % 400;
		uint8_t *c = malloc(n ? n : 1);
		cast_reply r;

		if (i & 1) for (size_t k = 0; k < n; k++) c[k] = (uint8_t)rnd();
		else {
			memcpy(c, p, n < sizeof p ? n : sizeof p);
			if (n > sizeof p) memset(c + sizeof p, 0, n - sizeof p);
			for (int k = rnd() % 4; k > 0 && n; k--) c[rnd() % n] ^= (uint8_t)(1u << (rnd() & 7));
		}
		if (cast_rtcp_read(c, n, &s, &f)) CHECK(f.losses >= 0 && f.losses <= CAST_LOSSES);
		cast_answer((const char *)c, n, 3, &r);
		cast_annexb(c, n);
		free(c);
	}
}

/* ---- frames kept until the receiver has them (castsend) ------------------ */

static int g_out, g_last_piece, g_last_frame;
static void count(void *ctx, const uint8_t *pkt, size_t n)
{
	(void)ctx;
	if (n >= CAST_HEAD) { g_out++; g_last_frame = pkt[13]; g_last_piece = pkt[14] << 8 | pkt[15]; }
}

static cast_feedback said(int checkpoint, int frame, int piece, int more, bool pli)
{
	cast_feedback f = { .pli = pli, .has = true, .checkpoint = (uint8_t)checkpoint, .delay_ms = 200 };

	if (frame >= 0) { f.losses = 1; f.loss[0] = (cast_loss){ (uint8_t)frame, (uint16_t)piece, (uint8_t)more }; }
	return f;
}

static void sending(void)
{
	static uint8_t frame[4000];
	cast_stream s = video();
	cast_feedback f;
	castsend c;

	castsend_start(&c, &s, 200);
	castsend_tick(&c, 1, count, NULL);                       /* before any frame: nothing, and no fault */
	CHECK(g_out == 0);
	CHECK(castsend_room(&c));
	CHECK(!castsend_frame_out(&c, frame, sizeof frame, false, 0, 1000, count, NULL));     /* the first must be whole */
	CHECK(castsend_frame_out(&c, frame, sizeof frame, true, 0, 1000, count, NULL) && g_out == 3);
	CHECK(castsend_frame_out(&c, frame, 100, false, 3000, 1033, count, NULL) && g_out == 4 && g_last_frame == 1);
	/* nothing acknowledged yet (the checkpoint is "before 0"), frame 0 misses pieces 1 and 2 */
	f = said(255, 0, 1, 1, true);
	g_out = 0;
	CHECK(!castsend_heard(&c, &f, 0, 1040, count, NULL));                 /* a whole picture is on its way: no new one */
	CHECK(g_out == 2 && c.again == 2 && g_last_frame == 0 && g_last_piece == 2);
	/* within a round trip of the sending, the same word sends nothing; after it, again */
	c.rtt_ms = 50;
	g_out = 0;
	castsend_heard(&c, &f, 0, 1060, count, NULL);
	CHECK(g_out == 0);
	castsend_heard(&c, &f, 0, 1095, count, NULL);
	CHECK(g_out == 2);
	/* with no round trip known, one word that names a packet 64 times sends it once, and the same word a moment later nothing */
	c.rtt_ms = 0;
	f.losses = CAST_LOSSES;
	for (int i = 0; i < CAST_LOSSES; i++) f.loss[i] = (cast_loss){ 0, 1, 0 };
	g_out = 0;
	castsend_heard(&c, &f, 0, 1200, count, NULL);
	castsend_heard(&c, &f, 0, 1205, count, NULL);
	CHECK(g_out == 1);
	c.rtt_ms = 50;
	f = said(255, 0, 1, 1, true);
	/* all of a frame */
	f = said(255, 1, 0xffff, 0, false);
	g_out = 0;
	castsend_heard(&c, &f, 0, 2000, count, NULL);
	CHECK(g_out == 1 && g_last_frame == 1);
	/* a frame not made yet, and one long acknowledged: nothing */
	f = said(255, 7, 0, 0, false);
	g_out = 0;
	castsend_heard(&c, &f, 0, 3000, count, NULL);
	CHECK(g_out == 0);
	/* the checkpoint: frame 0 is forgotten, and a PLI now asks for a whole picture */
	f = said(0, -1, 0, 0, true);
	CHECK(castsend_heard(&c, &f, 0, 3000, count, NULL) && c.checkpoint == 0 && !c.f[0].used && c.f[1].used);
	f = said(0, 0, 0xffff, 0, false);
	g_out = 0;
	castsend_heard(&c, &f, 0, 4000, count, NULL);
	CHECK(g_out == 0);
	/* a receiver that names all of a frame as missing in every message: no more
	 * than CASTSEND_AGAIN_S packets go again in a second, and the next second has its own */
	{
		static uint8_t big[60 * CAST_PIECE];
		castsend d;
		cast_feedback all = said(255, 0, 0xffff, 0, false);
		int total = 0;

		castsend_start(&d, &s, 200);
		for (int i = 0; i < 8; i++) CHECK(castsend_frame_out(&d, big, sizeof big, i == 0, (uint32_t)i * 3000, 100, count, NULL));
		all.losses = 8;
		for (int i = 0; i < 8; i++) all.loss[i] = (cast_loss){ (uint8_t)i, 0xffff, 0 };
		g_out = 0;
		for (int t = 0; t < 50; t++) castsend_heard(&d, &all, 0, 1000 + t * 11, count, NULL);
		total = g_out;
		CHECK(total == CASTSEND_AGAIN_S);
		g_out = 0;
		castsend_heard(&d, &all, 0, 2100, count, NULL);
		CHECK(g_out == CASTSEND_AGAIN_S);
		castsend_end(&d);
	}
	/* a checkpoint never goes back */
	f = said(255, -1, 0, 0, false);
	castsend_heard(&c, &f, 0, 4000, count, NULL);
	CHECK(c.checkpoint >= 0);
	/* the newest frame's last packet again when nothing is asked for: after two round trips */
	g_out = 0;
	castsend_tick(&c, 2050, count, NULL);
	CHECK(g_out == 0);
	castsend_tick(&c, 2101, count, NULL);
	CHECK(g_out == 1 && g_last_frame == 1 && g_last_piece == 0);
	/* the round trip from the receiver's report: 0x8000 of 1/65536 s = 500 ms, held to the delay */
	f = said(0, -1, 0, 0, false);
	f.timed = true; f.lsr = 0x00010000; f.dlsr = 0x00004000;
	castsend_heard(&c, &f, 0x00014000 + 0x0c00, 5000, count, NULL);
	CHECK(c.rtt_ms == 46);
	castsend_heard(&c, &f, 0x00014000 + 0x8000, 5000, count, NULL);
	CHECK(c.rtt_ms == 200);
	/* room: CASTSEND_FRAMES not acknowledged and no more */
	for (int i = 2; castsend_room(&c); i++) CHECK(castsend_frame_out(&c, frame, 10, false, (uint32_t)i * 3000, 6000, count, NULL));
	CHECK(c.next - c.checkpoint - 1 == CASTSEND_FRAMES && !castsend_frame_out(&c, frame, 10, false, 0, 6000, count, NULL));
	/* its 8 bits are read against the last frame made */
	f = said((int)(c.next - 1) & 0xff, -1, 0, 0, false);
	castsend_heard(&c, &f, 0, 7000, count, NULL);
	CHECK(c.checkpoint == c.next - 1 && castsend_room(&c));
	g_out = 0;
	castsend_tick(&c, 99999, count, NULL);
	CHECK(g_out == 0);                                       /* all acknowledged: nothing goes again */
	castsend_end(&c);
}

/* ---- a whole stream with losses, on a clock of its own -------------------- */

#define L_FRAMES 300
#define L_PIECES 7
#define L_WIRE   4096
#define L_WORD   50                      /* the receiver's word, this far apart in ms */
#define L_HOLD   200                     /* what the OFFER says the receiver holds a frame */

static struct { int64_t at; uint8_t frame, piece; } l_wire[L_WIRE];
static int l_in, l_out;
static int64_t l_now;
static void to_wire(void *ctx, const uint8_t *pkt, size_t n)
{
	if (n < CAST_HEAD) return;
	l_wire[l_in % L_WIRE].at = l_now + *(const int *)ctx;
	l_wire[l_in % L_WIRE].frame = pkt[13];
	l_wire[l_in++ % L_WIRE].piece = pkt[15];
}

/* 300 pictures of seven packets, 30 a second. Every 40th packet that the
 * receiver still needs is lost, once in its life. `way`: ms each way.
 * `turn`: ms between two turns of the sender. The longest a lost packet was
 * away, in ms after it should have come, or -1 when something never came. */
static int64_t lossy(int way, int turn)
{
	static uint8_t frame[L_PIECES * CAST_PIECE];
	static bool has[L_FRAMES][L_PIECES], gone[L_FRAMES][L_PIECES];
	static int64_t gone_at[L_FRAMES][L_PIECES];
	struct { int64_t at; cast_feedback f; } word[64];
	int words = 0, heard = 0, needed = 0, lost = 0, cp = -1, top = -1, made = 0;
	int64_t worst = 0;
	cast_stream s = video();
	castsend c;

	memset(has, 0, sizeof has);
	memset(gone, 0, sizeof gone);
	l_in = l_out = 0;
	castsend_start(&c, &s, L_HOLD);
	c.rtt_ms = 2 * way;
	for (l_now = 0; l_now < 14000 && cp < L_FRAMES - 1; l_now++) {
		for (; l_out < l_in && l_wire[l_out % L_WIRE].at <= l_now; l_out++) {
			const int piece = l_wire[l_out % L_WIRE].piece;
			const int f = cp + (int8_t)(l_wire[l_out % L_WIRE].frame - (uint8_t)cp);

			if (f <= cp || f >= L_FRAMES || has[f][piece]) continue;
			if (++needed % 40 == 0 && !gone[f][piece]) { gone[f][piece] = true; gone_at[f][piece] = l_now; lost++; continue; }
			has[f][piece] = true;
			if (gone[f][piece] && l_now - gone_at[f][piece] > worst) worst = l_now - gone_at[f][piece];
			if (f > top) top = f;
			for (bool whole = true; whole && cp + 1 < L_FRAMES;) {
				for (int p = 0; p < L_PIECES; p++) whole = whole && has[cp + 1][p];
				if (whole) cp++;
			}
		}
		if (l_now % L_WORD == 0) {
			cast_feedback w = said(cp & 0xff, -1, 0, 0, false);

			for (int f = cp + 1; f <= top; f++)
				for (int p = 0; p < L_PIECES && w.losses < CAST_LOSSES; p++)
					if (!has[f][p]) w.loss[w.losses++] = (cast_loss){ (uint8_t)f, (uint16_t)p, 0 };
			word[words % 64].at = l_now + way;
			word[words++ % 64].f = w;
		}
		if (l_now % turn) continue;
		for (; heard < words && word[heard % 64].at <= l_now; heard++) castsend_heard(&c, &word[heard % 64].f, 0, l_now, to_wire, &way);
		while (made < L_FRAMES && made * 1000 / 30 <= l_now && castsend_room(&c) &&
		       castsend_frame_out(&c, frame, sizeof frame, made == 0, (uint32_t)made * 3000, l_now, to_wire, &way)) made++;
		castsend_tick(&c, l_now, to_wire, &way);
	}
	castsend_end(&c);
	CHECK(lost > 40);
	return cp == L_FRAMES - 1 ? worst : -1;
}

static void losses(void)
{
	int64_t w;

	/* A home's network, and one with a round trip of 80 ms: each packet is
	 * there again while its picture can still be shown. At most: 34 ms to the
	 * next picture, by which the loss is seen, 50 to the word, a round trip
	 * and a turn. */
	w = lossy(5, 5);
	CHECK(w > 0 && w <= L_HOLD);
	w = lossy(40, 5);
	CHECK(w > 0 && w <= L_HOLD);
	/* A round trip past the hold, and a sender that has a turn only each 150 ms:
	 * a packet comes too late for its picture, and none stays lost */
	CHECK(lossy(120, 5) > 0);
	CHECK(lossy(5, 150) > 0);
}

/* Only fresh receiver feedback drives the picture rate. A real RTT is
 * independent of the retransmission timer's playout-delay ceiling. */
static void pressure(void)
{
	castsend c = { .next = 1, .checkpoint = 0, .any = true, .delay_ms = 50 };
	cast_feedback f = { .pli = true };
	int value;

	CHECK(!castsend_pressure(&c, &f, 0, &value));   /* a PLI alone */
	f.timed = true;
	f.lsr = 2000;
	CHECK(!castsend_pressure(&c, &f, 1999, &value)); /* a negative RTT */
	castsend_heard(&c, &f, 2000 + 16384, 0, count, NULL);
	CHECK(c.rtt_ms == 50);
	CHECK(castsend_pressure(&c, &f, 2000 + 16384, &value) && value == 1); /* 250 ms */
	castsend_heard(&c, &f, 2000 + 8192, 50, count, NULL);
	CHECK(castsend_pressure(&c, &f, 2000 + 8192, &value) && value == 0);  /* 125 ms */
	castsend_heard(&c, &f, 2000 + 4096, 100, count, NULL);
	CHECK(castsend_pressure(&c, &f, 2000 + 4096, &value) && value == -1);
	f = said(255, -1, 0, 0, false);
	CHECK(!castsend_pressure(&c, &f, 0, &value));  /* a late checkpoint */
	f = said(0, -1, 0, 0, false);
	CHECK(castsend_pressure(&c, &f, 0, &value) && value == -1);
	c.next = 1 + CAST_WELL_FRAMES;
	CHECK(castsend_pressure(&c, &f, 0, &value) && value == 0);
	c.next = 1 + CAST_SLOW_FRAMES;
	CHECK(castsend_pressure(&c, &f, 0, &value) && value == 0);
	c.next++;
	CHECK(castsend_pressure(&c, &f, 0, &value) && value == 1);
}

/* The TV acknowledges pictures much more often than our reports give
 * it a new RTT. A light queue between reports must not erase a slow RTT. */
static void interleaved_feedback(void)
{
	castsend c = { .next = 1, .checkpoint = 0, .any = true, .delay_ms = 60 };
	zn_rate rate;
	int value = 0;

	zn_rate_reset(&rate, 30);
	for (int now = 0; now <= 5000; now += 50) {
		cast_feedback f = said(0, -1, 0, 0, false);
		/* 200 ms until the 2 s mark, then 20 ms. */
		uint32_t mid = 100 + (now < 2000 ? 13108u : 1311u);
		f.timed = now % CAST_REPORT_MS == 0;
		f.lsr = 100;
		castsend_heard(&c, &f, mid, now, count, NULL);
		CHECK(castsend_pressure(&c, &f, mid, &value));
		CHECK(value == (now < 2000 ? 1 : -1));
		CHECK(zn_rate_update(&rate, now, value) == (now < 1000 || now >= 5000 ? 30 : 15));
	}

	/* No more timed reports. A single high RTT expires after two report
	 * intervals, and cannot reduce the rate on its own. Then checkpoints
	 * alone must still detect a growing queue and its recovery. */
	for (int now = 0; now <= 6000; now += 50) {
		const bool full = now >= 1500 && now < 3000;
		if (now == 1500) c.next = CAST_SLOW_FRAMES + 2;
		cast_feedback f = said(now < 3000 ? 0 : (int)c.next - 1, -1, 0, 0, false);
		f.timed = now == 0;
		f.lsr = 100;
		castsend_heard(&c, &f, 13208u, now + 6000, count, NULL);
		CHECK(castsend_pressure(&c, &f, 13208u, &value));
		CHECK(value == (now < 2 * CAST_REPORT_MS || full ? 1 : -1));
		CHECK(zn_rate_update(&rate, now + 6000, value) == (now < 2500 || now >= 6000 ? 30 : 15));
	}
}

int main(void)
{
	interleaved_feedback();
	pressure();
	losses();
	sending();
	offer_and_answer();
	seal_and_packets();
	feedback();
	if (fails) { printf("zycaststream-check: %d failed\n", fails); return 1; }
	printf("zycaststream-check: ok\n");
	return 0;
}

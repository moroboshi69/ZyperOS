/* SPDX-License-Identifier: GPL-3.0-only */
/* See castsend.h. */
#include <stdlib.h>
#include <string.h>

#include "castsend.h"

void castsend_start(castsend *c, const cast_stream *s, int delay_ms)
{
	memset(c, 0, sizeof *c);
	c->s = *s;
	c->checkpoint = -1;
	c->key = -1;
	c->delay_ms = delay_ms;
	c->sample_ms = -1;
}

static void forget(castsend_frame *f)
{
	free(f->d);
	free(f->sent_ms);
	memset(f, 0, sizeof *f);
}

void castsend_end(castsend *c)
{
	for (int i = 0; i < CASTSEND_FRAMES; i++) forget(&c->f[i]);
}

bool castsend_room(const castsend *c)
{
	return c->next - c->checkpoint - 1 < CASTSEND_FRAMES;
}

static castsend_frame *kept(castsend *c, int64_t id)
{
	castsend_frame *f;

	if (id < 0) return NULL;
	f = &c->f[id % CASTSEND_FRAMES];
	return f->used && f->id == id ? f : NULL;
}

static void piece_out(castsend *c, castsend_frame *f, int piece, int64_t now_ms, castsend_out out, void *ctx)
{
	uint8_t pk[CAST_PACKET];
	const size_t n = cast_packet(&c->s, f->d, f->n, (uint32_t)f->id, f->whole, (uint32_t)(f->whole ? f->id : f->id - 1), f->ts, piece, pk);

	if (!n) return;
	f->sent_ms[piece] = now_ms;
	out(ctx, pk, n);
}

bool castsend_frame_out(castsend *c, const uint8_t *plain, size_t n, bool whole, uint32_t ts, int64_t now_ms,
                        castsend_out out, void *ctx)
{
	castsend_frame *f = &c->f[c->next % CASTSEND_FRAMES];

	/* The first frame is a whole picture, or the receiver has nothing to make it from */
	if (!castsend_room(c) || (c->next == 0 && !whole)) return false;
	forget(f);
	f->pieces = cast_pieces(n);
	f->d = malloc(n ? n : 1);
	f->sent_ms = calloc((size_t)f->pieces, sizeof f->sent_ms[0]);
	if (!f->d || !f->sent_ms) { forget(f); return false; }
	if (n) memcpy(f->d, plain, n);
	if (!cast_seal(&c->s, (uint32_t)c->next, f->d, n)) { forget(f); return false; }
	f->n = n;
	f->id = c->next++;
	f->ts = ts;
	f->whole = whole;
	f->used = true;
	if (whole) c->key = f->id;
	c->any = true;
	c->last_ts = ts;
	c->last_ms = now_ms;
	for (int i = 0; i < f->pieces; i++) piece_out(c, f, i, now_ms, out, ctx);
	return true;
}

/* Now, less when our report left, less how long the receiver held it. */
static int trip_ms(const cast_feedback *f, uint32_t ntp_mid)
{
	const uint32_t trip = ntp_mid - f->lsr - f->dlsr;

	return f->timed && trip < 0x80000000u ? (int)((uint64_t)trip * 1000 >> 16) : -1;
}

bool castsend_pressure(const castsend *c, const cast_feedback *f, uint32_t ntp_mid, int *pressure)
{
	const bool timed = trip_ms(f, ntp_mid) >= 0;
	const bool checkpoint = f->has && f->checkpoint == (uint8_t)c->checkpoint;
	const int64_t waiting = c->next - c->checkpoint - 1;

	/* An unchanged checkpoint is meaningful: the queue can grow behind it.
	 * Only a new measurement counts. Between timed reports the last RTT
	 * remains independent of the queue, however often the TV replies. */
	if (!c->any || (!timed && !checkpoint)) return false;
	if (c->sample_ms > CAST_SLOW_RTT_MS || waiting > CAST_SLOW_FRAMES) *pressure = 1;
	else if (waiting < CAST_WELL_FRAMES &&
	         (c->sample_ms < 0 ? checkpoint : c->sample_ms < CAST_WELL_RTT_MS)) *pressure = -1;
	else *pressure = 0;
	return true;
}

bool castsend_heard(castsend *c, const cast_feedback *f, uint32_t ntp_mid, int64_t now_ms, castsend_out out, void *ctx)
{
	const int ms = trip_ms(f, ntp_mid);
	if (ms >= 0) {
		c->rtt_ms = ms > c->delay_ms ? c->delay_ms : ms;
		c->sample_ms = ms;
		c->sample_at = now_ms;
	} else if (now_ms < c->sample_at || now_ms - c->sample_at >= 2 * CAST_REPORT_MS) {
		/* One missed report is allowed. Without fresh timing evidence
		 * only checkpoints can tell us about congestion or recovery. */
		c->sample_ms = -1;
	}
	if (f->has && c->next > 0) {
		const int64_t last = c->next - 1;
		/* Its 8 bits are the low ones of a frame not after the last made */
		const int64_t cp = last - ((last - f->checkpoint) & 0xff);

		for (int64_t id = c->checkpoint + 1; id <= cp; id++) {
			castsend_frame *k = kept(c, id);

			if (k) forget(k);
		}
		if (cp > c->checkpoint) c->checkpoint = cp;
		for (int i = 0; i < f->losses; i++) {
			const int64_t id = cp + ((f->loss[i].frame - cp) & 0xff);
			castsend_frame *k = id > cp ? kept(c, id) : NULL;

			if (!k) continue;
			for (int p = 0; p < k->pieces; p++) {
				bool missed = f->loss[i].piece == 0xffff || p == f->loss[i].piece;

				if (!missed && p > f->loss[i].piece && p - f->loss[i].piece <= 8) missed = f->loss[i].more >> (p - f->loss[i].piece - 1) & 1;
				/* Not within a round trip of its last sending, and never
				 * within CASTSEND_AGAIN_MS: one word can name a packet
				 * many times, and many words come in one moment */
				if (!missed || now_ms - k->sent_ms[p] < (c->rtt_ms > CASTSEND_AGAIN_MS ? c->rtt_ms : CASTSEND_AGAIN_MS)) continue;
				if (now_ms - c->again_from >= 1000) { c->again_from = now_ms; c->again_in = 0; }
				if (c->again_in >= CASTSEND_AGAIN_S) return f->pli && !(c->key > c->checkpoint);
				c->again_in++;
				piece_out(c, k, p, now_ms, out, ctx);
				c->again++;
			}
		}
	}
	/* A whole picture that is on its way answers the word already */
	return f->pli && !(c->key > c->checkpoint);
}

void castsend_tick(castsend *c, int64_t now_ms, castsend_out out, void *ctx)
{
	castsend_frame *k = kept(c, c->next - 1);
	const int wait = c->delay_ms / 20 > 2 * c->rtt_ms ? c->delay_ms / 20 : 2 * c->rtt_ms;

	if (!k || now_ms - k->sent_ms[k->pieces - 1] < wait) return;
	piece_out(c, k, k->pieces - 1, now_ms, out, ctx);
	c->again++;
}

bool castsend_last(const castsend *c, uint32_t *ts, int64_t *sent_ms)
{
	*ts = c->last_ts;
	*sent_ms = c->last_ms;
	return c->any;
}

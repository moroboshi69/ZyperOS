/* SPDX-License-Identifier: GPL-3.0-only */
/* How many bits a second a viewer's H.264 may have, by the browser's own
 * receiver reports (RTCP, RFC 3550 6.4.1): a sender that keeps to its rate on
 * a link with less room loses a part of each picture, the whole one asked for
 * instead too, and the picture stands for as long as that is so.
 *
 * The rules are draft-ietf-rmcat-gcc-02's, WebRTC's own control, for reports
 * that come about once a second and with each ask for a lost packet:
 *
 *   down   a tenth of the packets lost (its section 6), as soon as there are
 *          BITS_ENOUGH to say so. To 85 of a hundred of what arrived, which is
 *          what the link has (its section 5.5). Once is not enough: a break
 *          of a good link loses all for a moment and then nothing, and a full
 *          queue goes on losing. So twice within BITS_RUN_MS.
 *          Or the way there and back BITS_WAIT_MS longer than at its best,
 *          twice one after the other, which is a queue that grows (RFC 6817's
 *          target). Once is enough in a try, where one is expected.
 *          A picture that stands still sends little, and what arrives of it
 *          says nothing of the link: then from half the rate.
 *   up     a fiftieth lost at most and no such queue: by 8 of a hundred each
 *          second, not above one and a half of what arrived. From nine tenths
 *          of what was too much the last time on it is a try: by 2 of a
 *          hundred, so that its queue shows long before it is full and
 *          pictures fall out of it, and after way.h's wait, twice as long
 *          after each one that failed
 *   stay   between the two: a link that loses a little loses it at any rate
 *
 * A report's own share of lost packets is that of the time since the one
 * before it, and with an ask for each lost packet that is no time at all: it
 * says "none" between two that say "half". So the counts since the start of a
 * window are taken, of BITS_WINDOW_MS. A window after a change begins with the
 * first packet of the new rate. */
#ifndef ZYSTREAM_BITS_H
#define ZYSTREAM_BITS_H

#include <stdbool.h>
#include <stdint.h>

#include "way.h"

enum {
	BITS_WINDOW_MS = 500, BITS_WAIT_MS = 100, BITS_LEAST = 300,
	BITS_ENOUGH = 20,           /* WebRTC's kLimitNumPackets, for a share of loss */
	BITS_GONE = 5,              /* and two of 20 happen to a link that loses one of 100 */
	BITS_RUN_MS = 1000
};

typedef struct {
	int      most, kbps;        /* the whole rate, and this viewer's */
	int      top;               /* what the link had as it was too much, 0 for not known */
	int      wait_ms;           /* before the next try of that much */
	int64_t  down_ms, run_ms;   /* the last step down; the last loss that was the first */
	int      best_ms, back_ms;  /* the way there and back at its best, -1 for not known, and now */
	bool     late, late_before; /* the last way there and back was long, and the one before */
	int      steps;             /* down by that alone, one after the other */
	uint32_t sr;                /* the report of ours that measured it */
	bool     begun;             /* a window is open, from: */
	uint32_t highest, lost, bytes;
	int64_t  from_ms;           /* and before it opens, the time of the change */
} zs_bits;

/* What a report says, and what the sender knows to it */
typedef struct {
	uint32_t highest, lost;     /* the newest packet that arrived, how many were lost till then */
	uint32_t bytes;             /* what was sent up to that packet */
	int      back_ms;           /* the way there and back, -1 for not known */
	uint32_t sr;                /* and the report of ours that measured it */
} bits_said;

static inline int bits_in(const zs_bits *b, int kbps)
{
	return kbps > b->most ? b->most : kbps < BITS_LEAST ? BITS_LEAST : kbps;
}

/* Begin with packet number `next`, at what exact pictures came at in kbit/s,
 * 0 for not known */
static inline void bits_reset(zs_bits *b, int most, int link, uint32_t next, int64_t now)
{
	*b = (zs_bits){ .most = most, .kbps = most, .best_ms = -1, .highest = next, .from_ms = now };
	if (link) b->kbps = bits_in(b, link * 85 / 100);
}

/* Another size of picture has another whole rate */
static inline void bits_most(zs_bits *b, int most)
{
	if (most == b->most) return;
	if (b->kbps == b->most || b->kbps > most) b->kbps = most;
	b->most = most;
}

static inline bool bits_less(const zs_bits *b) { return b->kbps < b->most; }

/* True when the rate changed. `next` is the number of the next packet. */
static inline bool bits_report(zs_bits *b, int64_t now, const bits_said *s, uint32_t next)
{
	const int was = b->kbps;
	const int64_t ms = now - b->from_ms;
	const bool try = b->top && was * 10 >= b->top * 9;

	if ((int32_t)(s->highest - b->highest) < 0) return false;
	if (s->back_ms >= 0 && s->sr != b->sr) {
		b->sr = s->sr;
		b->back_ms = s->back_ms;
		if (b->best_ms < 0 || s->back_ms < b->best_ms) b->best_ms = s->back_ms;
		b->late_before = b->late;
		b->late = s->back_ms - b->best_ms >= BITS_WAIT_MS;
		if (!b->late) b->steps = 0;
	}
	const uint32_t of = s->highest - b->highest, gone = s->lost - b->lost;
	const bool first = !b->begun;
	const int64_t lost = of && gone <= of ? (int64_t)gone * 100 / of : 0;
	const int sent = first || ms <= 0 ? 0 : (int)((int64_t)(s->bytes - b->bytes) * 8 / ms), got = (int)((int64_t)sent * (100 - lost) / 100);

	const bool lossy = of >= BITS_ENOUGH && gone >= BITS_GONE && lost >= 10;
	if (!first && !lossy && ms < BITS_WINDOW_MS) return false;
	const bool again = lossy && b->run_ms && now - b->run_ms < BITS_RUN_MS;
	const bool full = again || (b->late && (b->late_before || try));

	b->begun = true;
	b->highest = s->highest;
	b->lost = s->lost;
	b->bytes = s->bytes;
	b->from_ms = now;
	if (lossy && !again) b->run_ms = now;
	if (first || !of) return false;
	if (full) {
		const int had = sent < was / 2 ? was / 2 : got;

		/* The same limit again, or another one */
		b->wait_ms = b->top && had * 10 >= b->top * 8 && had * 10 <= b->top * 12 ? b->wait_ms * 2 : WAY_WAIT_MS;
		if (b->wait_ms > WAY_WAIT_MOST) b->wait_ms = WAY_WAIT_MOST;
		b->down_ms = now;
		b->top = had < was ? had : was;
		b->kbps = bits_in(b, b->top * 85 / 100);
		b->begun = b->late = b->late_before = false;
		b->highest = next;
		/* Three such steps empty a queue. What stays long after them is
		 * the way itself, and its best from here on. */
		if (!again && ++b->steps == 3) {
			b->best_ms = b->back_ms;
			b->steps = 0;
		}
	} else if (lost <= 2 && b->back_ms - b->best_ms < BITS_WAIT_MS / 2) {
		const int up = was + (int)((int64_t)was * (try ? 2 : 8) * (ms > 1000 ? 1000 : ms) / 100000) + 1;

		if (was * 10 > b->top * 12) b->top = 0;
		if (up <= got + got / 2 && (up * 10 < b->top * 9 || now - b->down_ms >= b->wait_ms)) b->kbps = bits_in(b, up);
	}
	return b->kbps != was;
}

#endif

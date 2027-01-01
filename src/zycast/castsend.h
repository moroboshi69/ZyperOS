/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zycast/castsend.h: one stream's frames on their way to a Cast
 * receiver: each kept, sealed, until the receiver says that it has it, and
 * what is sent again on the receiver's word. No sockets and no clock here:
 * the caller gives the time and a function that sends.
 *
 * The rules are the receiver's side of the protocol read backwards, as its
 * makers' own sender has them (Open Screen's sender_impl.cc):
 *
 *   - Frames are numbered from 0, one after the other. A whole picture is
 *     made from itself, every other frame from the one before it.
 *   - The receiver's feedback names a checkpoint: it has that frame and all
 *     before it. Those are forgotten here.
 *   - It names packets it misses. One is sent again unless it was sent
 *     within the last round trip: the receiver's word may be older than the
 *     packet that is already on its way. Before a round trip is known, and
 *     when it is shorter, CASTSEND_AGAIN_MS stands in: a receiver that
 *     names one packet 64 times in every message gets it once.
 *   - With nothing named missing and frames still not acknowledged, the
 *     newest frame's last packet goes again after the longer of two round
 *     trips and a twentieth of the delay: a receiver that lost a frame's
 *     end does not know that there was one, and asks for nothing.
 *   - A whole picture is asked for (PLI) only once at a time: while one is
 *     on its way and not acknowledged, the word is not heard.
 *   - CASTSEND_FRAMES are kept at most. With that many not acknowledged the
 *     caller makes no new frame (castsend_room): a frame made and not sent
 *     would break the chain of the frames after it. */
#ifndef ZYCAST_CASTSEND_H
#define ZYCAST_CASTSEND_H

#include "caststream.h"

/* The TV status thresholds (main.c). Adaptive pacing uses the same
 * signals, but only when a receiver report arrives. */
#define CAST_SLOW_RTT_MS    150
#define CAST_SLOW_FRAMES    12
#define CAST_WELL_RTT_MS    100
#define CAST_WELL_FRAMES    6

#define CASTSEND_FRAMES 64
#define CASTSEND_AGAIN_S  256     /* and no more packets again in a second than this, whatever the receiver
                                  * names: about 3 Mbit, more than a picture's own most. A receiver that
                                  * names every frame as missing in every message would else have the
                                  * handheld send all 64 again a hundred times a second, in the middle of a game */
#define CASTSEND_AGAIN_MS 10      /* a packet goes again this far apart at least: the time between two
                                  * bursts of the protocol's own sender */

typedef void (*castsend_out)(void *ctx, const uint8_t *pkt, size_t n);

typedef struct {
	uint8_t *d;                  /* sealed */
	size_t   n;
	int64_t  id;
	uint32_t ts;
	bool     whole, used;
	int      pieces;
	int64_t *sent_ms;            /* each piece's last sending */
} castsend_frame;

typedef struct {
	cast_stream    s;
	castsend_frame f[CASTSEND_FRAMES];
	int64_t        next;         /* the next frame's number */
	int64_t        checkpoint;   /* the receiver has all up to this; -1 at the start */
	int64_t        key;          /* the newest whole picture, or -1 */
	int            rtt_ms, delay_ms; /* retransmission RTT, capped at the playout delay */
	int            sample_ms;       /* latest uncapped RTT for pacing, -1 when absent */
	int64_t        sample_at;       /* when that timed report arrived */
	long           again;        /* packets sent again, for a test */
	int64_t        again_from;   /* the second that is counted now began then, */
	int            again_in;     /* and so many went again in it */
	bool           any;          /* a frame went: */
	uint32_t       last_ts;      /* the newest one's time, */
	int64_t        last_ms;      /* and when it went first */
} castsend;

void castsend_start(castsend *c, const cast_stream *s, int delay_ms);
void castsend_end(castsend *c);
bool castsend_room(const castsend *c);
/* A frame, plain: sealed, kept and sent. False with no room or no memory. */
bool castsend_frame_out(castsend *c, const uint8_t *plain, size_t n, bool whole, uint32_t ts, int64_t now_ms,
                        castsend_out out, void *ctx);
/* The receiver's word. `ntp_mid` is the time now as a report's middle 32
 * bits, for the round trip. True when a whole picture is to be made. */
bool castsend_heard(castsend *c, const cast_feedback *f, uint32_t ntp_mid, int64_t now_ms, castsend_out out, void *ctx);
/* Just after castsend_heard. False for no usable measurement in this
 * report. +1 slow, -1 well, 0 between the two. */
bool castsend_pressure(const castsend *c, const cast_feedback *f, uint32_t ntp_mid, int *pressure);
/* What the passing of time alone asks for */
void castsend_tick(castsend *c, int64_t now_ms, castsend_out out, void *ctx);
/* The last frame's time, and when it went, for the sender's report; false before the first */
bool castsend_last(const castsend *c, uint32_t *ts, int64_t *sent_ms);

#endif

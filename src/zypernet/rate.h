/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_RATE_H
#define ZYPERNET_RATE_H

#include <stdbool.h>
#include <stdint.h>

/* A sender drops to a second cadence after sustained congestion. The
 * one-second window filters a single scene cut. Three good seconds avoid
 * switching back on a single clear report. These are policy choices, not
 * timers on the send path. Only fresh receiver feedback changes the rate. */
enum { ZN_RATE_SLOW_MS = 1000, ZN_RATE_CLEAR_MS = 3000, ZN_RATE_GAP_MS = 3000 };

typedef struct {
	int max_fps;
	bool slow;
	int64_t since, last_ms;
	int direction;
} zn_rate;

static inline void zn_rate_reset(zn_rate *r, int max_fps)
{
	*r = (zn_rate){ .max_fps = max_fps };
}

static inline int zn_rate_fps(const zn_rate *r)
{
	return r->slow ? (r->max_fps + 1) / 2 : r->max_fps;
}

/* +1 overloaded, -1 healthy, zero inconclusive. */
static inline int zn_rate_update(zn_rate *r, int64_t now_ms, int pressure)
{
	/* A quiet link is not evidence of either congestion or recovery. */
	if (r->max_fps < 2) return r->max_fps;
	if (now_ms < r->last_ms || now_ms - r->last_ms > ZN_RATE_GAP_MS) r->direction = 0;
	r->last_ms = now_ms;
	if (pressure != (r->slow ? -1 : 1)) {
		r->direction = 0;
	} else if (pressure != r->direction || now_ms < r->since) {
		r->direction = pressure;
		r->since = now_ms;
	} else if (now_ms - r->since >= (r->slow ? ZN_RATE_CLEAR_MS : ZN_RATE_SLOW_MS)) {
		r->slow = !r->slow;
		r->direction = 0;
	}
	return zn_rate_fps(r);
}

/* The capture's timebase is the audio clock. Never discard an encoded
 * H.264 reference frame. Choose the latest source before compression. */
static inline bool zn_rate_due(const zn_rate *r, int64_t at, int64_t last_at)
{
	return !r->slow || last_at < 0 || (at >= last_at && at - last_at >= 48000 / zn_rate_fps(r));
}

/* A publication can lag behind a refresh of the previous picture. Keep
 * the per-viewer RTP clock moving across refreshes and rate switches. */
static inline int64_t zn_video_stamp(int64_t at, int64_t last_at)
{
	if (last_at == INT64_MAX) return last_at;
	return at > last_at ? at : last_at + 1;
}

#endif

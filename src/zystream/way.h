/* SPDX-License-Identifier: GPL-3.0-only */
/* Which way a viewer's pictures go: as H.264, or each one exact (pixels.h).
 * Each viewer has its own, and H.264 is what it begins with.
 *
 * Exact pictures are for a link that carries all of them. One is on its way at
 * a time, so the time from its start to its acknowledgment - the sender's
 * work, the link, the browser's - is the time between two of them. With more
 * than WAY_KEEP hundredths of the capture's own period there are fewer than
 * nine pictures of each ten that the capture makes, and H.264 gives all ten
 * with a small part of the bytes. One second of that, by rate.h, and the
 * viewer has H.264 again.
 *
 * To exact pictures only by a trial. It sends the start of a picture that
 * stands ready, WAY_PART bytes of it, then twice that and so on for as long as
 * each part is there within one period, and ends with a whole one, which is
 * shown. The H.264 goes on beside it. So a slow link never has more before the
 * sound than two such parts. This is how a sender that uses less than its link
 * finds out what it carries (the probes of draft-ietf-rmcat-gcc-02, and the
 * slow start of RFC 9260, 7.2.1).
 *
 * The first trial is as the channel opens. After one that failed the next is
 * rate.h's three seconds later, and the wait doubles each time and when exact
 * pictures did not last, up to WAY_WAIT_MOST, so that a link that comes and
 * goes does not change the picture each time. That is WebRTC's own rule for
 * going up again (overuse_frame_detector.cc, kRampUpBackoffFactor, and
 * kStandardRampUpDelayMs for what lasted). */
#ifndef ZYSTREAM_WAY_H
#define ZYSTREAM_WAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../zypernet/rate.h"

enum {
	WAY_PART = 16364,           /* one message (pixels.c) */
	WAY_KEEP = 111,             /* a hundred for nine pictures of ten */
	WAY_WAIT_MS = ZN_RATE_CLEAR_MS, WAY_WAIT_MOST = 60000, WAY_LASTED_MS = 40000
};

typedef struct {
	bool    exact;
	size_t  part;               /* what the trial sends now, 0 for no trial */
	int     period_ms, wait_ms;
	int64_t since_ms;           /* exact pictures since, or the last trial's end */
	zn_rate late;
} zs_way;

static inline void way_reset(zs_way *w, int fps)
{
	*w = (zs_way){ .period_ms = 1000 / fps };
	zn_rate_reset(&w->late, fps);
}

/* H.264 from here on, and the wait before the next trial */
static inline void way_video(zs_way *w, int64_t now)
{
	const bool lasted = w->exact && now - w->since_ms >= WAY_LASTED_MS;

	w->wait_ms = lasted || !w->wait_ms ? WAY_WAIT_MS : w->wait_ms * 2;
	if (w->wait_ms > WAY_WAIT_MOST) w->wait_ms = WAY_WAIT_MOST;
	w->exact = false;
	w->part = 0;
	w->since_ms = now;
	zn_rate_reset(&w->late, w->late.max_fps);
}

static inline bool way_late(const zs_way *w, int64_t ms) { return ms * 100 > w->period_ms * WAY_KEEP; }

/* Exact pictures take `ms`, or one is on its way for that long already. True
 * when the viewer goes over to H.264 by it. */
static inline bool way_judge(zs_way *w, int64_t now, int64_t ms)
{
	zn_rate_update(&w->late, now, way_late(w, ms));
	if (!w->late.slow) return false;
	way_video(w, now);
	return true;
}

/* Whether a trial begins now */
static inline bool way_try(zs_way *w, int64_t now)
{
	if (w->exact || w->part || (w->wait_ms && now - w->since_ms < w->wait_ms)) return false;
	w->part = WAY_PART;
	return true;
}

/* A trial's part of a picture was there after `ms`, or is not after so long */
static inline void way_tried(zs_way *w, int64_t now, int64_t ms, bool whole)
{
	if (ms > w->period_ms) way_video(w, now);
	else if (!whole) w->part *= 2;
	else {
		w->exact = true;
		w->part = 0;
		w->since_ms = now;
		zn_rate_reset(&w->late, w->late.max_fps);
	}
}

/* The page is hidden, or shows again: what was on its way is no measure */
static inline void way_shown(zs_way *w)
{
	w->part = 0;
	zn_rate_reset(&w->late, w->late.max_fps);
}

#endif

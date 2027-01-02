/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_FRAMEPACE_H
#define ZYPERNET_FRAMEPACE_H

#include <stdbool.h>
#include <stdint.h>

/* One receiver, two outstanding pictures. Only a picture the browser
 * acknowledged measures round trip + decode + paint. Space new pictures
 * by half the smoothed time, so a steady receiver can use both slots
 * without filling a queue. Never slow input, sound or the emulation clock.
 * Call before sampling the latest source, never skip an encoded delta.
 * A time deadline also lets a paused game's final picture get through. */
enum { ZN_PACE_FLIGHT = 2 };
typedef struct {
	struct { uint32_t frame; long sent_ms; } pending[ZN_PACE_FLIGHT];
	unsigned count;
	long last_ms;
	uint32_t rtt_ms;
} zn_pace;

static inline void zn_pace_reset(zn_pace *s)
{
	*s = (zn_pace){0};
}

static inline bool zn_pace_due(const zn_pace *s, long now_ms)
{
	return (unsigned long)now_ms - (unsigned long)s->last_ms >= s->rtt_ms / ZN_PACE_FLIGHT;
}

static inline void zn_pace_sent(zn_pace *s, uint32_t frame, long now_ms)
{
	/* The transport enforces its own hard limit. Retain only the most
	 * recent samples if a client skips an acknowledgment. */
	if (s->count == ZN_PACE_FLIGHT) {
		s->pending[0] = s->pending[1];
		s->count--;
	}
	s->pending[s->count].frame = frame;
	s->pending[s->count++].sent_ms = now_ms;
	s->last_ms = now_ms;
}

static inline void zn_pace_ack(zn_pace *s, uint32_t frame, long now_ms)
{
	for (unsigned i = 0; i < s->count; i++) {
		if (s->pending[i].frame != frame) continue;
		unsigned long sample = (unsigned long)now_ms - (unsigned long)s->pending[i].sent_ms;
		/* A slow acknowledgment can include a temporarily suspended
		 * browser. Respond faster when it catches up. Ignore time going
		 * backwards. Socket expiry deals with a lost peer. */
		if (sample <= INT32_MAX) {
			uint64_t old = s->rtt_ms;
			s->rtt_ms = sample < old ? (old + sample) / 2 : (3 * old + sample + 2) / 4;
		}
		/* Acknowledgments cover earlier pictures too. */
		s->count -= i + 1;
		if (s->count) s->pending[0] = s->pending[i + 1];
		break;
	}
}

#endif

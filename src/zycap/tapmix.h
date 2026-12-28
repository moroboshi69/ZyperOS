/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYCAP_TAPMIX_H
#define ZYCAP_TAPMIX_H

/* A mix's frames as the readers have them, 16-bit stereo, from the format its
 * card was opened with, and the volume that was put on them taken off again.
 *
 * The speaker's volume is the codec's own, behind the ring: what is read is
 * the full sound at any level. A USB DAC's is a number in front of its mix
 * (/etc/asound.conf's softvol, "USB Playback Volume"), so what is read there is as
 * loud as the player has it, and a recording made with quiet headphones would be
 * quiet for good. The mix has 24 bits for 16 of sound: down to a 256th of
 * the volume nothing is lost by it, and below that it is left as it is.
 * Plain C, no alsa-lib: tools/zycap-check.c has it on any computer. */
#include <math.h>
#include <stdint.h>
#include <string.h>

typedef enum { TAP_NONE, TAP_S16, TAP_S24_3, TAP_S24, TAP_S32 } tap_fmt;

/* As /proc/asound names them */
static inline tap_fmt tap_named(const char *s)
{
	return !strcmp(s, "S16_LE") ? TAP_S16 : !strcmp(s, "S24_3LE") ? TAP_S24_3 : !strcmp(s, "S24_LE") ? TAP_S24 :
	       !strcmp(s, "S32_LE") ? TAP_S32 : TAP_NONE;
}

/* A frame of two */
static inline unsigned tap_bytes(tap_fmt f) { return f == TAP_S16 ? 4 : f == TAP_S24_3 ? 6 : f == TAP_NONE ? 0 : 8; }

#define TAP_ONE  65536u             /* no volume to take off */
#define TAP_MOST (256u * TAP_ONE)

/* What takes softvol's step off: 0 to 255 over -95.625 to 0 dB. At 0 it plays
 * silence, and there is nothing to make louder. */
static inline uint32_t tap_gain(long step)
{
	const double g = pow(10, 0.375 * (double)(255 - step) / 20) * TAP_ONE;

	return step <= 0 || step >= 255 ? TAP_ONE : g > TAP_MOST ? TAP_MOST : (uint32_t)(g + 0.5);
}

/* The gain that is on now, `ms` since the last call. Louder at once and
 * quieter late, never the other way round: what is in the ring was made with the
 * step before, for as long as the ring is, and made too loud it would be cut
 * off at the top. */
#define TAP_RING_MS 350
typedef struct { uint32_t is, next; int late; } tap_level;

static inline uint32_t tap_level_turn(tap_level *l, uint32_t want, int ms)
{
	if (!l->is || want <= l->is) {
		l->is = l->next = want;
		l->late = 0;
	} else {
		if (want != l->next) l->late = 0;
		l->next = want;
		if ((l->late += ms) >= TAP_RING_MS) {
			l->is = want;
			l->late = 0;
		}
	}
	return l->is;
}

static inline void tap_frames(tap_fmt f, const uint8_t *r, int16_t *to, unsigned n, uint32_t gain)
{
	if (f == TAP_S16 && gain == TAP_ONE) {
		memcpy(to, r, (size_t)n * 4);
		return;
	}
	for (unsigned i = 0; i < 2 * n; i++) {
		int32_t s;                     /* its top 24 bits */
		int64_t v;

		switch (f) {
		case TAP_S16:   s = (int16_t)(r[2 * i] | r[2 * i + 1] << 8) * 256; break;
		case TAP_S24_3: s = (int32_t)((uint32_t)r[3 * i] << 8 | (uint32_t)r[3 * i + 1] << 16 | (uint32_t)r[3 * i + 2] << 24) >> 8; break;
		case TAP_S24:   s = (int32_t)((uint32_t)r[4 * i] << 8 | (uint32_t)r[4 * i + 1] << 16 | (uint32_t)r[4 * i + 2] << 24) >> 8; break;
		default:        s = (int32_t)((uint32_t)r[4 * i + 1] << 8 | (uint32_t)r[4 * i + 2] << 16 | (uint32_t)r[4 * i + 3] << 24) >> 8; break;
		}
		v = ((int64_t)s * gain) >> 24;
		to[i] = (int16_t)(v > INT16_MAX ? INT16_MAX : v < INT16_MIN ? INT16_MIN : v);
	}
}

#endif

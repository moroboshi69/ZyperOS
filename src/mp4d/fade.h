/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MP4D_FADE_H
#define MP4D_FADE_H

/* The Sleep Timer's last minute: what plays goes quiet, evenly to the ear,
 * and is whole again at once when the timer is let go. By what is played, so
 * a pause does not count. Pure: tools/mp4sleep-check.c holds it. */
#include <stdint.h>

#define FADE_MOST_MS 60000
#define FADE_BACK_MS 200           /* whole again: soon, and no click */

typedef struct {
	float x;                   /* 1 whole, 0 gone; the level is its square */
	int   ms;                  /* the FADE followed, 0 none */
	float step;                /* of x a frame, at 1000 frames a second */
} fade;
#define FADE_WHOLE { 1, 0, 0 }

/* `ms` as it was last asked for; another one starts from where it is */
static inline void fade_to(fade *f, int ms)
{
	if (ms == f->ms) return;
	f->ms = ms;
	f->step = ms > 0 ? -f->x / (float)ms : 1.0f / FADE_BACK_MS;
}

/* `n` stereo frames at `rate`, in place; whole, they are left as they are */
static inline void fade_run(fade *f, int16_t *buf, int n, int rate)
{
	const float by = f->step * 1000 / (float)rate;

	if (!f->ms && f->x >= 1) return;
	for (int i = 0; i < n; i++) {
		f->x += by;
		if (f->x > 1) f->x = 1;
		if (f->x < 0) f->x = 0;
		buf[2 * i] = (int16_t)((float)buf[2 * i] * f->x * f->x);
		buf[2 * i + 1] = (int16_t)((float)buf[2 * i + 1] * f->x * f->x);
	}
}

#endif

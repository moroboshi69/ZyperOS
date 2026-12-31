/* SPDX-License-Identifier: GPL-3.0-only */
/* See mp4lock.h. */
#include "mp4lock.h"

bool mp4lock_passes(in_button b)
{
	return b == IN_VOLUP || b == IN_VOLDN;
}

void mp4lock_engage(mp4lock *l, unsigned now, bool pair_down)
{
	*l = (mp4lock){ .locked = true, .hold_ms = l->hold_ms, .music = l->music };
	l->armed = !pair_down;
	/* Lit at once, so locking is seen to happen and the way out is read. */
	l->lit_until = now + MP4_SHOW_MS;
	l->vol_until = l->power_until = now;
	l->now = now;
}

void mp4lock_wake(mp4lock *l, unsigned now)
{
	l->lit_until = now + MP4_SHOW_MS;
}

void mp4lock_power(mp4lock *l, unsigned now)
{
	if (l->music) l->power_until = l->vol_until = now + MP4_VOLUME_LIT_MS;
}

bool mp4lock_power_hint(const mp4lock *l)
{
	return l->locked && l->music && (int)(l->power_until - l->now) > 0;
}

float mp4lock_key(const mp4lock *l, int i)
{
	const float k = ds_out((float)(l->now - l->key[i].at) / DS_MS_PRESS);

	return l->key[i].from + ((float)l->key[i].down - l->key[i].from) * k;
}

float mp4lock_ring(const mp4lock *l)
{
	const float actual = mp4lock_progress(l);
	const float rest = 1 - ds_turn((float)(l->now - l->ring_at) / DS_MS_TURN);

	return actual + (1 - actual) * l->ring_from * rest;
}

bool mp4lock_moving(const mp4lock *l)
{
	return l->holding || (l->ring_from > 0 && l->now - l->ring_at <= DS_MS_TURN) ||
	       l->now - l->key[0].at <= DS_MS_PRESS || l->now - l->key[1].at <= DS_MS_PRESS;
}

bool mp4lock_step(mp4lock *l, unsigned now, const bool down[IN_COUNT],
                  const bool pressed[IN_COUNT])
{
	bool a = down[MP4_UNLOCK_A], b = down[MP4_UNLOCK_B];
	int k;

	l->now = now;
	if (!l->locked) return false;
	/* A volume key, pressed or still held: the bar's whole life from now.
	 * Pressed as well as down, for a tap let go inside one pass. Any other
	 * key pressed: the way out, for a moment, from now. */
	for (k = 0; k < IN_COUNT; k++) {
		if (mp4lock_passes((in_button)k) && (down[k] || pressed[k]))
			l->vol_until = now + MP4_VOLUME_LIT_MS;
		else if (!mp4lock_passes((in_button)k) && pressed[k])
			l->lit_until = now + MP4_SHOW_MS;
	}
	/* POWER with music: down, or its hold done, lights the lock screen and
	 * how to turn off for as long as the pill shows, as a volume key does
	 * for its bar (a press with music is no press until its hold is done) */
	if (down[IN_POWER] || pressed[IN_POWER]) mp4lock_power(l, now);
	if (!a && !b) l->armed = true;
	for (int i = 0; i < 2; i++) {
		bool on = l->armed && (i ? b : a);

		if (on == l->key[i].down) continue;
		l->key[i].from = mp4lock_key(l, i);
		l->key[i].at = now;
		l->key[i].down = on;
	}
	/* Sample the old ring before changing the hold. Keep the original
	 * unsigned tick so elapsed time works across wrap and at zero. */
	const bool holding = l->armed && a && b;
	if (holding != l->holding) {
		l->ring_from = mp4lock_ring(l);
		l->ring_at = now;
		l->holding = holding;
		if (holding) l->held_from = now;
	}
	if (l->holding && now - l->held_from >= mp4lock_hold(l)) {
		l->locked = false;
		l->holding = false;
		return true;
	}
	return false;
}

float mp4lock_progress(const mp4lock *l)
{
	float k;

	if (!l->locked || !l->holding) return 0;
	k = (float)(l->now - l->held_from) / (float)mp4lock_hold(l);
	return k < 0 ? 0 : k > 1 ? 1 : k;
}

unsigned mp4lock_hold(const mp4lock *l)
{
	return l->hold_ms ? l->hold_ms : MP4_UNLOCK_MS;
}

int mp4lock_held_ms(const mp4lock *l)
{
	unsigned t;

	if (!l->locked || !l->holding) return -1;
	t = l->now - l->held_from;
	return t >= mp4lock_hold(l) ? (int)mp4lock_hold(l) : (int)t;
}

bool mp4lock_lit(const mp4lock *l)
{
	return l->locked && (l->holding || (int)(l->lit_until - l->now) > 0);
}

bool mp4lock_awake(const mp4lock *l)
{
	return mp4lock_lit(l) || (l->locked && (int)(l->vol_until - l->now) > 0);
}

unsigned mp4lock_next(const mp4lock *l)
{
	unsigned next = (unsigned)-1;

	if (!l->locked) return next;
	if (l->holding) return 0;                  /* the pill fills */
	if ((int)(l->lit_until - l->now) > 0) next = l->lit_until - l->now;
	if ((int)(l->vol_until - l->now) > 0 && l->vol_until - l->now < next)
		next = l->vol_until - l->now;
	if (mp4lock_power_hint(l) && l->power_until - l->now < next) next = l->power_until - l->now;
	return next;
}

mp4c_said mp4chord_step(mp4chord *c, const bool down[IN_COUNT],
                        const bool pressed[IN_COUNT])
{
	/* Pressed as well as down, for a tap let go inside one pass */
	bool a = down[MP4_UNLOCK_A] || pressed[MP4_UNLOCK_A];
	bool b = down[MP4_UNLOCK_B] || pressed[MP4_UNLOCK_B];

	if (a && b && (pressed[MP4_UNLOCK_A] || pressed[MP4_UNLOCK_B])) {
		c->select = c->start = false;
		return MP4C_LOCK;
	}
	if (pressed[MP4_UNLOCK_A] && !b) c->select = true;
	if (pressed[MP4_UNLOCK_B] && !a) c->start = true;
	if (c->select && !down[MP4_UNLOCK_A]) {
		c->select = false;
		return MP4C_SELECT;
	}
	if (c->start && !down[MP4_UNLOCK_B]) {
		c->start = false;
		return MP4C_START;
	}
	return MP4C_NONE;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* The motor, run for an app: the rules (tools/pkrumble.h says why) */
#include "pkrumble.h"

#include "zyrun.h"

#include <string.h>

void pk_rumble_init(pk_rumble *r, long now)
{
	memset(r, 0, sizeof *r);
	r->budget = PK_RUMBLE_FULL_MS;
	r->at = now;
	r->read_next = now;
}

bool pk_rumble_reads(const pk_rumble *r, long now)
{
	return now - r->read_next >= 0;
}

void pk_lights_init(pk_lights *l)
{
	l->next = 0;
	l->any = false;
	l->took = l->dropped = 0;
}

const char *pk_lights_read(pk_lights *l, const unsigned char *buf, size_t n, long now)
{
	const char *line = NULL;
	size_t i;

	if (!buf || !n) return NULL;
	/* Not a whole number of records: nothing says where one begins */
	if (n % ZYRUN_LIGHTS_RECORD) {
		l->dropped += n / ZYRUN_LIGHTS_RECORD + 1;
		return NULL;
	}
	for (i = 0; i < n; i += ZYRUN_LIGHTS_RECORD) {
		const char *one = buf[i + 1] == ZYRUN_LIGHT_DONE ? "done" : buf[i + 1] == ZYRUN_LIGHT_CHEER ? "cheer" : NULL;

		if (buf[i] != ZYRUN_LIGHTS_MARK || !one || buf[i + 2] || buf[i + 3]) {
			l->dropped++;
			continue;
		}
		if (line) l->dropped++;
		line = one;
	}
	if (!line) return NULL;
	if (l->any && now < l->next) {
		l->dropped++;
		return NULL;
	}
	l->any = true;
	l->next = now + PK_LIGHTS_GAP_MS;
	l->took++;
	return line;
}

void pk_rumble_read(pk_rumble *r, const unsigned char *buf, size_t n, long now)
{
	size_t i;

	if (!buf || !n) return;
	r->read_next = now + PK_RUMBLE_READ_MS;
	/* Not a whole number of records: nothing says where one begins */
	if (n % ZYRUN_RUMBLE_RECORD) {
		r->dropped += n / ZYRUN_RUMBLE_RECORD + 1;
		return;
	}
	for (i = 0; i < n; i += ZYRUN_RUMBLE_RECORD) {
		const int pct = buf[i + 1], ms = buf[i + 2] | buf[i + 3] << 8;

		if (buf[i] != ZYRUN_RUMBLE_MARK || pct > 100 || ms > ZYRUN_RUMBLE_MS_MOST) {
			r->dropped++;
			continue;
		}
		r->wish = true;
		r->wish_pct = pct;
		r->wish_ms = ms;
		r->took++;
	}
}

bool pk_rumble_wishes(const pk_rumble *r)
{
	return r->wish;
}

/* The budget up to `now`: spent while the motor was on, back while it was
 * off, a run that ended since the last count both */
static void count(pk_rumble *r, long now)
{
	long on = 0, off = now - r->at;

	if (off < 0) off = 0;
	if (r->on) {
		on = (now - r->on_until < 0 ? now : r->on_until) - r->at;
		if (on < 0) on = 0;
		off -= on;
	}
	r->budget -= on;
	if (r->budget < 0) r->budget = 0;
	r->budget += off;
	if (r->budget > PK_RUMBLE_FULL_MS) r->budget = PK_RUMBLE_FULL_MS;
	r->at = now;
}

pk_rumble_act pk_rumble_step(pk_rumble *r, long now, int level_pct)
{
	pk_rumble_act act = { PK_RUMBLE_KEEP, 0, 0 };

	count(r, now);
	/* Its length is over */
	if (r->on && now - r->on_until >= 0) {
		r->on = false;
		act.what = PK_RUMBLE_STOP;
	}
	if (!r->wish) return act;
	r->wish = false;
	if (r->wish_pct > 0 && r->wish_ms > 0 && level_pct > 0) {
		const long ms = r->wish_ms < r->budget ? r->wish_ms : r->budget;

		if (ms >= PK_RUMBLE_LEAST_MS) {
			act.what = PK_RUMBLE_RUN;
			act.pct = r->wish_pct * (level_pct > 100 ? 100 : level_pct) / 100;
			if (act.pct < 1) act.pct = 1;
			act.ms = (int)ms;
			r->on = true;
			r->on_until = now + ms;
			r->runs++;
			return act;
		}
		/* Nothing left to run on */
		r->dropped++;
	}
	/* A stop, the level Off, or a budget spent: what runs stops */
	if (r->on) act.what = PK_RUMBLE_STOP;
	r->on = false;
	return act;
}

bool pk_rumble_halt(pk_rumble *r, long now)
{
	const bool was = r->on;

	count(r, now);
	r->on = false;
	r->wish = false;
	return was;
}

int pk_rumble_wait(const pk_rumble *r, long now)
{
	long w = -1, d;

	if (r->on) {
		d = r->on_until - now;
		w = d < 0 ? 0 : d;
	}
	if ((d = r->read_next - now) > 0 && (w < 0 || d < w)) w = d;
	if (r->wish) w = 0;
	return (int)w;
}

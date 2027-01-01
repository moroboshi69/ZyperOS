/* SPDX-License-Identifier: GPL-3.0-only */
/* See putdown.h. */
#include "putdown.h"

#include "idle.h"   /* IDLE_GAP_MS */

static const int PLAY[] = { 60, 120, 300, 600, 1800, 3600 };
#define PLAY_N ((int)(sizeof PLAY / sizeof PLAY[0]))

static bool past(unsigned now_ms, unsigned from_ms, int seconds)
{
	return now_ms - from_ms >= (unsigned)seconds * 1000u;
}

/* The home stays lit for this long where the screensaver has no part: Auto
 * Off's time, as it always was. 0 for good. */
static bool lit_over(const putdown *p, const putdown_set *set, const putdown_in *in, bool low, unsigned now_ms)
{
	int s = set->off_s;

	/* A low battery or a hot chip in the screensaver's place: never sooner
	 * than it would have come, and at Never the light goes there too. Work and
	 * a video keep the light at Never, as ever. */
	if (low && !in->work && !in->video && s < set->saver_s) s = set->saver_s;
	return s > 0 && past(now_ms, p->since_ms, s);
}

static bool play_over(putdown *p, const putdown_set *set, const putdown_in *in, unsigned now_ms)
{
	if (set->play_s == PUTDOWN_UNTIL_PRESS || (in->cable && set->cable_on)) {
		/* No end: the clock stays where the screensaver came, or weeks of
		 * it on a desk would wrap round to a home just touched */
		p->since_ms = now_ms - (unsigned)set->saver_s * 1000u;
		return in->cable && in->full;
	}
	return past(now_ms, p->since_ms, set->saver_s + set->play_s);
}

putdown_stage putdown_step(putdown *p, const putdown_set *set, const putdown_in *in, unsigned now_ms, bool *woke)
{
	/* In the dark nothing else can have the screen: a pass that took long
	 * there (a card read) is not somebody back */
	const bool gap = !p->started || (p->stage != PUTDOWN_DARK && now_ms - p->last_ms > IDLE_GAP_MS);
	const bool plug = p->started && in->cable != p->cable;
	const bool dimmed = p->started && (p->stage == PUTDOWN_DIM || p->stage == PUTDOWN_DARK);
	bool low;

	*woke = false;
	p->last_ms = now_ms;
	p->cable = in->cable;
	if (gap || in->input || in->hold || (plug && p->stage != PUTDOWN_SAVER)) {
		*woke = dimmed;
		p->started = true;
		p->stage = PUTDOWN_LIT;
		p->since_ms = now_ms;
		p->worked = p->watched = p->ended = false;
		return p->stage;
	}
	/* The cable came or went under the screensaver: it goes on, and the
	 * whole countdown starts from here, as Auto Off's did */
	if (plug) p->since_ms = now_ms;
	/* A low battery, a hot chip or nothing to show ends the screensaver, and
	 * it stays away until somebody is back, whatever the gauge says next. The
	 * home has this pass, lit: that is where a hot chip is said. The clock's
	 * times stay. */
	if (p->stage == PUTDOWN_SAVER && in->low) {
		p->ended = true;
		p->stage = PUTDOWN_LIT;
		return p->stage;
	}
	low = in->low || p->ended;

	if (in->work) {
		p->worked = true;
		p->worked_ms = now_ms;
	} else if (p->worked && p->stage == PUTDOWN_LIT) {
		/* Over with the home lit: a whole countdown from here */
		p->worked = false;
		p->since_ms = now_ms;
	}
	if (p->watched && !in->video && p->stage == PUTDOWN_LIT) p->since_ms = now_ms;
	p->watched = in->video;

	/* Work takes the place of the screensaver, as it always has */
	if (p->stage == PUTDOWN_SAVER && in->work) p->stage = PUTDOWN_LIT;

	if (p->stage == PUTDOWN_LIT) {
		if (set->saver_s <= 0 || in->work || in->video || low) {
			if (lit_over(p, set, in, low, now_ms)) { p->stage = PUTDOWN_DIM; p->dim_ms = now_ms; }
		} else if (past(now_ms, p->since_ms, set->saver_s)) {
			p->stage = PUTDOWN_SAVER;
			/* From the moment it comes, which is later than its time when
			 * something kept it from coming */
			p->since_ms = now_ms - (unsigned)set->saver_s * 1000u;
		}
	} else if (p->stage == PUTDOWN_SAVER) {
		if (play_over(p, set, in, now_ms)) {
			p->stage = PUTDOWN_DIM;
			p->dim_ms = now_ms;
		}
	} else if (p->stage == PUTDOWN_DIM) {
		if (now_ms - p->dim_ms >= PUTDOWN_DIM_MS) p->stage = PUTDOWN_DARK;
	}

	/* Dark, and the power with it: at once, or a whole Auto Off after the
	 * last of what worked. Never is never. */
	if (p->stage == PUTDOWN_DARK && !in->cable && !in->work && set->off_s > 0 &&
	    (!p->worked || past(now_ms, p->worked_ms, set->off_s)))
		p->stage = PUTDOWN_OFF;
	return p->stage;
}

int putdown_play_step(int seconds, int dir)
{
	int k;

	if (seconds == PUTDOWN_UNTIL_PRESS) return dir < 0 ? PLAY[PLAY_N - 1] : PUTDOWN_UNTIL_PRESS;
	if (dir < 0) {
		for (k = PLAY_N - 1; k >= 0; k--)
			if (PLAY[k] < seconds) return PLAY[k];
		return PLAY[0];
	}
	for (k = 0; k < PLAY_N; k++)
		if (PLAY[k] > seconds) return PLAY[k];
	return PUTDOWN_UNTIL_PRESS;
}

int putdown_play_kept(int kept, int saver_s, int off_s, bool new_card)
{
	if (kept >= 0) return kept;
	if (new_card) return PUTDOWN_PLAY_NEW_S;
	if (off_s <= 0) return PUTDOWN_UNTIL_PRESS;
	return saver_s > 0 && off_s > saver_s ? off_s - saver_s : PUTDOWN_PLAY_NEW_S;
}

int putdown_saver_kept(int kept_play, int saver_s, int off_s)
{
	return kept_play < 0 && off_s > 0 && saver_s >= off_s ? 0 : saver_s;
}

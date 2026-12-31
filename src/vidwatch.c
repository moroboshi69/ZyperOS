/* SPDX-License-Identifier: GPL-3.0-only */
/* See vidwatch.h. */
#include "vidwatch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vidplace.h"

bool vw_into_the_end(double at, double len)
{
	return len > 2 * VIDPLACE_EDGE && at >= len - VIDPLACE_EDGE && at <= len;
}

/* Watched by hand alone: it was never played here */
static bool by_hand(const vw_state *s) { return s->watched && !s->turn && s->at <= 0; }

bool vw_touched(const vw_state *s) { return !by_hand(s) && (s->turn > 0 || s->watched || s->at > 0); }

int vw_last(const vw_state *s, int n)
{
	int i, best = -1;

	/* The later one of two with the same turn: places kept before there
	 * were turns have none */
	for (i = 0; i < n; i++)
		if (vw_touched(&s[i]) && (best < 0 || s[i].turn >= s[best].turn)) best = i;
	return best;
}

int vw_next(const vw_state *s, int n)
{
	const int last = vw_last(s, n);
	int next = last + 1;

	/* Watched, and started again since: it goes on */
	if (last >= 0 && (!s[last].watched || s[last].at > 0)) return last;
	while (next < n && by_hand(&s[next])) next++;
	return next < n ? next : -1;
}

int vw_watched(const vw_state *s, int n)
{
	int i, w = 0;

	for (i = 0; i < n; i++) w += s[i].watched;
	return w;
}

bool vw_continue(const vw_state *s, int n, bool show, int item, vw_row *out)
{
	const int last = vw_last(s, n), next = vw_next(s, n);

	if (last < 0 || next < 0 || (!show && s[last].at <= 0)) return false;
	*out = (vw_row){ item, next, s[last].turn };
	return true;
}

static int newer(const void *a, const void *b)
{
	const vw_row *x = a, *y = b;

	if (x->turn != y->turn) return x->turn > y->turn ? -1 : 1;
	return x->item - y->item;
}

void vw_sort(vw_row *rows, int n)
{
	if (n > 1) qsort(rows, (size_t)n, sizeof *rows, newer);
}

void vw_write(const vw_state *s, char *out, int n)
{
	snprintf(out, (size_t)n, s->watched ? "%u 1" : "%u", s->turn);
}

void vw_read(const char *val, vw_state *s)
{
	char *end;
	unsigned long t = strtoul(val, &end, 10);

	s->turn = 0;
	s->watched = false;
	if (end == val || (*end && *end != ' ')) return;
	s->turn = (unsigned)t;
	s->watched = end[0] == ' ' && end[1] == '1' && !end[2];
}

double vw_load(int w, int h, int fps_milli)
{
	return w > 0 && h > 0 && fps_milli > 0 ? (double)w * h * fps_milli / 1000.0 : 0;
}

double vw_limit(double most, double load, bool too_big)
{
	if (load <= 0) return most;
	if (too_big) return most > 0 && most < load ? most : load;
	/* One as big as the smallest that was too big played fine: that said
	 * nothing of the others */
	return most > 0 && load >= most ? 0 : most;
}

static int limit_at(const vw_limits *l, const char *codec)
{
	int i;

	for (i = 0; i < l->n; i++)
		if (!strcmp(l->of[i].codec, codec)) return i;
	return -1;
}

bool vw_limits_get(const vw_limits *l, const char *codec, double *most)
{
	const int i = limit_at(l, codec);

	if (i < 0) return false;
	*most = l->of[i].most;
	return true;
}

void vw_limits_put(vw_limits *l, const char *codec, double most)
{
	int i = limit_at(l, codec);

	/* A name longer than its room would be found by no one */
	if (strlen(codec) >= sizeof l->of[0].codec) return;
	if (i < 0) {
		i = l->next;
		l->next = (l->next + 1) % VW_LIMITS;
		if (l->n < VW_LIMITS) l->n++;
	}
	snprintf(l->of[i].codec, sizeof l->of[i].codec, "%s", codec);
	l->of[i].most = most;
}

bool vw_minute_passed(vw_minute *m, bool fine, int index, unsigned shown, unsigned now)
{
	const bool on = fine && index == m->index && shown == m->shown;

	if (on && now - m->from < 60000) return false;
	*m = (vw_minute){ index, shown, now };
	return on;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* See clipfoot.h. Everything here is a color times its alpha, B in the low
 * byte, until the last step: the port's picture has its alpha straight. */
#include "clipfoot.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diatom_port.h"

static struct {
	uint8_t   *file;
	foot_head  h;
	const uint8_t *px[FOOT_PARTS];
	tape_word  word[FOOT_WORDS];
	int        sw, sh;
	uint32_t  *canvas;
	uint32_t  *out[2];            /* the one that is up is not the one that is drawn in */
	bool       whole[2];          /* it has all of `was`, but for the times and the bar */
	int        next;
	bool       up;
	uint64_t   covered, shown;
	clipfoot_look was;
	int        was_bar, was_sec;
	int       *col;               /* a column of the panel: the canvas's at its left, and how much of the next, of 256 */
} F;

void clipfoot_close(void)
{
	if (F.up) diatom_port_controls(NULL, 0, 0, 0, 0);
	free(F.file);
	free(F.canvas);
	free(F.col);
	free(F.out[0]);
	free(F.out[1]);
	memset(&F, 0, sizeof F);
}

static bool inside(const foot_rect *r, const foot_head *h)
{
	return r->w >= 0 && r->h >= 0 && r->x >= 0 && r->y >= 0 && r->w <= h->w && r->h <= h->h && r->x <= h->w - r->w && r->y <= h->h - r->h;
}

/* Its parts found in its `n` bytes; false where one is not whole */
static bool parts(size_t n)
{
	foot_head *h = &F.h;
	size_t at = sizeof *h;
	int i;

	if (n < sizeof *h) return false;
	memcpy(h, F.file, sizeof *h);
	if (memcmp(h->magic, FOOT_MAGIC, 4) || h->size != sizeof *h || h->w < 64 || h->h < 64 || h->w > 8192 || h->h > 8192 ||
	    h->bar_h < 1 || h->gap < 0 || h->gap > h->w)
		return false;
	for (i = 0; i < FOOT_STATES; i++)
		if (!inside(&h->band[i], h) || !inside(&h->row[i], h) || h->bar_h > h->row[i].h) return false;
	for (i = 0; i < FOOT_GLYPHS; i++)
		if (!(h->advance[i] >= 0 && h->advance[i] <= (float)h->w)) return false;   /* nor a number that is none */
	for (i = 0; i < 12; i++) if (!(h->big[i] >= 0 && h->big[i] <= (float)h->w)) return false;
	for (i = 0; i < 3; i++) if (!(h->about[i] >= 0 && h->about[i] <= (float)h->w)) return false;
	if (h->cut_x < 0 || h->cut_x > h->w || h->cut_h < 0 || h->cut_h > h->h) return false;
	for (i = 0; i < 6; i++) if (!memchr(h->line[i / 2][i % 2], 0, sizeof h->line[0][0])) return false;
	for (i = 0; i < FOOT_PARTS; i++) {
		const size_t size = (size_t)h->part[i].w * (size_t)h->part[i].h * 4;

		if (!inside(&h->part[i], h) || size > n - at) return false;
		F.px[i] = F.file + at;
		at += size;
	}
	for (i = 0; i < FOOT_WORDS; i++) {
		foot_word *w = &h->word[i];
		size_t size;

		if (w->w < 0 || w->h < 0 || w->w > TAPEWORDS_MAX_W || w->h > TAPEWORDS_MAX_H || w->cap_h < 0 || w->cap_y < 0) return false;
		size = (size_t)w->w * (size_t)w->h;
		if (size > n - at || memchr(w->s, 0, sizeof w->s) == NULL || (size && w->cap_h < 1)) return false;
		F.word[i] = (tape_word){ w->w, w->h, w->cap_y, w->cap_h, size ? F.file + at : NULL };
		at += size;
	}
	return at == n;
}

bool clipfoot_open(const char *path, int surface_w, int surface_h)
{
	FILE *f = path && *path ? fopen(path, "rb") : NULL;
	long n = 0;
	bool ok;

	clipfoot_close();
	if (!f) return false;
	if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && n < 64L << 20 && fseek(f, 0, SEEK_SET) == 0) F.file = malloc((size_t)n);
	ok = F.file && fread(F.file, 1, (size_t)n, f) == (size_t)n && parts((size_t)n);
	fclose(f);
	if (ok) {
		const size_t out = (size_t)surface_w * (size_t)surface_h * 4;

		F.sw = surface_w;
		F.sh = surface_h;
		ok = (F.canvas = malloc((size_t)F.h.w * (size_t)F.h.h * 4)) && (F.out[0] = malloc(out)) && (F.out[1] = malloc(out)) &&
		     (F.col = malloc((size_t)surface_w * 2 * sizeof *F.col));
		for (int x = 0; ok && x < surface_w; x++) {
			const double u = fmax(0, fmin(F.h.w - 1, (x + .5) * F.h.w / surface_w - .5));

			F.col[2 * x] = (int)u;
			F.col[2 * x + 1] = (int)((u - (int)u) * 256);
		}
	}
	if (!ok) clipfoot_close();
	return ok;
}

const char *clipfoot_word(foot_word_id id) { return F.file ? F.h.word[id].s : NULL; }
bool clipfoot_english(void) { return !F.file || F.h.en; }

const tape_word *clipfoot_drawn(const char *s)
{
	int i;

	for (i = 0; F.file && i < FOOT_WORDS; i++)
		if (F.word[i].px && !strcmp(F.h.word[i].s, s)) return &F.word[i];
	return NULL;
}

/* `s` over what is at `to`, `k` of 256 of it */
static inline void over(uint32_t *to, uint32_t s, int k)
{
	uint32_t d = *to, o = 0;
	int left, c;

	if (k < 256) {
		uint32_t a = 0;

		for (c = 0; c < 32; c += 8) a |= ((s >> c & 255) * (uint32_t)k + 128) >> 8 << c;
		s = a;
	}
	left = 255 - (int)(s >> 24);
	if (left == 255) return;
	for (c = 0; c < 32; c += 8) {
		const uint32_t v = (s >> c & 255) + ((d >> c & 255) * (uint32_t)left + 127) / 255;

		o |= (v > 255 ? 255 : v) << c;
	}
	*to = o;
}

static void put(foot_part p, int x, int y, double k)
{
	const foot_rect *r = &F.h.part[p];
	const uint32_t *s = (const uint32_t *)(const void *)F.px[p];
	const int by = (int)lround(k * 256);
	int i, j;

	if (by <= 0) return;
	for (j = y < 0 ? -y : 0; j < r->h && y + j < F.h.h; j++)
		for (i = x < 0 ? -x : 0; i < r->w && x + i < F.h.w; i++)
			over(&F.canvas[(size_t)(y + j) * (size_t)F.h.w + (size_t)(x + i)], s[(size_t)j * (size_t)r->w + (size_t)i], by);
}

static uint32_t times(const uint8_t c[4], double k)
{
	const double a = c[3] / 255.0 * k;

	return (uint32_t)lround(a * 255) << 24 | (uint32_t)lround(c[2] * a) << 16 | (uint32_t)lround(c[1] * a) << 8 | (uint32_t)lround(c[0] * a);
}

static void fill(const foot_rect *r, uint32_t c)
{
	int x, y;

	for (y = r->y; y < r->y + r->h; y++)
		for (x = r->x; x < r->x + r->w; x++) F.canvas[(size_t)y * (size_t)F.h.w + (size_t)x] = c;
}

/* A bar with round ends, its corners by the launcher's own rule (src/roundrect.h) */
static void bar(const foot_rect *in, int x0, int w, const uint8_t c[4], double k)
{
	const int h = F.h.bar_h, r = h / 2, y0 = in->y + (in->h - h) / 2;
	const uint32_t px = times(c, k);
	int x, y;

	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			const int a = 2 * (r - (x < w - 1 - x ? x : w - 1 - x)) - 1, b = 2 * (r - (y < h - 1 - y ? y : h - 1 - y)) - 1;

			if (a > 0 && b > 0 && a * a + b * b > 4 * r * r) continue;
			over(&F.canvas[(size_t)(y0 + y) * (size_t)F.h.w + (size_t)(x0 + x)], px, 256);
		}
}

/* A time's characters as parts, and how wide they are: "x \xc2\xb7 -" is one */
static double text(const char *s, double x, int down, double k, bool draw)
{
	for (; *s; s++) {
		const foot_part p = *s >= '0' && *s <= '9' ? FOOT_DIGIT + (foot_part)(*s - '0') : *s == '.' ? FOOT_POINT : *s == ':' ? FOOT_COLON
		                  : *s == '-' ? FOOT_MINUS : FOOT_SPEED;

		if (draw) put(p, (int)lround(x) + F.h.part[p].x, F.h.part[p].y + down, k);
		x += F.h.advance[p - FOOT_DIGIT];
	}
	return x;
}

void clipfoot_time(double sec, char out[24])
{
	const int t = sec > 0 ? (int)(sec + .5) : 0;

	snprintf(out, 24, "%d:%02d", t / 60, t % 60);
}

void clipfoot_exact(double sec, char out[24])
{
	const int t = sec > 0 ? (int)(sec * 100 + .01) : 0;

	snprintf(out, 24, "%d:%02d.%02d", t / 6000, t / 100 % 60, t % 100);
}

const char *clipfoot_line(int step, int line) { return F.file ? F.h.line[step][line] : ""; }

/* A time as large as the panel's heading, the same way */
static double large(const char *s, double x, bool draw)
{
	for (; *s; s++) {
		const int i = *s >= '0' && *s <= '9' ? *s - '0' : *s == '.' ? 10 : 11;
		const foot_rect *p = &F.h.part[FOOT_BIG + i];

		if (draw) put(FOOT_BIG + (foot_part)i, (int)lround(x) + p->x, p->y, 1);
		x += F.h.big[i];
	}
	return x;
}

/* Loop and Trim's panel, which comes down as the line at the top does */
static void panel(const clipfoot_look *l)
{
	const foot_part p = FOOT_CUT + (foot_part)l->step;
	char when[24];
	double x;

	if (l->cut <= 0) return;
	put(p, F.h.part[p].x, F.h.part[p].y - (int)lround((1 - l->cut) * F.h.cut_h), 1);
	if (l->cut < 1) return;
	clipfoot_exact(l->at, when);
	(void)large(when, F.h.w - F.h.cut_x - large(when, 0, false), true);
	if (l->step < 2) return;
	x = F.h.cut_x;
	for (int i = 0; i < 3; i++) {
		const foot_rect *q = &F.h.part[FOOT_CUT_FROM + i];

		if (q->w) put(FOOT_CUT_FROM + (foot_part)i, (int)lround(x) + q->x, q->y, 1);
		x += F.h.about[i];
		if (i == 2) break;
		clipfoot_exact(i ? l->to : l->from, when);
		x = large(when, x, true);
	}
}

/* The row's place: in the middle of the band while the keys are at the top */
static foot_rect row_at(const clipfoot_look *l)
{
	foot_rect r = F.h.row[l->keys];
	const foot_rect *b = &F.h.band[l->keys];

	r.y += (int)lround((b->y + (b->h - r.h) / 2 - r.y) * l->cut);
	return r;
}

/* An upright mark on the bar */
static void upright(const foot_rect *r, int x, const uint8_t c[4], double k)
{
	const int w = F.h.bar_h * 3 / 4, h = F.h.bar_h * 3, y0 = r->y + (r->h - h) / 2;
	const uint32_t px = times(c, k);

	for (int y = 0; y < h; y++)
		for (int i = x - w / 2; i < x - w / 2 + w; i++)
			if (y0 + y >= 0 && y0 + y < F.h.h && i >= 0 && i < F.h.w) over(&F.canvas[(size_t)(y0 + y) * (size_t)F.h.w + (size_t)i], px, 256);
}

/* The times and the bar: the row that moves */
static void row(const clipfoot_look *l)
{
	const foot_rect is = row_at(l), *r = &is;
	const int down = r->y - F.h.row[0].y;
	char at[24], left[24], t1[48];
	double x0, x1;
	int w, full;

	fill(r, times(F.h.ground, l->ctl));
	clipfoot_time(l->at, at);
	clipfoot_time(l->len - l->at, left);
	if (fabs(l->rate - 1.0) > .01) snprintf(t1, sizeof t1, "%gx%s", l->rate, left);
	else snprintf(t1, sizeof t1, "-%s", left);
	x0 = r->x + text(at, 0, 0, 0, false);
	x1 = r->x + r->w - text(t1, 0, 0, 0, false);
	(void)text(at, r->x, down, l->ctl, true);
	(void)text(t1, x1, down, l->ctl, true);
	x0 = lround(x0) + F.h.gap;
	w = (int)lround(x1) - F.h.gap - (int)x0;
	if (w < F.h.bar_h) return;
	full = (int)(w * fmax(0, fmin(1, l->len > 0 ? l->at / l->len : 0)) + .5);
	bar(r, (int)x0, w, F.h.track, l->ctl);
	if (l->to > 0 && l->len > 0) {
		/* A part: it has the color, its ends a mark each, and where the clip is another */
		const int a = (int)x0 + (int)lround(w * fmax(0, l->from / l->len)), b = (int)x0 + (int)lround(w * fmin(1, l->to / l->len));

		if (b - a >= F.h.bar_h) bar(r, a, b - a, F.h.fill, l->ctl);
		upright(r, a, l->cut > .5 ? F.h.mark : F.h.fill, l->ctl);
		upright(r, b, l->cut > .5 ? F.h.mark : F.h.fill, l->ctl);
		upright(r, (int)x0 + full, F.h.ink, l->ctl);
		return;
	}
	if (full > 0) bar(r, (int)x0, full < F.h.bar_h ? F.h.bar_h : full, l->plays ? F.h.fill : F.h.stands, l->ctl);
}

static void whole(const clipfoot_look *l)
{
	const foot_rect *p = F.h.part;
	const foot_part top = l->to > 0 ? FOOT_TOP_LOOPS : FOOT_TOP;

	memset(F.canvas, 0, (size_t)F.h.w * (size_t)F.h.h * 4);
	if (l->disc) put(FOOT_DISC, p[FOOT_DISC].x, p[FOOT_DISC].y, 1);
	if (l->ctl <= 0) return;
	/* Down from the screen's edge as it comes */
	if (l->cut < 1) put(top, p[top].x, p[top].y - (int)lround((1 - l->ctl) * p[top].h), 1);
	if (l->winds && l->cut <= 0) put(l->winds < 0 ? FOOT_REW : FOOT_FF, p[l->winds < 0 ? FOOT_REW : FOOT_FF].x, p[l->winds < 0 ? FOOT_REW : FOOT_FF].y, 1);
	fill(&F.h.band[l->keys], times(F.h.ground, l->ctl));
	row(l);
	put(l->keys, p[l->keys].x, p[l->keys].y, l->ctl * (1 - l->cut));
	panel(l);
}

const uint32_t *clipfoot_canvas(const clipfoot_look *l, int *w, int *h)
{
	if (!F.file) return NULL;
	whole(l);
	*w = F.h.w;
	*h = F.h.h;
	return F.canvas;
}

/* The canvas's rows from y0 to y1 at the panel's size, in `out`: four dots
 * about each, as the launcher's screen gets there; its alpha straight */
static void scaled(uint32_t *out, int y0, int y1)
{
	const int w = F.h.w, h = F.h.h;
	const double ky = (double)h / F.sh;
	const int from = (int)floor((y0 - 1) / ky), to = (int)ceil((y1 + 1) / ky);
	int x, y, c;

	for (y = from < 0 ? 0 : from; y < to && y < F.sh; y++) {
		const double v = fmax(0, fmin(h - 1, (y + .5) * ky - .5));
		const int ya = (int)v, yb = ya + 1 < h ? ya + 1 : ya;
		const uint32_t fy = (uint32_t)((v - ya) * 256), *a = F.canvas + (size_t)ya * (size_t)w, *b = F.canvas + (size_t)yb * (size_t)w;
		uint32_t *d = out + (size_t)y * (size_t)F.sw;

		for (x = 0; x < F.sw; x++) {
			const int xa = F.col[2 * x], xb = xa + 1 < w ? xa + 1 : xa;
			const uint32_t fx = (uint32_t)F.col[2 * x + 1];
			uint32_t v4[4], o;

			if (!(a[xa] | a[xb] | b[xa] | b[xb])) { d[x] = 0; continue; }
			for (c = 0; c < 4; c++) {
				const uint32_t top = (a[xa] >> c * 8 & 255) * (256 - fx) + (a[xb] >> c * 8 & 255) * fx;
				const uint32_t low = (b[xa] >> c * 8 & 255) * (256 - fx) + (b[xb] >> c * 8 & 255) * fx;

				v4[c] = (top * (256 - fy) + low * fy + 32768) >> 16;
			}
			o = v4[3] << 24;
			for (c = 0; c < 3 && v4[3]; c++) o |= (v4[c] * 255 / v4[3] > 255 ? 255 : v4[c] * 255 / v4[3]) << c * 8;
			d[x] = o;
		}
	}
}

void clipfoot_covered(uint64_t until)
{
	F.covered = until;
	F.up = false;
}

/* All but where it is */
static bool alike(const clipfoot_look *a, const clipfoot_look *b)
{
	return a->keys == b->keys && a->plays == b->plays && a->disc == b->disc && a->winds == b->winds && a->len == b->len && a->rate == b->rate &&
	       a->ctl == b->ctl && a->from == b->from && a->to == b->to && a->cut == b->cut && a->step == b->step;
}

void clipfoot_show(const clipfoot_look *l, uint64_t now)
{
	int at, sec;

	if (!l || (l->ctl <= 0 && !l->disc)) {
		if (F.up) diatom_port_controls(NULL, 0, 0, 0, 0);
		F.up = false;
		return;
	}
	if (!F.file || now < F.covered) return;
	at = l->len > 0 ? (int)lround(F.h.row[l->keys].w * l->at / l->len) : 0;
	sec = (int)(l->at + .5);
	if (F.whole[!F.next] && alike(l, &F.was)) {
		if (F.up && at == F.was_bar && (l->cut > 0 ? l->at == F.was.at : sec == F.was_sec)) return;
		/* As the films' player draws one: 30 a second */
		if (F.up && now - F.shown < 33) return;
		if (l->ctl > 0) row(l);
		if (l->cut > 0) {
			/* It says the time too, to the hundredth */
			memset(F.canvas, 0, (size_t)F.h.w * (size_t)F.h.cut_h * 4);
			panel(l);
		}
	} else {
		whole(l);
		F.whole[0] = F.whole[1] = false;
	}
	F.was = *l;
	F.was_bar = at;
	F.was_sec = sec;
	F.shown = now;
	if (F.whole[F.next]) {
		const foot_rect r = row_at(l);

		scaled(F.out[F.next], r.y, r.y + r.h);
		if (l->cut > 0) scaled(F.out[F.next], 0, F.h.cut_h);
	}
	else scaled(F.out[F.next], 0, F.h.h);
	F.whole[F.next] = true;
	diatom_port_controls((const uint8_t *)F.out[F.next], 0, 0, F.sw, F.sh);
	F.next = !F.next;
	F.up = true;
}

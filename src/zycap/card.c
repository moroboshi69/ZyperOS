/* SPDX-License-Identifier: GPL-3.0-only */
/* See card.h. */
#include "card.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UNITS 768.0                 /* a screen's height, in the file's pixels */

bool capcard_open(capcard *c, const char *path)
{
	uint8_t h[8];
	FILE *f = fopen(path, "rb");
	size_t n;

	memset(c, 0, sizeof *c);
	if (!f) return false;
	if (fread(h, 1, sizeof h, f) == sizeof h && !memcmp(h, "DTOV", 4)) {
		c->w = h[4] | h[5] << 8;
		c->h = h[6] | h[7] << 8;
		n = (size_t)c->w * (size_t)c->h * 4;
		if (c->w && c->h && c->w <= (int)CAP_MAX_W && c->h <= (int)CAP_MAX_H && (c->px = malloc(n)) &&
		    fread(c->px, 1, n, f) != n) {
			free(c->px);
			c->px = NULL;
		}
	}
	fclose(f);
	return c->px != NULL;
}

/* One color: b, g, r, each 0 to 255 */
typedef struct { double b, g, r; } bgr;

/* The part of the file that one pixel of the picture covers, x0 to x1 and y0 to
 * y1 in the file's pixels: its middle color. Outside the file it is `ground`. */
static bgr part(const capcard *c, bgr ground, double x0, double x1, double y0, double y1)
{
	bgr s = { 0, 0, 0 };
	double all = 0;

	for (int y = (int)(y0 < 0 ? 0 : y0); y < c->h && y < y1; y++) {
		const double tall = (y + 1 < y1 ? y + 1 : y1) - (y > y0 ? y : y0);

		for (int x = (int)(x0 < 0 ? 0 : x0); x < c->w && x < x1; x++) {
			const double k = tall * ((x + 1 < x1 ? x + 1 : x1) - (x > x0 ? x : x0));
			const uint8_t *p = c->px + ((size_t)y * (size_t)c->w + (size_t)x) * 4;

			if (k <= 0) continue;
			s.b += k * p[0];
			s.g += k * p[1];
			s.r += k * p[2];
			all += k;
		}
	}
	x0 = (x1 - x0) * (y1 - y0);
	s.b = (s.b + ground.b * (x0 - all)) / x0;
	s.g = (s.g + ground.g * (x0 - all)) / x0;
	s.r = (s.r + ground.r * (x0 - all)) / x0;
	return s;
}

/* BT.601, limited range, as every picture's (capshare.h) */
static uint8_t luma(bgr c)   { return (uint8_t)(16.5 + (65.481 * c.r + 128.553 * c.g + 24.966 * c.b) / 255); }
static uint8_t blue(bgr c)   { return (uint8_t)(128.5 + (-37.797 * c.r - 74.203 * c.g + 112.0 * c.b) / 255); }
static uint8_t red(bgr c)    { return (uint8_t)(128.5 + (112.0 * c.r - 93.786 * c.g - 18.214 * c.b) / 255); }

static void put(uint8_t *to, const cap_slot *is, uint32_t x, uint32_t y, bgr c)
{
	uint8_t *p = to + (size_t)y * is->w * (is->fmt == CAP_XRGB8888 ? 4 : is->fmt == CAP_RGB565 ? 2 : 1);

	if (is->fmt == CAP_XRGB8888) {
		p += (size_t)x * 4;
		p[0] = (uint8_t)(c.b + 0.5);
		p[1] = (uint8_t)(c.g + 0.5);
		p[2] = (uint8_t)(c.r + 0.5);
		p[3] = 0;
	} else if (is->fmt == CAP_RGB565) {
		const unsigned v = (unsigned)(c.r * 31 / 255 + 0.5) << 11 | (unsigned)(c.g * 63 / 255 + 0.5) << 5 | (unsigned)(c.b * 31 / 255 + 0.5);

		p[2 * x] = (uint8_t)v;
		p[2 * x + 1] = (uint8_t)(v >> 8);
	} else p[x] = luma(c);
}

/* Two by two pixels' color */
static void put_color(uint8_t *to, const cap_slot *is, uint32_t x, uint32_t y, bgr c)
{
	uint8_t *p = to + (size_t)is->w * is->h;

	if (is->fmt == CAP_NV12) {
		p += (size_t)y * is->w + 2 * (size_t)x;
		p[0] = blue(c);
		p[1] = red(c);
	} else {
		const size_t half = is->w / 2, at = (size_t)y * half + x;

		p[at] = blue(c);
		p[half * (is->h / 2) + at] = red(c);
	}
}

static void drawn(const capcard *c, uint8_t *to, const cap_slot *is)
{
	const double aspect = is->aspect ? is->aspect / 65536.0 : (double)is->w / is->h;
	/* The file's pixels in one of the picture's, whose own may not be square */
	const double sx = UNITS * aspect / is->w, sy = UNITS / is->h;
	const double left = c->w / 2.0 - is->w * sx / 2, top = c->h / 2.0 - is->h * sy / 2;
	const bgr ground = { c->px[0], c->px[1], c->px[2] };

	for (uint32_t y = 0; y < is->h; y++)
		for (uint32_t x = 0; x < is->w; x++)
			put(to, is, x, y, part(c, ground, left + x * sx, left + (x + 1) * sx, top + y * sy, top + (y + 1) * sy));
	if (is->fmt != CAP_NV12 && is->fmt != CAP_I420) return;
	for (uint32_t y = 0; y < is->h / 2; y++)
		for (uint32_t x = 0; x < is->w / 2; x++)
			put_color(to, is, x, y, part(c, ground, left + 2 * x * sx, left + 2 * (x + 1) * sx, top + 2 * y * sy, top + 2 * (y + 1) * sy));
}

static void plain(uint8_t *to, const cap_slot *is, size_t n)
{
	const size_t y = (size_t)is->w * is->h;

	if (is->fmt == CAP_NV12 || is->fmt == CAP_I420) {
		memset(to, 16, y);
		memset(to + y, 128, n - y);
	} else memset(to, 0, n);
}

const uint8_t *capcard_get(capcard *c, const cap_slot *is)
{
	const size_t n = cap_bytes(is);

	if (!n) return NULL;
	if (c->out && c->is.w == is->w && c->is.h == is->h && c->is.fmt == is->fmt && c->is.aspect == is->aspect) return c->out;
	if (n > c->out_n) {
		uint8_t *o = realloc(c->out, n);

		if (!o) return NULL;
		c->out = o;
		c->out_n = n;
	}
	c->is = *is;
	if (c->px) drawn(c, c->out, is);
	else plain(c->out, is, n);
	return c->out;
}

void capcard_close(capcard *c)
{
	free(c->px);
	free(c->out);
	memset(c, 0, sizeof *c);
}

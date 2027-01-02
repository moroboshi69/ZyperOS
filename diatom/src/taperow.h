/* SPDX-License-Identifier: GPL-3.0-only */
/* The rows of a tape's picture (tapelook.c), in whole numbers: what every
 * picture of it does for each of its dots. Eight or sixteen at a time on an
 * ARM core, one by one elsewhere and with TAPEROW_PLAIN, and the same to the
 * bit either way (test/tapelook_test.c holds the two against each other).
 *
 * The words' parts are parts of 1 as Q15: 32767 is all of it. A dot's color is
 * held there as its byte times 128. */
#ifndef DIATOM_TAPEROW_H
#define DIATOM_TAPEROW_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__aarch64__) && !defined(TAPEROW_PLAIN)
#define TAPEROW_NEON 1
#include <arm_neon.h>
#endif

/* test/taperow_test.c counts the dots that go through here */
#ifdef TAPEROW_COUNT
#define TAPEROW_WORK(N) (taperow_dots += (unsigned long)(N))
#else
#define TAPEROW_WORK(N) ((void)0)
#endif

/* ---- eight at a time ---- */

#ifdef TAPEROW_NEON
typedef int16x8_t q8;
static inline q8 q8_all(int v) { return vdupq_n_s16((int16_t)v); }
static inline q8 q8_at(const int16_t *p) { return vld1q_s16(p); }
static inline void q8_to(int16_t *p, q8 v) { vst1q_s16(p, v); }
static inline q8 q8_add(q8 a, q8 b) { return vqaddq_s16(a, b); }
static inline q8 q8_sub(q8 a, q8 b) { return vsubq_s16(a, b); }
static inline q8 q8_min(q8 a, q8 b) { return vminq_s16(a, b); }
static inline q8 q8_mul(q8 a, q8 b) { return vqrdmulhq_s16(a, b); }
static inline q8 q8_byte(const uint8_t *p) { return vreinterpretq_s16_u16(vshll_n_u8(vld1_u8(p), 7)); }
/* The mean of two bytes, and of four */
static inline q8 q8_two(const uint8_t *a, const uint8_t *b) { return vreinterpretq_s16_u16(vshlq_n_u16(vaddl_u8(vld1_u8(a), vld1_u8(b)), 6)); }
static inline q8 q8_four(const uint8_t *a, const uint8_t *b, const uint8_t *c, const uint8_t *d)
{
	return vreinterpretq_s16_u16(vshlq_n_u16(vaddw_u8(vaddw_u8(vaddl_u8(vld1_u8(a), vld1_u8(b)), vld1_u8(c)), vld1_u8(d)), 5));
}
/* `v` where `a` is `least` or more or `b` is anything, 0 elsewhere */
static inline q8 q8_where(q8 v, q8 a, int least, q8 b)
{
	return vandq_s16(v, vreinterpretq_s16_u16(vorrq_u16(vcgeq_s16(a, vdupq_n_s16((int16_t)least)), vcgtzq_s16(b))));
}
#else
typedef struct { int16_t v[8]; } q8;
#define Q8_EACH(E) q8 o; for (int i = 0; i < 8; i++) o.v[i] = (int16_t)(E); return o
static inline int q8_held(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
static inline q8 q8_all(int v) { Q8_EACH(v); }
static inline q8 q8_at(const int16_t *p) { Q8_EACH(p[i]); }
static inline void q8_to(int16_t *p, q8 v) { memcpy(p, v.v, sizeof v.v); }
static inline q8 q8_add(q8 a, q8 b) { Q8_EACH(q8_held(a.v[i] + b.v[i])); }
static inline q8 q8_sub(q8 a, q8 b) { Q8_EACH(a.v[i] - b.v[i]); }
static inline q8 q8_min(q8 a, q8 b) { Q8_EACH(a.v[i] < b.v[i] ? a.v[i] : b.v[i]); }
static inline q8 q8_mul(q8 a, q8 b) { Q8_EACH(q8_held((a.v[i] * b.v[i] + 16384) >> 15)); }
static inline q8 q8_byte(const uint8_t *p) { Q8_EACH(p[i] << 7); }
static inline q8 q8_two(const uint8_t *a, const uint8_t *b) { Q8_EACH((a[i] + b[i]) << 6); }
static inline q8 q8_four(const uint8_t *a, const uint8_t *b, const uint8_t *c, const uint8_t *d) { Q8_EACH((a[i] + b[i] + c[i] + d[i]) << 5); }
static inline q8 q8_where(q8 v, q8 a, int least, q8 b) { Q8_EACH(a.v[i] >= least || b.v[i] > 0 ? v.v[i] : 0); }
#undef Q8_EACH
#endif

/* A part as Q15, and one of a byte, whose 255 is all of it */
#define TR_Q(V)  ((int)((V) * 32767.0 + .5))
#define TR_QB(V) ((int)((V) * 32768.0 * 32768.0 / 32640.0 + .5))

/* A line smeared sideways: each dot with those `d` and twice `d` beside it and
 * the two over and under it, as `w` weighs them: itself, the nearer two
 * together, the farther two, the last two. `n` is a whole number of eights. */
static inline void taperow_soft(int16_t *restrict to, const uint8_t *row, const uint8_t *up, const uint8_t *dn, int n, int d, const int w[4])
{
	TAPEROW_WORK(n);
	const q8 w0 = q8_all(w[0]), w1 = q8_all(w[1]), w2 = q8_all(w[2]), w3 = q8_all(w[3]);

	for (int x = 0; x < n; x += 8) {
		const uint8_t *c = row + x;

		q8_to(to + x, q8_add(q8_add(q8_mul(q8_byte(c), w0), q8_mul(q8_two(c - d, c + d), w1)),
		                     q8_add(q8_mul(q8_two(c - 2 * d, c + 2 * d), w2), q8_mul(q8_two(up + x, dn + x), w3))));
	}
}

/* The words, or the bar, put in `n` dots of the picture: each loses `cut` of
 * its light and, the brighter it is, as much of `dim`; then it goes `lit` of
 * the way to the words' own color, blue, green and red each theirs. `times`
 * over. Its top byte stays. */
typedef struct { int16_t *cut, *dim, *lit[3]; } taperow_mask;

static inline void taperow_put(uint32_t *px, const taperow_mask *m, int n, int times)
{
	TAPEROW_WORK(n * times);
#ifdef TAPEROW_NEON
	const int16x8_t blue = vdupq_n_s16(250 << 7), rest = vdupq_n_s16(238 << 7), whole = vdupq_n_s16((int16_t)0xff80);

	for (int x = 0; x < n; x += 8) {
		uint8x8x4_t p = vld4_u8((const uint8_t *)(px + x));
		const int16x8_t cut = vld1q_s16(m->cut + x), dim = vld1q_s16(m->dim + x);
		const int16x8_t k0 = vld1q_s16(m->lit[0] + x), k1 = vld1q_s16(m->lit[1] + x), k2 = vld1q_s16(m->lit[2] + x);
		int16x8_t b = vreinterpretq_s16_u16(vshll_n_u8(p.val[0], 7)), g = vreinterpretq_s16_u16(vshll_n_u8(p.val[1], 7));
		int16x8_t r = vreinterpretq_s16_u16(vshll_n_u8(p.val[2], 7));

		for (int i = 0; i < times; i++) {
			const int16x8_t lum = vsraq_n_s16(vsraq_n_s16(vshrq_n_s16(r, 2), b, 2), g, 1);
			const int16x8_t less = vqrdmulhq_s16(vqrdmulhq_s16(lum, lum), dim);
			const int16x8_t all = vsubq_s16(vaddq_s16(cut, less), vqrdmulhq_s16(cut, less));

			b = vsubq_s16(b, vqrdmulhq_s16(b, all));
			g = vsubq_s16(g, vqrdmulhq_s16(g, all));
			r = vsubq_s16(r, vqrdmulhq_s16(r, all));
			b = vandq_s16(vaddq_s16(b, vqrdmulhq_s16(vsubq_s16(blue, b), k0)), whole);
			g = vandq_s16(vaddq_s16(g, vqrdmulhq_s16(vsubq_s16(rest, g), k1)), whole);
			r = vandq_s16(vaddq_s16(r, vqrdmulhq_s16(vsubq_s16(rest, r), k2)), whole);
		}
		p.val[0] = vshrn_n_u16(vreinterpretq_u16_s16(b), 7);
		p.val[1] = vshrn_n_u16(vreinterpretq_u16_s16(g), 7);
		p.val[2] = vshrn_n_u16(vreinterpretq_u16_s16(r), 7);
		vst4_u8((uint8_t *)(px + x), p);
	}
#else
#define TR_MUL(A, B) (((A) * (B) + 16384) >> 15)
	for (int x = 0; x < n; x++) {
		int c[3] = { (int)(px[x] & 255) << 7, (int)(px[x] >> 8 & 255) << 7, (int)(px[x] >> 16 & 255) << 7 };

		for (int i = 0; i < times; i++) {
			const int lum = (c[2] >> 2) + (c[0] >> 2) + (c[1] >> 1), less = TR_MUL(TR_MUL(lum, lum), m->dim[x]);
			const int all = m->cut[x] + less - TR_MUL(m->cut[x], less);

			for (int j = 0; j < 3; j++) {
				c[j] -= TR_MUL(c[j], all);
				c[j] = (c[j] + TR_MUL(((j ? 238 : 250) << 7) - c[j], m->lit[j][x])) & ~127;
			}
		}
		px[x] = (px[x] & 0xff000000u) | (uint32_t)(c[2] >> 7) << 16 | (uint32_t)(c[1] >> 7) << 8 | (uint32_t)(c[0] >> 7);
	}
#undef TR_MUL
#endif
}

/* ---- the picture itself ---- */

/* `b`, `k` of 256 of it, and `a` the rest: of each byte, 1 to 255 of them */
static inline void taperow_between(uint32_t *restrict to, const uint32_t *restrict a, const uint32_t *restrict b, int n, int k)
{
	const uint8_t *p = (const uint8_t *)a, *q = (const uint8_t *)b;
	uint8_t *o = (uint8_t *)to;
	int i = 0;

	TAPEROW_WORK(n);
#ifdef TAPEROW_NEON
	const uint8x16_t rest = vdupq_n_u8((uint8_t)(256 - k)), much = vdupq_n_u8((uint8_t)k);

	for (; i + 16 <= 4 * n; i += 16) {
		const uint8x16_t x = vld1q_u8(p + i), y = vld1q_u8(q + i);
		const uint16x8_t lo = vmlal_u8(vmull_u8(vget_low_u8(x), vget_low_u8(rest)), vget_low_u8(y), vget_low_u8(much));
		const uint16x8_t hi = vmlal_high_u8(vmull_high_u8(x, rest), y, much);

		vst1q_u8(o + i, vshrn_high_n_u16(vshrn_n_u16(lo, 8), hi, 8));
	}
#endif
	for (; i < 4 * n; i++) o[i] = (uint8_t)((p[i] * (256 - k) + q[i] * k) >> 8);
}

/* `b`, `k` of 256 of it, and `a` the rest */
static inline uint32_t taperow_two(uint32_t a, uint32_t b, uint32_t k)
{
	return (((a & 0xff00ffu) * (256 - k) + (b & 0xff00ffu) * k) >> 8 & 0xff00ffu) | (((a & 0xff00u) * (256 - k) + (b & 0xff00u) * k) >> 8 & 0xff00u);
}

/* Four dots of a row made wider or narrower: each the dot of the row `a`, and
 * `k` of 256 of the one after it. `near`: all four are within the four from the
 * first's on, `pick` and `much` are then theirs by the byte. */
typedef struct {
	uint8_t pick[16], much[16];
	int     a[4], k[4];
	int     near;
} taperow_from;

static inline void taperow_from_done(taperow_from *f)
{
	f->near = 1;
	for (int i = 0; i < 4; i++) {
		const int off = f->a[i] - f->a[0];

		if (off < 0 || off > 3) f->near = 0;
		for (int c = 0; c < 4; c++) {
			f->pick[4 * i + c] = (uint8_t)(4 * (off & 3) + c);
			f->much[4 * i + c] = (uint8_t)f->k[i];
		}
	}
}

/* `s` is read to five dots past the last one that is asked for */
static inline void taperow_span(uint32_t *restrict to, const uint32_t *restrict s, const taperow_from *f, int fours)
{
	TAPEROW_WORK(fours * 4);
	for (; fours > 0; fours--, f++, to += 4) {
#ifdef TAPEROW_NEON
		if (f->near) {
			const uint8x16_t pick = vld1q_u8(f->pick), much = vld1q_u8(f->much);
			const uint8x16_t a = vqtbl1q_u8(vld1q_u8((const uint8_t *)(s + f->a[0])), pick);
			const uint8x16_t b = vqtbl1q_u8(vld1q_u8((const uint8_t *)(s + f->a[0] + 1)), pick);
			const uint16x8_t lo = vmlal_u8(vmlsl_u8(vshll_n_u8(vget_low_u8(a), 8), vget_low_u8(a), vget_low_u8(much)), vget_low_u8(b), vget_low_u8(much));
			const uint16x8_t hi = vmlal_high_u8(vmlsl_high_u8(vshll_high_n_u8(a, 8), a, much), b, much);

			vst1q_u8((uint8_t *)to, vshrn_high_n_u16(vshrn_n_u16(lo, 8), hi, 8));
			continue;
		}
#endif
		for (int i = 0; i < 4; i++) to[i] = taperow_two(s[f->a[i]], s[f->a[i] + 1], (uint32_t)f->k[i]);
	}
}

/* A row's colors apart */
static inline void taperow_split(uint8_t *restrict r, uint8_t *restrict g, uint8_t *restrict b, const uint32_t *s, int n)
{
	int x = 0;

	TAPEROW_WORK(n);
#ifdef TAPEROW_NEON
	for (; x + 16 <= n; x += 16) {
		const uint8x16x4_t p = vld4q_u8((const uint8_t *)(s + x));

		vst1q_u8(b + x, p.val[0]);
		vst1q_u8(g + x, p.val[1]);
		vst1q_u8(r + x, p.val[2]);
	}
#endif
	for (; x < n; x++) {
		b[x] = (uint8_t)s[x];
		g[x] = (uint8_t)(s[x] >> 8);
		r[x] = (uint8_t)(s[x] >> 16);
	}
}

/* `a` gone `k` of 256 of the way to `b`, which is beside it */
static inline void taperow_near(uint8_t *restrict to, const uint8_t *a, const uint8_t *b, int n, int k)
{
	int x = 0;

	TAPEROW_WORK(n / 3);      /* one color of the three */
#ifdef TAPEROW_NEON
	const uint8x8_t by = vdup_n_u8((uint8_t)k);

	for (; k < 256 && x + 8 <= n; x += 8) {
		const uint8x8_t p = vld1_u8(a + x), q = vld1_u8(b + x), d = vshrn_n_u16(vmull_u8(vabd_u8(p, q), by), 8);

		vst1_u8(to + x, vbsl_u8(vcge_u8(q, p), vadd_u8(p, d), vsub_u8(p, d)));
	}
#endif
	for (; x < n; x++) to[x] = (uint8_t)(a[x] + (b[x] - a[x]) * k / 256);
}

/* The colors together again, `drain` of 256 of the way to their grey, at
 * `light` of 256, `top` the top byte */
static inline void taperow_join(uint32_t *restrict to, const uint8_t *r, const uint8_t *g, const uint8_t *b, int n, int drain, int light, uint32_t top)
{
	int x = 0;

	TAPEROW_WORK(n);
#ifdef TAPEROW_NEON
	const uint8x16_t gone = vdupq_n_u8((uint8_t)drain), left = vdupq_n_u8((uint8_t)(256 - drain)), lit = vdupq_n_u8((uint8_t)light);

#define TR_LOW(V) vget_low_u8(V)
#define TR_DRAINED(C) vshrn_high_n_u16(vshrn_n_u16(vmlal_u8(vmull_u8(TR_LOW(C), TR_LOW(left)), TR_LOW(even), TR_LOW(gone)), 8), \
                                       vmlal_high_u8(vmull_high_u8(C, left), even, gone), 8)
#define TR_LIT(C) vshrn_high_n_u16(vshrn_n_u16(vmull_u8(TR_LOW(C), TR_LOW(lit)), 8), vmull_high_u8(C, lit), 8)
	for (; drain < 256 && x + 16 <= n; x += 16) {
		uint8x16x4_t p = { { vld1q_u8(b + x), vld1q_u8(g + x), vld1q_u8(r + x), vdupq_n_u8((uint8_t)top) } };

		if (drain > 0) {
			const uint8x16_t two = vdupq_n_u8(2);
			const uint16x8_t lo = vmlal_u8(vaddl_u8(TR_LOW(p.val[2]), TR_LOW(p.val[0])), TR_LOW(p.val[1]), TR_LOW(two));
			const uint16x8_t hi = vmlal_high_u8(vaddl_high_u8(p.val[2], p.val[0]), p.val[1], two);
			const uint8x16_t even = vshrn_high_n_u16(vshrn_n_u16(lo, 2), hi, 2);

			p.val[0] = TR_DRAINED(p.val[0]);
			p.val[1] = TR_DRAINED(p.val[1]);
			p.val[2] = TR_DRAINED(p.val[2]);
		}
		if (light < 256) {
			p.val[0] = TR_LIT(p.val[0]);
			p.val[1] = TR_LIT(p.val[1]);
			p.val[2] = TR_LIT(p.val[2]);
		}
		vst4q_u8((uint8_t *)(to + x), p);
	}
#undef TR_LOW
#undef TR_DRAINED
#undef TR_LIT
#endif
	for (; x < n; x++) {
		const int even = (r[x] + 2 * g[x] + b[x]) >> 2;
		const int R = (r[x] * (256 - drain) + even * drain) >> 8, G = (g[x] * (256 - drain) + even * drain) >> 8;
		const int B = (b[x] * (256 - drain) + even * drain) >> 8;

		to[x] = top << 24 | (uint32_t)((R * light) >> 8) << 16 | (uint32_t)((G * light) >> 8) << 8 | (uint32_t)((B * light) >> 8);
	}
}

#endif

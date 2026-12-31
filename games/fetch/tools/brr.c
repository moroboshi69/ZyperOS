/* SPDX-License-Identifier: GPL-3.0-only */
/* Sound as the Super Nintendo keeps it: BRR, 16 samples in 9 bytes.
 *
 *   brr effect IN.raw OUT.brr          16-bit mono samples, played once
 *   brr music IN.wav OUT.bin OUT.inc   the loop for src/spc.asm: 24 kHz stereo,
 *                                      laid out for the lines of the picture
 *   brr silence OUT.bin OUT.inc        the same, with nothing to hear
 *
 * Each block is tried with each filter and each shift through the decoder's
 * own arithmetic, and the nearest is kept. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 24000
#define BANK 0x8000
#define PAIR 24                          /* bytes: six lines of four */
#define SPARE 34                         /* pairs a frame may take: again at a bank's end */
#define STEP (BANK / PAIR - SPARE)

typedef struct { int p1, p2; } Past;

static int clamp(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }
static int decode(int nibble, int shift, int filter, const Past *p)
{
	int s = (nibble * (1 << shift)) >> 1;
	const int p1 = p->p1, p2 = p->p2 >> 1;
	if (filter == 1) s += (p1 >> 1) + ((-p1) >> 5);
	else if (filter == 2) s += p1 - p2 + (p2 >> 4) + ((p1 * -3) >> 6);
	else if (filter == 3) s += p1 - p2 + ((p1 * -13) >> 7) + ((p2 * 3) >> 4);
	return (int16_t)(clamp(s) * 2);
}
static void block(const float *in, uint8_t *out, Past *past, int filters)
{
	double best = 1e30;
	Past keep = *past;
	for (int filter = 0; filter < filters; filter++)
		for (int shift = 0; shift < 13; shift++) {
			Past p = *past;
			uint8_t b[9] = { (uint8_t)(shift << 4 | filter << 2) };
			double off = 0;
			for (int i = 0; i < 16 && off < best; i++) {
				const int none = decode(0, shift, filter, &p);
				int n = (int)lrint((in[i] - none) / (1 << shift)), got = 0;
				double near = 1e30;
				for (int k = n - 1, use = 0; k <= n + 1; k++) {
					const int c = k < -8 ? -8 : k > 7 ? 7 : k, v = decode(c, shift, filter, &p);
					const double d = (in[i] - v) * (in[i] - v);
					if (d < near) { near = d; use = c; got = v; }
					if (k == n + 1) n = use;
				}
				off += near;
				b[1 + i / 2] |= (n & 15) << (i & 1 ? 0 : 4);
				p.p2 = p.p1;
				p.p1 = got;
			}
			if (off < best) { best = off; memcpy(out, b, 9); keep = p; }
		}
	*past = keep;
}
static uint8_t *load(const char *path, long *size)
{
	FILE *f = fopen(path, "rb");
	if (!f) { perror(path); exit(1); }
	fseek(f, 0, SEEK_END);
	*size = ftell(f);
	rewind(f);
	uint8_t *d = malloc(*size + 1);
	if (fread(d, 1, *size, f) != (size_t)*size) { perror(path); exit(1); }
	fclose(f);
	return d;
}
static FILE *out(const char *path)
{
	FILE *f = fopen(path, "wb");
	if (!f) { perror(path); exit(1); }
	return f;
}

static void effect(const char *from, const char *to)
{
	long size;
	const int16_t *s = (const int16_t *)load(from, &size);
	const long n = size / 2, blocks = (n + 15) / 16;
	Past p = { 0, 0 };
	FILE *f = out(to);
	for (long b = 0; b < blocks; b++) {
		float x[16];
		uint8_t o[9];
		for (int i = 0; i < 16; i++) x[i] = b * 16 + i < n ? s[b * 16 + i] : 0;
		block(x, o, &p, b ? 4 : 1);
		if (b == blocks - 1) o[0] |= 1;
		fwrite(o, 1, 9, f);
	}
	fclose(f);
}

/* The loop's samples at 24 kHz: round the loop's end as if it had none */
static float *resample(const uint8_t *d, long size, int side, long *count)
{
	long at = 12, n = 0;
	int channels = 0, rate = 0, bits = 0;
	const uint8_t *pcm = NULL;
	while (at + 8 <= size) {
		const uint32_t len = d[at + 4] | d[at + 5] << 8 | d[at + 6] << 16 | (uint32_t)d[at + 7] << 24;
		if (!memcmp(d + at, "fmt ", 4)) { channels = d[at + 10]; rate = d[at + 12] | d[at + 13] << 8 | d[at + 14] << 16; bits = d[at + 22]; }
		if (!memcmp(d + at, "data", 4)) { pcm = d + at + 8; n = len / (channels * bits / 8); break; }
		at += 8 + len + (len & 1);
	}
	if (!pcm || channels != 2 || (bits != 16 && bits != 24)) { fprintf(stderr, "brr: a stereo WAV of 16 or 24 bits, please\n"); exit(1); }
	const int by = bits / 8;
	float *x = malloc(n * sizeof *x);
	for (long i = 0; i < n; i++) {
		const uint8_t *s = pcm + (i * 2 + side) * by;
		x[i] = (int32_t)((uint32_t)s[by - 1] << 24 | s[by - 2] << 16 | (by == 3 ? s[0] << 8 : 0)) / 65536.f;
	}
	/* Whole blocks, so the loop is as long as the music to a sample */
	const long m = lrint((double)n * RATE / rate / 16) * 16;
	const double step = (double)n / m, cut = 0.96 / step;
	float *y = malloc(m * sizeof *y);
	for (long i = 0; i < m; i++) {
		const double t = i * step;
		const long c = (long)floor(t);
		double sum = 0, all = 0;
		for (long k = c - 47; k <= c + 48; k++) {
			const double u = t - k, w = 0.42 + 0.5 * cos(M_PI * u / 48.5) + 0.08 * cos(2 * M_PI * u / 48.5);
			const double h = (fabs(u) < 1e-9 ? cut : sin(M_PI * cut * u) / (M_PI * u)) * w;
			sum += h * x[((k % n) + n) % n];
			all += h;
		}
		y[i] = sum / all;
	}
	/* The chip's own interpolation takes from the treble: that much more of it */
	float *z = malloc(m * sizeof *z);
	for (long i = 0; i < m; i++) z[i] = 1.30f * y[i] - 0.15f * (y[(i + m - 1) % m] + y[(i + 1) % m]);
	free(x);
	free(y);
	*count = m;
	return z;
}

static void music(const char *from, const char *to, const char *inc)
{
	long pairs = STEP;
	uint8_t *brr[2];
	if (from) {
		long size, m = 0;
		uint8_t *d = load(from, &size);
		float *s[2], top = 0;
		for (int c = 0; c < 2; c++) s[c] = resample(d, size, c, &m);
		for (int c = 0; c < 2; c++) for (long i = 0; i < m; i++) if (fabsf(s[c][i]) > top) top = fabsf(s[c][i]);
		pairs = m / 16;
		double off = 0, all = 0;
		for (int c = 0; c < 2; c++) {
			Past p = { 0, 0 };
			brr[c] = malloc(pairs * 9);
			for (long i = 0; i < m; i++) s[c][i] *= 29000.f / top;
			/* The first block leans on nothing before it, so the loop closes */
			for (long b = 0; b < pairs; b++) {
				Past q = p;
				block(s[c] + b * 16, brr[c] + b * 9, &p, b ? 4 : 1);
				for (int i = 0; i < 16; i++) {
					const uint8_t *o = brr[c] + b * 9;
					const int n = (int8_t)(i & 1 ? o[1 + i / 2] << 4 : o[1 + i / 2] & 0xf0) >> 4, v = decode(n, o[0] >> 4, o[0] >> 2 & 3, &q);
					q.p2 = q.p1; q.p1 = v;
					off += (s[c][b * 16 + i] - v) * (s[c][b * 16 + i] - v);
					all += s[c][b * 16 + i] * s[c][b * 16 + i];
				}
			}
		}
		printf("music: %.2f s, %ld pairs, %.1f dB over what BRR loses\n", (double)m / RATE, pairs, 10 * log10(all / off));
	} else for (int c = 0; c < 2; c++) brr[c] = calloc(pairs, 9);
	const long banks = (pairs + STEP - 1) / STEP;
	FILE *f = out(to);
	for (long b = 0; b < banks; b++) {
		uint8_t bank[BANK] = { 0 };
		for (long k = 0; k < STEP + SPARE; k++) {
			const long at = (b * STEP + k) % pairs;
			if (b * STEP + k >= pairs + SPARE) break;
			for (int l = 0; l < 6; l++) {
				uint8_t *o = bank + k * PAIR + l * 4;
				o[0] = l + 1;
				memcpy(o + 1, brr[l / 3] + at * 9 + l % 3 * 3, 3);
			}
		}
		fwrite(bank, 1, BANK, f);
	}
	fclose(f);
	f = out(inc);
	fprintf(f, "; GENERATED by tools/brr.c\n.DEFINE MUSIC_BANKS %ld\n.DEFINE MUSIC_STEP %d\n.DEFINE MUSIC_LAST %ld\n",
	        banks, STEP * PAIR, (pairs - (banks - 1) * STEP) * PAIR);
	fclose(f);
}

int main(int argc, char **argv)
{
	if (argc == 4 && !strcmp(argv[1], "effect")) effect(argv[2], argv[3]);
	else if (argc == 5 && !strcmp(argv[1], "music")) music(argv[2], argv[3], argv[4]);
	else if (argc == 4 && !strcmp(argv[1], "silence")) music(NULL, argv[2], argv[3]);
	else { fprintf(stderr, "brr: see the top of tools/brr.c\n"); return 2; }
	return 0;
}

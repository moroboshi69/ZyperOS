/* SPDX-License-Identifier: GPL-3.0-only */
/* The sound's packer (src/zypernet/sound.c), and what tools/zypernet/sound-check.js
 * reads: a tone, a quiet tone, noise and full steps, each as it was, as
 * messages, and as this side reads them back.
 *
 *   zn-sound-check [DIR]     DIR/zn-sound.bin, .raw and .back */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/zypernet/sound.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define N 32000

/* How far under the sound what the packing adds is, in dB */
static double over_noise(const int16_t *a, const int16_t *b, size_t n)
{
	double s = 0, d = 0;

	for (size_t i = 400; i < n; i++) {
		s += (double)a[i] * a[i];
		d += (double)(a[i] - b[i]) * (a[i] - b[i]);
	}
	return 10 * log10(s / (d > 0 ? d : 1e-9));
}

int main(int argc, char **argv)
{
	static int16_t in[N], back[N];
	static const char *const name[] = { "a tone", "a quiet tone", "noise", "full steps" };
	static const double least[] = { 28, 24, 12, 5 };
	char path[512];
	FILE *f[3] = { NULL, NULL, NULL };
	unsigned seed = 7;

	for (int i = 0; i < 3 && argc > 1; i++) {
		snprintf(path, sizeof path, "%s/zn-sound.%s", argv[1], i == 0 ? "bin" : i == 1 ? "raw" : "back");
		if (!(f[i] = fopen(path, "wb"))) { perror(path); return 1; }
	}
	for (int kind = 0; kind < 4; kind++) {
		zn_snd s = { 0, 0 };
		size_t bytes = 0;

		for (int i = 0; i < N; i++) {
			seed = seed * 1103515245u + 12345u;
			in[i] = (int16_t)(kind < 2 ? (kind ? 300 : 12000) * sin(i * 2 * 3.14159265358979 * 441 / 32000)
			                  : kind == 2 ? (int)(seed >> 16 & 0x3FFF) - 8192 : (i / 40 & 1 ? 32767 : -32768));
		}
		/* Pieces of every even length, as a loaded machine makes them */
		for (size_t at = 0, k = 0; at < N; k++) {
			uint8_t m[ZN_SND_MAX];
			size_t n = 2 + k * 146 % ZN_SND_SAMPLES, len;
			uint32_t rate = 0;
			bool lost = false;

			n &= ~(size_t)1;
			if (n > N - at) n = N - at;
			len = zn_snd_pack(&s, in + at, n, 32000, at == 0, m);
			CHECK(len == ZN_SND_HEAD + n / 2);
			CHECK(zn_snd_unpack(m, len, back + at, N - at, &rate, &lost) == n && rate == 32000 && lost == (at == 0));
			CHECK(back[at + n - 1] == s.pred);
			bytes += len;
			if (f[0]) {
				uint8_t l[2] = { (uint8_t)len, (uint8_t)(len >> 8) };

				fwrite(l, 1, 2, f[0]);
				fwrite(m, 1, len, f[0]);
			}
			at += n;
		}
		if (over_noise(in, back, N) < least[kind]) {
			fails++;
			printf("FAIL %s: only %.1f dB over what the packing adds\n", name[kind], over_noise(in, back, N));
		}
		CHECK(bytes < N * 2 / 4 + 64 * 16);
		if (f[1]) fwrite(in, 2, N, f[1]);
		if (f[2]) fwrite(back, 2, N, f[2]);
	}
	{
		/* Nothing, an odd one, no rate, one too high: no message. What is
		 * not a message: refused */
		zn_snd s = { 0, 0 };
		uint8_t m[ZN_SND_MAX];
		uint32_t rate;
		bool lost;
		size_t len;

		CHECK(zn_snd_pack(&s, in, 0, 32000, false, m) == 0 && zn_snd_pack(&s, in, 1, 32000, false, m) == 0);
		CHECK(zn_snd_pack(&s, in, 64, 0, false, m) == 0 && zn_snd_pack(&s, in, 64, 70000, false, m) == 0);
		len = zn_snd_pack(&s, in, 5000, 48000, true, m);
		CHECK(len == ZN_SND_MAX && zn_snd_unpack(m, len, back, N, &rate, &lost) == ZN_SND_SAMPLES && rate == 48000 && lost);
		CHECK(zn_snd_unpack(m, ZN_SND_HEAD, back, N, &rate, &lost) == 0 && zn_snd_unpack(m, len, back, 10, &rate, &lost) == 0);
		m[6] = 89;
		CHECK(zn_snd_unpack(m, len, back, N, &rate, &lost) == 0);
	}
	for (int i = 0; i < 3; i++) if (f[i]) fclose(f[i]);
	if (fails) return 1;
	printf("sound: packed ok\n");
	return 0;
}

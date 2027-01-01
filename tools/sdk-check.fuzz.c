/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-sdk's damaged pictures: libzyper's picture decoder
 * (sdk/src/decode.c, with the stb_image it carries) given a few thousand
 * changed copies of four small pictures, a PNG, a baseline and a progressive
 * JPEG and a BMP. Each is opened whole or at a smaller size, and every pixel
 * it says it has is read.
 *
 *   sdk-check-fuzz BOMB PICTURE...
 *
 * And the decoder's memory. BOMB is a PNG whose header says 1 x 1 and whose
 * data inflates to 200 MB (tools/sdk-check.sh makes it): it is refused in
 * words, and the decoder never holds more than a few megabytes for it, by
 * its own count of every block it takes. So is a PNG that says its data is
 * a gigabyte long and has none. After every picture, opened or refused, the
 * decoder holds nothing, and a good picture uses a small part of what its
 * header lets it.
 *
 * tools/sdk-check.sh builds it with the address and undefined-behavior
 * sanitizers, so a read or a write past a buffer ends the run there; a
 * picture that does not open must say why. It builds it twice, with the
 * decoder's vector code and with its plain C alone (ZY_DECODE_PLAIN), and
 * with -fwrapv as the library itself is built: a damaged JPEG's sums wrap by
 * the build's own rule (sdk/src/decode.c says where and why). It links the decoder alone,
 * which touches no SDL: zy_error's sentence is kept here. The changes are
 * the same on every run (xorshift32 from one seed). */
#include "../sdk/src/internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRIES 3000

static char error[256];

void zy__fail(const char *format, ...)
{
	va_list ap;

	va_start(ap, format);
	vsnprintf(error, sizeof error, format, ap);
	va_end(ap);
}

/* A picture that is refused is a refusal, with the same sentence */
void zy__refuse(const char *format, ...)
{
	va_list ap;

	va_start(ap, format);
	vsnprintf(error, sizeof error, format, ap);
	va_end(ap);
}

static unsigned state = 0x9E3779B9u;

static unsigned next(void)
{
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return state;
}

static unsigned char *whole_file(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	unsigned char *bytes = NULL;
	long size = 0;

	*n = 0;
	if (!f) return NULL;
	if (fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 && (bytes = malloc((size_t)size)) &&
	    fread(bytes, 1, (size_t)size, f) == (size_t)size)
		*n = (size_t)size;
	fclose(f);
	if (!*n) {
		free(bytes);
		bytes = NULL;
	}
	return bytes;
}

/* A picture that says it is small and asks for memory without end: refused
 * in words, with no more than `most` bytes ever held for it */
static int bomb(const char *what, const unsigned char *bytes, size_t n, size_t most)
{
	size_t allowed, peak, held;
	unsigned char *px;
	int w, h;

	error[0] = '\0';
	px = zy__image_pixels(bytes, n, 0, &w, &h, NULL);
	zy__image_memory(&allowed, &peak, &held);
	free(px);
	if (px || !strstr(error, "more memory") || peak > most || held) {
		printf("  FAIL %s: %s, the decoder held %zu bytes at the most and holds %zu now (%s)\n", what,
		       px ? "it opened" : "refused", peak, held, error);
		return 1;
	}
	printf("  ok   %s is refused, and the decoder held %zu KB for it at the most, of the %zu KB its header allows: %s\n", what,
	       peak / 1024, allowed / 1024, error);
	return 0;
}

int main(int argc, char **argv)
{
	/* A PNG of 1 x 1 whose one piece of data says it is a gigabyte long */
	static const unsigned char LIAR[] = {
		0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0,
		0, 0, 0, 0, 0x3f, 0xff, 0xff, 0xff, 'I', 'D', 'A', 'T', 0x78, 0x01, 0, 0, 0, 0,
	};
	int f, fails = 0;
	size_t n;
	unsigned char *bytes;

	if (argc < 3) {
		fprintf(stderr, "usage: sdk-check-fuzz BOMB PICTURE...\n");
		return 2;
	}
	if (!(bytes = whole_file(argv[1], &n))) {
		printf("  FAIL %s could not be read\n", argv[1]);
		fails++;
	} else {
		fails += bomb("a PNG of 1 x 1 whose data inflates to 200 MB", bytes, n, 8u * 1024 * 1024);
		free(bytes);
	}
	fails += bomb("a PNG of 1 x 1 whose data says it is a gigabyte long", LIAR, sizeof LIAR, 1024 * 1024);
	for (f = 2; f < argc; f++) {
		size_t opened = 0, silent = 0, kept = 0, allowed = 0, peak = 0, held = 0;
		unsigned char *seed = whole_file(argv[f], &n);
		int i, w, h;

		if (!seed || !(bytes = malloc(n + 16))) {
			printf("  FAIL %s could not be read\n", argv[f]);
			fails++;
			continue;
		}
		/* As it is: it opens, or the copies below prove nothing */
		bytes = memcpy(bytes, seed, n);
		free(zy__image_pixels(bytes, n, 0, &w, &h, NULL));
		zy__image_memory(&allowed, &peak, &held);
		if (w < 1 || h < 1 || held || peak > allowed) {
			printf("  FAIL %s does not open as it is, or the decoder still holds %zu bytes: %s\n", argv[f], held, error);
			fails++;
		}
		for (i = 0; i < TRIES; i++) {
			size_t len = n, edits = 1 + next() % 8, e, p;
			volatile unsigned sum = 0;
			unsigned char *px;

			memcpy(bytes, seed, n);
			for (e = 0; e < edits; e++) {
				const size_t at = next() % len;

				switch (next() % 6) {
				case 0: bytes[at] ^= (unsigned char)(1u << (next() % 8)); break;
				case 1: bytes[at] = (unsigned char)next(); break;
				case 2: bytes[at] = next() % 2 ? 0xFF : 0x00; break;
				case 3: if (len > 16) len = 16 + next() % (len - 16); break;
				case 4: memset(bytes + at, (int)(next() % 256), len - at < 4 ? len - at : 4); break;
				default: memmove(bytes + at, bytes + at / 2, len - at < 9 ? len - at : 9); break;
				}
			}
			error[0] = '\0';
			px = zy__image_pixels(bytes, len, i % 3 ? 0 : 24, &w, &h, NULL);
			if (px) {
				for (p = 0; p < (size_t)w * (size_t)h * 4; p++) sum += px[p];
				opened++;
			} else if (!error[0]) {
				silent++;
			}
			free(px);
			zy__image_memory(NULL, NULL, &held);
			if (held) kept++;
		}
		if (silent || kept) {
			printf("  FAIL %s: of its changed copies %zu were refused with no reason, and after %zu the decoder still held memory\n",
			       argv[f], silent, kept);
			fails++;
		} else {
			printf("  ok   %s: %d changed copies, %zu still open and %zu are refused in words, none a crash, the decoder's "
			       "memory given back after each; as it is, it takes %zu KB of the %zu KB its header allows\n", argv[f], TRIES,
			       opened, (size_t)TRIES - opened, peak / 1024, allowed / 1024);
		}
		free(bytes);
		free(seed);
	}
	return fails ? 1 : 0;
}

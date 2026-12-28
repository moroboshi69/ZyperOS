/* SPDX-License-Identifier: MIT */
/* check-hyphen: words broken by the TeX project's patterns as the reader
 * carries them (data/hyph/), against how each language breaks them, and
 * every file of patterns with bytes changed at random under the sanitizers.
 *
 *     hyphen-check DATA_HYPH_DIR            check
 *     hyphen-check DATA_HYPH_DIR --print    write how each word is broken
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/hyphen.h"

static int failures;

static char *slurp(const char *dir, const char *lang, size_t *n)
{
	char path[1024];
	FILE *f;
	char *b;
	long len;

	snprintf(path, sizeof(path), "%s/%s.txt", dir, lang);
	if (!(f = fopen(path, "rb")))
		return NULL;
	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = malloc((size_t)len + 1);
	if (fread(b, 1, (size_t)len, f) != (size_t)len)
		len = 0;
	fclose(f);
	*n = (size_t)len;
	return b;
}

static void broken(bk_hyphen *h, const char *word, char *out)
{
	unsigned char can[128] = { 0 };
	size_t n = strlen(word), w = 0;

	bk_hyphen_word(h, word, n, can);
	for (size_t i = 0; i < n; i++) {
		out[w++] = word[i];
		if (can[i])
			out[w++] = '-';
	}
	out[w] = 0;
}

static const char *cases[][2] = {
	/* English: the first is the word TeX's own book breaks as its example.
	 * A break leaves two letters before it and, in English, Portuguese
	 * and French, three after: "Com-puter", not "Com-put-er". French does
	 * not break after "con", on purpose. */
	{ "en", "hy-phen-ation" }, { "en", "be-gin-ning" }, { "en", "con-sid-er-ing" }, { "en", "rab-bit" },
	{ "en", "as-so-ciate" }, { "en", "ta-ble" }, { "en", "Com-puter" }, { "en", "the" }, { "en", "into" },
	{ "en", "re-mark-able" }, { "en", "cu-rios-ity" }, { "en", "af-ter-wards" },
	{ "pt", "in-ter-rom-pesse" }, { "pt", "ci-dade" }, { "pt", "nar-ra-\xC3\xA7\xC3\xA3o" }, { "pt", "co-nhe\xC3\xA7o" },
	{ "es", "ca-ba-lle-ro" }, { "es", "as-ti-lle-ro" }, { "es", "co-rre-dor" },
	{ "fr", "conver-sa-tion" }, { "fr", "sin-gu-liers" }, { "fr", "at-ten-tion" },
	{ "de", "Sil-ben-tren-nung" }, { "de", "Ver-wand-lung" }, { "de", "un-ge-heue-ren" },
	{ "it", "av-ven-tu-re" }, { "it", "bu-rat-ti-no" },
};

int main(int argc, char **argv)
{
	static const char *langs[] = { "en", "es", "pt", "fr", "de", "it" };
	bk_hyphen *h[6] = { 0 };
	int print = argc == 3 && strcmp(argv[2], "--print") == 0;
	uint64_t rng = 3;
	long changed = 0;

	if (argc < 2) {
		fprintf(stderr, "usage: hyphen-check DATA_HYPH_DIR [--print]\n");
		return 2;
	}
	for (int l = 0; l < 6; l++) {
		size_t n;
		char *text = slurp(argv[1], langs[l], &n);

		h[l] = text ? bk_hyphen_load(text, n) : NULL;
		if (!h[l]) {
			fprintf(stderr, "check-hyphen: FAIL no patterns for %s\n", langs[l]);
			failures++;
		}
		/* The same file damaged: loaded or refused, and words broken with it */
		for (int k = 0; text && k < (l == 4 ? 30 : 300) && !print; k++) {
			char *copy = malloc(n), out[256];
			size_t len = k % 4 ? n : (size_t)((rng = rng * 6364136223846793005ull + 1) >> 33) % n;
			bk_hyphen *m;

			memcpy(copy, text, len);
			for (int hits = 0; hits < 6 && len; hits++) {
				rng = rng * 6364136223846793005ull + 1442695040888963407ull;
				copy[(rng >> 33) % len] = (char)(rng >> 20);
			}
			m = bk_hyphen_load(copy, len);
			broken(m, "hyphenation", out);
			broken(m, "\xC3\x89\xC3\xA7\xC3\xA3oxx\xE7\x8C\xAB", out);
			bk_hyphen_free(m);
			free(copy);
			changed++;
		}
		free(text);
	}
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		char word[128], got[256];
		size_t w = 0;
		int l = 0;

		while (strcmp(langs[l], cases[i][0]) != 0)
			l++;
		for (const char *p = cases[i][1]; *p; p++)
			if (*p != '-')
				word[w++] = *p;
		word[w] = 0;
		broken(h[l], word, got);
		if (print) {
			printf("%s %s\n", cases[i][0], got);
		} else if (strcmp(got, cases[i][1]) != 0) {
			fprintf(stderr, "check-hyphen: FAIL %s: wanted %s, got %s\n", cases[i][0], cases[i][1], got);
			failures++;
		}
	}
	/* Words that are not words: no fault, and never a break inside a character */
	for (int l = 0; l < 6; l++) {
		char got[512];

		broken(h[l], "", got);
		broken(h[l], "a", got);
		broken(h[l], "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", got);
		for (size_t i = 0; got[i]; i++)
			if (got[i] == '-' && ((unsigned char)got[i + 1] & 0xC0) == 0x80) {
				fprintf(stderr, "check-hyphen: FAIL %s: a break inside a character\n", langs[l]);
				failures++;
			}
		broken(h[l], "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz", got);
		bk_hyphen_free(h[l]);
	}
	if (print)
		return 0;
	if (failures) {
		fprintf(stderr, "check-hyphen: %d failed\n", failures);
		return 1;
	}
	printf("check-hyphen: PASS (%zu words in 6 languages, %ld damaged pattern files)\n", sizeof(cases) / sizeof(cases[0]), changed);
	return 0;
}

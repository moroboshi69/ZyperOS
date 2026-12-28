/* SPDX-License-Identifier: MIT */
/* hyphen.c: Liang's hyphenation over the TeX project's patterns
 * (hyphen.h). */
#include "hyphen.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LETTERS_MOST 48     /* a longer word is not broken */
#define PATTERN_MOST 32     /* letters in one pattern */

typedef struct {
	uint32_t key;           /* where its letters are in `bytes`; 0 for no entry */
	uint16_t key_n;
	uint32_t levels;        /* where its numbers are: one more than its letters */
} entry;

struct bk_hyphen {
	char *bytes;            /* every key and every pattern's numbers, one after another */
	size_t bytes_n, bytes_room;
	entry *table;
	size_t slots;           /* a power of two */
	int left, right;        /* the fewest letters before and after a break */
	int longest;            /* the longest pattern, in letters */
};

static uint32_t hash(const char *s, size_t n)
{
	uint32_t h = 2166136261u;

	for (size_t i = 0; i < n; i++)
		h = (h ^ (unsigned char)s[i]) * 16777619u;
	return h;
}

static const entry *find(const bk_hyphen *h, const char *key, size_t n)
{
	for (size_t at = hash(key, n) & (h->slots - 1);; at = (at + 1) & (h->slots - 1)) {
		const entry *e = &h->table[at];

		if (!e->key)
			return NULL;
		if (e->key_n == n && memcmp(h->bytes + e->key, key, n) == 0)
			return e;
	}
}

static char *room(bk_hyphen *h, size_t n)
{
	if (h->bytes_n + n > h->bytes_room) {
		size_t want = (h->bytes_room + n) * 2 + 4096;
		char *more = realloc(h->bytes, want);

		if (!more)
			return NULL;
		h->bytes = more;
		h->bytes_room = want;
	}
	h->bytes_n += n;
	return h->bytes + h->bytes_n - n;
}

/* Keep a key with its numbers; false with no memory. `key` may be in
 * h->bytes itself, so it is copied before the room is made. */
static int keep(bk_hyphen *h, const char *key, size_t key_n, const unsigned char *levels, size_t levels_n)
{
	char copy[PATTERN_MOST * 4 + 8];
	char *to;
	size_t at;

	if (key_n > sizeof(copy) || find(h, key, key_n))
		return 1;
	memcpy(copy, key, key_n);
	if (!(to = room(h, key_n + levels_n)))
		return 0;
	memcpy(to, copy, key_n);
	memcpy(to + key_n, levels, levels_n);
	for (at = hash(copy, key_n) & (h->slots - 1); h->table[at].key; at = (at + 1) & (h->slots - 1))
		;
	h->table[at].key = (uint32_t)(to - h->bytes);
	h->table[at].key_n = (uint16_t)key_n;
	h->table[at].levels = (uint32_t)(to + key_n - h->bytes);
	return 1;
}

bk_hyphen *bk_hyphen_load(const char *text, size_t n)
{
	bk_hyphen *h = calloc(1, sizeof(*h));
	size_t lines = 1, kept = 0;

	if (!h)
		return NULL;
	for (size_t i = 0; i < n; i++)
		lines += text[i] == '\n';
	for (h->slots = 64; h->slots < lines * 2; h->slots *= 2)
		;
	h->table = calloc(h->slots, sizeof(*h->table));
	h->left = 2;
	h->right = 3;
	/* Offset 0 means "no entry": the first byte is never a key's */
	if (!h->table || !room(h, 1)) {
		bk_hyphen_free(h);
		return NULL;
	}
	for (size_t i = 0; i < n;) {
		const char *line = text + i;
		size_t len = 0;
		char key[PATTERN_MOST * 4 + 8];
		unsigned char levels[PATTERN_MOST + 2];
		size_t key_n = 0, letters = 0;
		int ok = 1;

		while (i + len < n && text[i + len] != '\n')
			len++;
		i += len + 1;
		while (len && (line[len - 1] == '\r' || line[len - 1] == ' '))
			len--;
		if (!len || line[0] == '%')
			continue;
		if (len > 5 && memcmp(line, "mins ", 5) == 0) {
			if (line[5] >= '1' && line[5] <= '9' && len >= 8 && line[7] >= '1' && line[7] <= '9') {
				h->left = line[5] - '0';
				h->right = line[7] - '0';
			}
			continue;
		}
		memset(levels, 0, sizeof(levels));
		if (line[0] == '=') {
			/* A word broken as written: its key is "=" and its letters,
			 * and its numbers are 1 where a hyphen stood */
			key[key_n++] = '=';
			for (size_t k = 1; k < len && ok; k++) {
				if (line[k] == '-') {
					levels[letters] = 1;
				} else if (key_n + 1 < sizeof(key) && letters < PATTERN_MOST) {
					key[key_n++] = line[k];
					letters += ((unsigned char)line[k] & 0xC0) != 0x80;
				} else {
					ok = 0;
				}
			}
		} else {
			for (size_t k = 0; k < len && ok; k++) {
				if (line[k] >= '0' && line[k] <= '9') {
					levels[letters] = (unsigned char)(line[k] - '0');
				} else if (key_n + 1 < sizeof(key) && letters < PATTERN_MOST) {
					key[key_n++] = line[k];
					letters += ((unsigned char)line[k] & 0xC0) != 0x80;
				} else {
					ok = 0;
				}
			}
			if (ok && (int)letters > h->longest)
				h->longest = (int)letters;
		}
		if (!ok || !letters)
			continue;
		if (!keep(h, key, key_n, levels, letters + 1)) {
			bk_hyphen_free(h);
			return NULL;
		}
		kept++;
	}
	if (!kept) {
		bk_hyphen_free(h);
		return NULL;
	}
	return h;
}

void bk_hyphen_free(bk_hyphen *h)
{
	if (!h)
		return;
	free(h->bytes);
	free(h->table);
	free(h);
}

void bk_hyphen_word(void *ctx, const char *word, size_t n, unsigned char *can)
{
	const bk_hyphen *h = ctx;
	/* The word in small letters between two dots, as the patterns see it,
	 * and where each of its letters starts in that and ends in `word` */
	char low[LETTERS_MOST * 4 + 4];
	unsigned short start[LETTERS_MOST + 3], last_byte[LETTERS_MOST + 1];
	unsigned char level[LETTERS_MOST + 3];
	const entry *e;
	size_t w = 0, letters = 0;

	if (!h || !n)
		return;
	low[w++] = '.';
	start[0] = 0;
	for (size_t i = 0; i < n;) {
		unsigned char c = (unsigned char)word[i];
		size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;

		if (len > n - i || letters == LETTERS_MOST)
			return;
		start[letters + 1] = (unsigned short)w;
		memcpy(low + w, word + i, len);
		/* Small letters: ASCII, and Latin-1's À to Þ (but for ×) */
		if (len == 1 && c >= 'A' && c <= 'Z')
			low[w] = (char)(c + 32);
		else if (len == 2 && c == 0xC3 && (unsigned char)word[i + 1] >= 0x80 && (unsigned char)word[i + 1] <= 0x9E
		         && (unsigned char)word[i + 1] != 0x97)
			low[w + 1] = (char)((unsigned char)word[i + 1] + 0x20);
		w += len;
		i += len;
		last_byte[letters++] = (unsigned short)(i - 1);
	}
	start[letters + 1] = (unsigned short)w;
	low[w++] = '.';
	start[letters + 2] = (unsigned short)w;
	if ((int)letters < h->left + h->right)
		return;
	memset(level, 0, sizeof(level));
	/* A word the language lists is broken as listed */
	low[0] = '=';
	if ((e = find(h, low, start[letters + 1])) != NULL) {
		for (size_t k = 0; k <= letters; k++)
			level[k + 1] = (unsigned char)h->bytes[e->levels + k];
	} else {
		low[0] = '.';
		/* Every piece of ".word." that is a pattern lays its numbers
		 * over the gaps it covers; the largest stays */
		for (size_t i = 0; i < letters + 2; i++)
			for (size_t j = i + 1; j <= letters + 2 && (int)(j - i) <= h->longest; j++) {
				e = find(h, low + start[i], (size_t)(start[j] - start[i]));
				if (!e)
					continue;
				for (size_t k = 0; k <= j - i; k++)
					if ((unsigned char)h->bytes[e->levels + k] > level[i + k])
						level[i + k] = (unsigned char)h->bytes[e->levels + k];
			}
	}
	/* level[p] is the gap before the p-th piece of ".word.": a break after
	 * the word's a-th letter is the gap before piece a + 1 */
	for (size_t a = (size_t)h->left; a + (size_t)h->right <= letters; a++)
		if (level[a + 1] & 1)
			can[last_byte[a - 1]] = 1;
}

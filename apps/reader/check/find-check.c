/* SPDX-License-Identifier: MIT */
/* check-find: looking for words in a book's text (src/find.c), under the
 * sanitizers. Cases with the answer written out, then texts and queries of
 * random bytes, each in memory of exactly its size so that a read or a
 * write one byte outside is a fault: every place found is in the text, at
 * a character's start, and is found again by the plain way of looking. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/find.h"

static int failures;
#define EXPECT(what) do { if (!(what)) { fprintf(stderr, "check-find: FAIL %s (line %d)\n", #what, __LINE__); failures++; } } while (0)

static uint64_t rng = 99;
static unsigned rnd(unsigned below)
{
	rng = rng * 6364136223846793005ull + 1442695040888963407ull;
	return (unsigned)(rng >> 33) % below;
}

/* How many times `query` is in `text` */
static int count(const char *text, const char *query)
{
	size_t n = strlen(text), qn = strlen(query), took;
	int found = 0;

	for (size_t at = bk_find_next(text, n, 0, query, qn, &took); at < n; at = bk_find_next(text, n, at + took, query, qn, &took))
		found++;
	return found;
}

static const char *caps_of(const char *text, char *room, size_t room_n)
{
	return bk_caps(text, strlen(text), room, room_n);
}

int main(void)
{
	static const char alice[] = "Alice was beginning to get very tired of sitting by her sister on the bank. THE END of the Caf\xC3\xA9, "
	                            "CORA\xC3\x87\xC3\x83O, cora\xC3\xA7\xC3\xA3o, na\xC3\xAFve \xE2\x80\x94 \xE6\xBC\xA2\xE5\xAD\x97.";
	char words[40], room[64];
	size_t took;

	/* Capitals and accents are not looked at, on either side */
	EXPECT(count(alice, "the") == 3 && count(alice, "THE") == 3 && count(alice, "alice") == 1);
	EXPECT(count(alice, "cafe") == 1 && count(alice, "CAF\xC3\x89") == 1 && count(alice, "coracao") == 2 && count(alice, "cora\xC3\xA7\xC3\xA3o") == 2);
	EXPECT(count(alice, "naive") == 1 && count(alice, "zebra") == 0 && count(alice, "") == 0);
	/* What is not Latin is found as it is written, and only whole */
	EXPECT(count(alice, "\xE6\xBC\xA2") == 1 && count(alice, "\xE5\xAD\x97.") == 1 && count(alice, "\xBC\xA2") == 0);
	/* What a place took is the text's bytes, not the query's */
	EXPECT(bk_find_next(alice, strlen(alice), 0, "cafe,", 5, &took) == 91 && took == 6);
	EXPECT(bk_find_at("Caf\xC3\xA9", 5, "cafe", 4) == 5 && bk_find_at("Caf\xC3\xA9", 4, "cafe", 4) == 0 && bk_find_at("ab", 2, "abc", 3) == 0);
	/* The words around a place: from a word's start, whole characters */
	bk_find_words(alice, strlen(alice), 91, words, sizeof(words));
	EXPECT(strcmp(words, "bank. THE END of the Caf\xC3\xA9, CORA\xC3\x87") == 0);
	bk_find_words("one\ntwo\tthree", 13, 4, words, sizeof(words));
	EXPECT(strcmp(words, "one two three") == 0);
	bk_find_words(alice, strlen(alice), 0, words, 8);
	EXPECT(strcmp(words, "Ali") == 0);
	/* A character cut at the end is left out; a whole one stays */
	EXPECT(bk_utf8_whole("caf\xC3\xA9", 5) == 5 && bk_utf8_whole("caf\xC3\xA9", 4) == 3 && bk_utf8_whole("a\xE6\xBC\xA2", 4) == 4);
	EXPECT(bk_utf8_whole("a\xE6\xBC\xA2", 3) == 1 && bk_utf8_whole("a\xE6\xBC\xA2", 2) == 1 && bk_utf8_whole("", 0) == 0 && bk_utf8_whole("\xA2\xA2", 2) == 2);
	/* Capitals: ASCII and Latin-1, the bytes as many */
	EXPECT(strcmp(caps_of("carroll's caf\xC3\xA9 \xC3\xB7 stra\xC3\x9F" "e \xC3\xBF", room, sizeof(room)), "CARROLL'S CAF\xC3\x89 \xC3\xB7 STRA\xC3\x9F" "E \xC3\xBF") == 0);
	EXPECT(caps_of("too long for the room", room, 8) != room);

	/* Random bytes, each text and query in memory of exactly its size */
	for (int k = 0; k < 60000 && !failures; k++) {
		static const char some[] = "aAeE \n\t.\xC3\xA9\xC3\x89\xC3\xE2\x80\x94\xE6\xBC\xA2\xFF\x80";
		size_t n = rnd(48), qn = rnd(6), cap_n = rnd(40), room_n = 8 + rnd(40);
		char *text = malloc(n ? n : 1), *query = malloc(qn ? qn : 1), *out = malloc(room_n), *cap = malloc(cap_n ? cap_n : 1);
		const char *got;
		size_t at, len, whole;

		for (size_t i = 0; i < n; i++)
			text[i] = k % 3 ? some[rnd(sizeof(some) - 1)] : (char)rnd(256);
		for (size_t i = 0; i < qn; i++)
			query[i] = n && rnd(3) ? text[rnd((unsigned)n)] : some[rnd(sizeof(some) - 1)];
		for (at = bk_find_next(text, n, 0, query, qn, &len); at < n; at = bk_find_next(text, n, at + len, query, qn, &len)) {
			EXPECT(len > 0 && at + len <= n && ((unsigned char)text[at] & 0xC0) != 0x80);
			EXPECT(bk_find_at(text + at, n - at, query, qn) == len);
			if (failures)
				break;
		}
		EXPECT(at == n);
		at = n ? rnd((unsigned)n + 1) : 0;
		memset(out, 'x', room_n);
		bk_find_words(text, n, at, out, room_n);
		EXPECT(memchr(out, 0, room_n) != NULL && strlen(out) <= room_n - 5);
		whole = bk_utf8_whole(text, n);
		EXPECT(whole <= n && n - whole < 4);
		got = bk_caps(text, n, cap, cap_n);
		EXPECT(got == (n < cap_n ? cap : text) && (got != cap || cap[n] == 0));
		free(text);
		free(query);
		free(out);
		free(cap);
	}
	if (failures) {
		fprintf(stderr, "check-find: %d failed\n", failures);
		return 1;
	}
	printf("check-find: PASS (words found with no regard to capitals or accents, 60000 random texts)\n");
	return 0;
}

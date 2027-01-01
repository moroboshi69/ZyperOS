/* SPDX-License-Identifier: MIT */
#include "find.h"

/* A letter as a search takes it: small, and without its accent where it is
 * one of U+00C0 to U+00FF. Its length in bytes goes into *len. */
static int fold(const unsigned char *p, size_t left, size_t *len)
{
	/* U+00C0 to U+00FF without their marks; 0 keeps the letter as it is
	 * (the signs for times and divided by, and the letters with no base) */
	static const char base[65] = "aaaaaaaceeeeiiii\0nooooo\0ouuuuy\0saaaaaaaceeeeiiii\0nooooo\0ouuuuy\0y";

	*len = 1;
	if (p[0] == 0xC3 && left > 1 && p[1] >= 0x80 && p[1] <= 0xBF && base[p[1] - 0x80]) {
		*len = 2;
		return base[p[1] - 0x80];
	}
	return p[0] >= 'A' && p[0] <= 'Z' ? p[0] + 32 : p[0];
}

size_t bk_find_at(const char *text, size_t n, const char *query, size_t query_n)
{
	const unsigned char *t = (const unsigned char *)text, *q = (const unsigned char *)query;
	size_t ti = 0, qi = 0;

	if (!query_n)
		return 0;
	while (qi < query_n) {
		size_t tl, ql;
		int want = fold(q + qi, query_n - qi, &ql);

		if (ti >= n || fold(t + ti, n - ti, &tl) != want)
			return 0;
		ti += tl;
		qi += ql;
	}
	return ti;
}

size_t bk_find_next(const char *text, size_t n, size_t from, const char *query, size_t query_n, size_t *took)
{
	for (size_t at = from; at < n; at++) {
		size_t len;

		if (((unsigned char)text[at] & 0xC0) == 0x80)
			continue;
		if ((len = bk_find_at(text + at, n - at, query, query_n)) != 0) {
			if (took)
				*took = len;
			return at;
		}
	}
	if (took)
		*took = 0;
	return n;
}

void bk_find_words(const char *text, size_t n, size_t at, char *out, size_t room)
{
	size_t from, to, w = 0;

	if (at > n)
		at = n;
	from = at > 22 ? at - 22 : 0;
	while (from > 0 && from < at && text[from - 1] != ' ')
		from++;
	to = n - from > room - 5 ? from + room - 5 : n;
	while (to > at && to < n && ((unsigned char)text[to] & 0xC0) == 0x80)
		to--;
	for (size_t i = from; i < to && text[i]; i++)
		out[w++] = text[i] == '\n' || text[i] == '\t' ? ' ' : text[i];
	out[w] = 0;
}

size_t bk_utf8_whole(const char *text, size_t n)
{
	size_t lead = n;
	unsigned char c;

	while (lead && ((unsigned char)text[lead - 1] & 0xC0) == 0x80)
		lead--;
	if (!lead || (c = (unsigned char)text[lead - 1]) < 0xC0)
		return n;
	return n - (lead - 1) < (size_t)(c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2) ? lead - 1 : n;
}

const char *bk_caps(const char *text, size_t n, char *room, size_t room_n)
{
	if (n >= room_n)
		return text;
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)text[i];

		room[i] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
		/* U+00E0 to U+00FE are U+00C0 to U+00DE in capitals, but for the
		 * sign for divided by */
		if (c == 0xC3 && i + 1 < n && (unsigned char)text[i + 1] >= 0xA0 && (unsigned char)text[i + 1] <= 0xBE
		    && (unsigned char)text[i + 1] != 0xB7) {
			room[i + 1] = (char)((unsigned char)text[i + 1] - 0x20);
			i++;
		}
	}
	room[n] = 0;
	return room;
}

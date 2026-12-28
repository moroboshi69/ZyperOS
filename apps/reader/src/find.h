/* SPDX-License-Identifier: MIT */
/* Looking for words in a book's text, and two small things about the
 * bytes of a text that the screens need. No screen and no file: text in,
 * numbers and text out. */
#ifndef BK_FIND_H
#define BK_FIND_H

#include <stddef.h>

/* Whether `query` is at the start of `text`, with no regard to capitals or
 * to the accents of the Latin languages ("cafe" finds "Café", and "café"
 * finds "CAFE"): how many bytes of the text it took, or 0. */
size_t bk_find_at(const char *text, size_t n, const char *query, size_t query_n);

/* The first place at or after `from` where `query` is, at the start of a
 * character; `n` where there is none. How many bytes it took go into *took. */
size_t bk_find_next(const char *text, size_t n, size_t from, const char *query, size_t query_n, size_t *took);

/* The words around the place `at`, for a row of what was found: from a
 * word's start a little before it, whole characters, line ends as spaces,
 * with a 0 at its end. `room` is at least 8. */
void bk_find_words(const char *text, size_t n, size_t at, char *out, size_t room);

/* How many of the first `n` bytes are whole characters: a character that
 * was cut at the end is left out. */
size_t bk_utf8_whole(const char *text, size_t n);

/* The text in capitals, for small capitals: ASCII's letters and Latin-1's,
 * the bytes as many. Into `room`, which is returned; `text` itself where
 * the room is too small. */
const char *bk_caps(const char *text, size_t n, char *room, size_t room_n);

#endif

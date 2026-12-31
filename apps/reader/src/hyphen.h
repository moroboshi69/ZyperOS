/* SPDX-License-Identifier: MIT */
/* hyphen.h: where a word may be broken, by the patterns of its language.
 *
 * Liang's method, which TeX uses: a language is a list of short patterns of
 * letters with numbers between them, and a word may break wherever the
 * patterns that fit it leave an odd number. The lists are the TeX
 * project's own (data/hyph/, each with its authors' notice), one a
 * language, read when a book in that language is opened. A language with no
 * list breaks no word. */
#ifndef BOOKS_HYPHEN_H
#define BOOKS_HYPHEN_H

#include <stddef.h>

typedef struct bk_hyphen bk_hyphen;

/* A language's patterns from its file's `n` bytes (tools/make-patterns.py
 * says what the file is). NULL with no memory, or for a file with no
 * pattern in it. */
bk_hyphen *bk_hyphen_load(const char *text, size_t n);
void bk_hyphen_free(bk_hyphen *hyphen);

/* For the `n` bytes of `word`, letters only: set can[i] where a break may
 * come after byte i, which is then a character's last byte. `ctx` is the
 * bk_hyphen. The layout's bk_hyphens. */
void bk_hyphen_word(void *ctx, const char *word, size_t n, unsigned char *can);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_TAPEWORDS_H
#define ZYPEROS_TAPEWORDS_H

/* The words over a rewind, fast forward and slow motion in the player's
 * language: drawn here, as Diatom has no font, into the file its
 * diatom/src/tapewords.h reads. English has none: Diatom's own letters. */

#include <stdbool.h>
#include <stddef.h>

/* RUN's tapewords=, added to `keys`, the file written first where the language
 * has changed since; nothing in English */
void tapewords_run_keys(char *keys, size_t n);
/* The file for the language that is on, for that and for its check */
bool tapewords_write(const char *path);

#endif

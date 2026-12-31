/* SPDX-License-Identifier: GPL-3.0-only */
/* The boot screen's words written on a thread of their own (src/boottheme.h).
 *
 * The boot partition is on the player's card, and the kernel has one writer
 * for the whole card: a small write there, a mount or an umount can wait
 * behind everything else the card still has to take. After a big copy over
 * Wi-Fi or the cable that is a minute on a slow card, and a step of the
 * brightness, which is one of the words, stood the home still for all of it
 * (an R36S, 2026-12-28). So the launcher's thread only hands the words over.
 *
 * The latest words win: those that come while a write goes on wait, one set
 * of them, and are written after it; a set replaced before its turn is never
 * written. One write at a time, so the order on the card is theirs. The
 * launcher's end, which a power-off, a port and Flash Drive all come through,
 * waits for the last of them (bootwrite_wait). A power cut before that leaves
 * the words of before, whole, as a cut write always did.
 *
 * A change of the brightness or the colors leaves more on the card than the
 * words, each a small file or record that waits the same way: the light and
 * the language for plastron's init, the colors of the next start's first
 * picture. Those go through the same thread, each kind with a place of its
 * own, so the latest of one never takes another's (bootwrite_keep).
 *
 * tools/bootwrite-check.c holds the rules. */
#ifndef ZYPEROS_BOOTWRITE_H
#define ZYPEROS_BOOTWRITE_H

#include <stdbool.h>
#include <stddef.h>

/* `file` and `line` (boottheme_words') for `write`, which runs on the thread.
 * No thread to be had: here, at once */
void bootwrite_put(const char *file, const char *line, void (*write)(const char *file, const char *line));

/* The kinds, in the order they are written when several wait */
enum { BOOTWRITE_LIGHT, BOOTWRITE_LANG, BOOTWRITE_COLORS, BOOTWRITE_WORDS, BOOTWRITE_KINDS };
#define BOOTWRITE_MOST 4096

/* `n` bytes, BOOTWRITE_MOST at most, for `write` on the thread, which looks
 * itself whether the card has them already: only there is it known what the
 * write before left. Here, at once, before bootwrite_begin: the menu over a
 * port and an app's list of folders end without a wait */
void bootwrite_keep(int kind, const void *data, size_t n, void (*write)(const void *data, size_t n));

/* This process ends through bootwrite_wait */
void bootwrite_begin(void);

/* Nothing waits and nothing is being written */
bool bootwrite_done(void);

/* Wait for that, and for the thread's end. Returns the ms it waited */
unsigned bootwrite_wait(void);

#endif

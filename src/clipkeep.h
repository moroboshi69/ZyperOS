/* SPDX-License-Identifier: GPL-3.0-only */
/* The emulators kept for clips that an update's own cannot play (DESIGN.md
 * 11.68). `diatom --keep-cores` (diatom/src/keepcores.h) looks at what the
 * card's clips need and keeps or lets go of each, as a program of its own; this
 * starts it, once after each start of the launcher and after a clip is gone
 * for good, and reads what it kept. Nothing waits for it but a clip that no
 * emulator here plays. The main thread alone calls these. */
#ifndef ZYPEROS_CLIPKEEP_H
#define ZYPEROS_CLIPKEEP_H

#include <stdbool.h>
#include <stddef.h>

/* At each pass of the home and of Album: begun when it is owed, and its end seen */
void clipkeep_go(void);
/* A clip is off the card: owed again */
void clipkeep_ask(void);
/* Ended, before a game has the card's speed: owed still */
void clipkeep_stop(void);
/* Through to its end, now, begun if it is owed: for a clip that was refused.
 * False where it was through already, and nothing can be another. */
bool clipkeep_finish(void);

/* The folder, laid out as ZyperOS is, that has the core `file` of `version`
 * (a clip's own words, diatom/src/clipfile.h); false where none is kept */
bool clipkeep_root(const char *file, const char *core, const char *version, char *root, size_t n);
/* As clipkeep_root, for the clip or the picture at `path` */
bool clipkeep_for(const char *path, char *root, size_t n);

/* How many clips play on a kept emulator that the player was not told of, 0
 * for none, and 0 when asked again before the next run; and that they are told, now */
int  clipkeep_news(void);
void clipkeep_told(void);

#endif

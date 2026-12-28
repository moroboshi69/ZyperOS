/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_ALBUMMEND_H
#define ZYPEROS_ALBUMMEND_H

/* A recording cut short by a power-off or a crash (src/recproto.h, RECP_PART),
 * made whole by the card's zyrec and given its name, beside whatever is on the
 * screen: an hour of one is a long read, and the home counts the pictures on
 * its own thread, so nothing of this is ever done there. A look at Album's
 * folders lists it as one that waits, and notes it (alb_left, src/album.h).
 *
 * WHAT IS THERE IS KEPT. Only one that was read from end to end and has
 * nothing in it goes off the card (src/recnone.h). One that cannot be made whole
 * is given up after its first try, and one whose try died, or could not read the
 * card, after RECLEFT_TRIES, once each time the launcher runs. Given up is not
 * gone: its bytes are as they were, Album lists it as what it is (alb_item's
 * `lost`), and only the player deletes it, or has it tried again. zyrec has the
 * count beside it (src/recleft.h). zyrec writes nothing of the recording but its
 * index, behind the last packet that is whole, so a second cut leaves what there
 * was. A try the card was pulled from, or had no room for, is none.
 *
 * Plain C and a thread, no SDL: tools/albummend-check.c. */
#include <stdbool.h>
#include <stddef.h>

/* What the looks since found left, now: nothing to do costs a lock. One thread
 * at a time, so it is asked again on every pass of the home and of Album. */
void albmend_go(const char *card);
bool albmend_busy(void);
/* How many have got their name since the launcher began, or were given up; and
 * the next one after `*seen` of them, its path from the card's root, which ends
 * in RECP_PART for one given up. Each asker has its own count. */
int  albmend_count(void);
bool albmend_next(int *seen, char *rel, size_t n);
/* The path that the `at`th of them had before (alb_item's, while it waited) */
bool albmend_was(int at, char *rel, size_t n);
/* One that waits for room on the card, each told once; it goes on by itself, at
 * the first look at the card after there is some */
bool albmend_full(char *rel, size_t n);
/* Whether `rel` is one of those */
bool albmend_waits(const char *rel);
/* Try Again, on one given up: one more try. False where the card takes nothing. */
bool albmend_again(const char *card, const char *rel);
/* It ends now, and is waited for, two seconds at the most: before a game has the
 * card's speed, or the launcher goes. A try it takes away is none of the three,
 * and the next albmend_go goes on with it. */
void albmend_stop(void);

#endif

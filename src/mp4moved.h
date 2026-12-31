/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MP4MOVED_H
#define ZYPEROS_MP4MOVED_H

#include "pathmove.h"

/* MP4's files that keep a song's path, as listeners of "this path is now
 * that path" (src/pathmove.h): the playlists and the favorites
 * (src/playlist.h), the record of what was played and the one of the songs
 * asked for their words (src/mp4plays.h), the queue kept for the next
 * start (src/mp4resume.h), and the picture beside a song or an album, whose
 * file name is the path it keeps (.media, src/mp4lib.h): it goes to the
 * .media beside the new place, for a go that does not say where it went
 * itself.
 *
 * They are files of the system card and name songs by their paths from it,
 * so a song that goes to another card is one they cannot name: its line
 * stays as it is, as the line of any song the card does not have does. A
 * playlist never loses a line because its song is not found.
 *
 * Pure, as the files' own code is: tools/pathmove-check.c holds them. The
 * launcher adds the listeners that are its database's and its memory's
 * (src/shelfbuild.c). */

/* The system card, whose files these are: before any go. `card` must stay. */
void mp4moved_card(const char *card);

extern const pm_listener MP4MOVED[];
extern const int         MP4MOVED_N;

/* A path from the card ("Music/...") as the go moves it, from the card
 * again, into `out`: for a listener whose store names paths so. 1 moved; 0
 * no pair holds it, or a shield holds it where it is (nothing to write); -1 it is moved to a place this card's stores cannot
 * name (another card, a path too long). */
int mp4moved_rel(const char *card, const pm_pair *p, int n, const char *rel, char *out, size_t size);

#endif

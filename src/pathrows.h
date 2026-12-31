/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PATHROWS_H
#define ZYPEROS_PATHROWS_H

/* The rows a database keys by a path from the card ("video.Videos/A.mp4"),
 * for a listener of moved paths (src/pathmove.h): each goes where its file
 * went. tools/pathrows-check.c holds it. */

#include <stdbool.h>

#include "db.h"
#include "pathmove.h"

/* What the handheld keeps of a video by its path, one row each: where it was
 * left, whether it is watched (src/vidstate.h), and its subtitles' delay */
#define VIDKEY_PLACE "video."
#define VIDKEY_SEEN  "videoseen."
#define VIDKEY_DELAY "videodelay."

/* Every kind the handheld's database keeps of a book or a video by its path,
 * a NULL after the last: its place, its mark, its delay and its speed */
extern const char *const PATHROWS_PLACES[];

/* Every row of `d` keyed `kind` and a path from `card` that the go moves,
 * keyed the path it has now: all of the go at once, so two rows that swap
 * their paths swap, and in one transaction. A row whose new key a row that
 * stays has is not moved, and both stay: nothing is written over. False
 * when the rows could not be written. */
bool pathrows_moved(db *d, const char *card, const char *kind, const pm_pair *p, int n);
/* Every row of `d` keyed `kind` and a path from `card` that is gone, away */
bool pathrows_removed(db *d, const char *card, const char *kind, const char *const *gone, int n);

#endif

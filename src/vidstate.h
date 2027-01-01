/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_VIDSTATE_H
#define ZYPEROS_VIDSTATE_H

#include <stdbool.h>
#include <stddef.h>

#include "vidwatch.h"
#include "mp4lib.h"

/* Each video's place and mark (src/vidwatch.h's rules), as the handheld's
 * database keeps them, by the video's number in the library.
 *
 * Two rows a video, for the videos that have any: "video.<path>" its place,
 * as it always was (src/vidplace.h), and "videoseen.<path>" when it was last
 * started or watched, and whether it is watched. They are read once for each
 * library (g_mp4_gen) and written as they change. A video moved or renamed
 * on the card takes them with it (src/pathrows.h). */

/* The videos' states, by their number in the library, or NULL on a card with
 * none; made again with the library, so taken anew each time */
const vw_state *vidstate_all(void);
/* Album `al`'s videos' */
const vw_state *vidstate_of(int al);
/* Moves with every change, for a page that built a list from them */
unsigned vidstate_gen(void);

/* A place written: the second, or "" for none (vidplace_put's shape) */
void vidstate_place(const char *track, const char *value);
/* The resolved type, or ML_FOLDER_AUTO if the library has no such video.
 * Still works without the state cache. */
ml_folder_type vidstate_type(const char *track);
/* A clip starts at zero. Its former position is left alone if the folder type changes back. */
bool vidstate_clip(const char *track);
/* Index for a clip queue row, including the uncached fallback. */
int vidstate_track(const char *track);
double vidstate_place_of(const char *track);
/* `track` watched to its end, or marked by hand; false takes its mark and
 * its place away. `n` videos from the library's `first` on at once. */
void vidstate_watched(const char *track);
void vidstate_mark(int first, int n, bool watched);
/* The rows were changed by others (src/pathrows.h, a file that moved or went):
 * read again before they are next asked for */
void vidstate_reread(void);

/* Whether video `track` of the library is too big for this handheld, as far
 * as the index and what was seen here say (vw_too_big) */
bool vidstate_too_big(int track);
/* The daemon's word on the video that plays: too big, or played on fine */
void vidstate_judged(const char *track, bool too_big);

#endif

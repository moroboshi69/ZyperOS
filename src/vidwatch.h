/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_VIDWATCH_H
#define ZYPEROS_VIDWATCH_H

/* What is watched, what is started and what comes next (DESIGN.md 11.93):
 * the rules alone, with no database and no library, so tools/vidwatch-check.c
 * can hold them to their word.
 *
 * A video is WATCHED once it has played into its last minute, or by hand. It
 * is STARTED while it has a place (src/vidplace.h). `turn` orders them by
 * when: each video that is started or watched takes the next number, so no
 * clock is needed, and a handheld whose clock was wrong orders them right.
 *
 * The NEXT episode of a show is the last one started or watched if it is not
 * watched to its end, else the one after it; none when that was the last. A
 * mark by hand is no place in the show: it takes no turn, so it does not move
 * what is next, and an episode that has nothing but one is passed over. */

#include <stdbool.h>

typedef struct {
	double   at;            /* its place, in seconds; 0 none */
	bool     watched;
	unsigned turn;          /* 0 never touched since turns were kept */
} vw_state;

/* Played this far, is it watched? (`len` 0 not known.) A clip of two minutes
 * or less has no last minute of its own: only its end counts (vidplace). Nor
 * does a place past the end, kept from a longer file of the same name. */
bool vw_into_the_end(double at, double len);

/* Started, or played to its end */
bool vw_touched(const vw_state *s);
/* Which of `n` episodes was touched last, or -1 for none */
int vw_last(const vw_state *s, int n);
/* The next episode: the first of a show never touched, -1 for one that is finished */
int vw_next(const vw_state *s, int n);
/* How many are watched */
int vw_watched(const vw_state *s, int n);

/* A row of Continue Watching: a film that is started, or the next episode of
 * a show that is */
typedef struct {
	int      item;          /* the caller's: a film or a show */
	int      episode;       /* in it: a film's 0 */
	unsigned turn;
} vw_row;

/* What item `item`, `n` videos of it, puts in Continue Watching; false for
 * nothing. A show is there from its first episode started or watched until
 * its last is watched; a film while it is started. */
bool vw_continue(const vw_state *s, int n, bool show, int item, vw_row *out);
/* The newest first */
void vw_sort(vw_row *rows, int n);

/* A video's place and mark, as they are kept: "<turn>" and "<turn> 1" for a
 * watched one. Anything else is none. */
void vw_write(const vw_state *s, char *out, int n);
void vw_read(const char *val, vw_state *s);

/* TOO BIG FOR THE HANDHELD, before it is started. The daemon says it of a
 * video as it plays (src/mp4d/vidtry.h), by what this handheld's CPU did. A
 * video of the same format with as many pixels a second, or more, is too big
 * as well; so what is kept is the smallest that was, for each format. */
double vw_load(int w, int h, int fps_milli);       /* pixels a second; 0 not known */
/* `most` is the smallest said too big, 0 for none. After a video of `load`
 * was said too big, or played on fine: what it is now */
double vw_limit(double most, double load, bool too_big);
/* The limits as they were read, by format, so a list of episodes asks the
 * database once for a format and not once a row at every pass. One that is
 * full gives its oldest up, which is then read again. */
#define VW_LIMITS 8
typedef struct {
	struct { char codec[32]; double most; } of[VW_LIMITS];
	int n, next;
} vw_limits;
bool vw_limits_get(const vw_limits *l, const char *codec, double *most);
void vw_limits_put(vw_limits *l, const char *codec, double most);
/* Whether video `index` of the queue has played on for a minute with its
 * pictures kept up: true once for each. `fine` is this pass: it plays at its
 * own speed and the daemon says nothing against it. `shown` counts the times
 * the pictures came up: under a panel or the lock none are decoded, so a
 * minute of that says nothing of the video. */
typedef struct { int index; unsigned shown, from; } vw_minute;
bool vw_minute_passed(vw_minute *m, bool fine, int index, unsigned shown, unsigned now);
static inline bool vw_too_big(double most, double load) { return most > 0 && load >= most; }

#endif

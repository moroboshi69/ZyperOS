/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_VIDNAME_H
#define ZYPEROS_VIDNAME_H

#include <stdbool.h>
#include <stddef.h>

/* What a video's name says: which episode of which season it is, what the
 * episode is called, or a film's title and its year.
 *
 * People name episodes in a handful of ways and downloads add a tail of their
 * own, so a name is read in this order:
 *
 *   Night.Ferry.S01E03.Harbor.Watch.720p.WEB.x264-GRP   season 1, episode 3
 *   Orbit Nine - 2x04 - Cold Start                      season 2, episode 4
 *   Episode 10 - Pho                                    episode 10
 *   [Group] Clay Harbor - 07 [1080p]                    episode 7
 *   03 Rusty Learns to Whistle                          episode 3
 *
 * The first two say it and nothing else does (VN_SURE). The others are only
 * numbers, and a film has a number too ("12 Angry Men"), so whoever asks
 * counts how many files beside it have one (src/mp4lib.c).
 *
 * From the first word that only names a release - a picture's height, a
 * codec, where it was taken from - the rest of a name is dropped.
 *
 * Pure: names in, names out. tools/vidname-check.c holds it. */

#define VN_NAME 128

typedef enum {
	VN_NONE,      /* no number */
	VN_NUMBER,    /* a number where an episode's stands */
	VN_WORD,      /* "Episode 3", in any of the launcher's languages */
	VN_SURE,      /* S01E03, 1x03, Season 1 Episode 3 */
} vn_how;

typedef struct {
	vn_how how;
	int season;               /* -1: the name does not say */
	int episode;              /* -1: none */
	bool zero;                /* the number is written with a zero before it, "03" */
	char title[VN_NAME];      /* the episode's own title, "" for none; with
	                           * VN_NONE the whole name, cleaned */
	char show[VN_NAME];       /* what stands before the number, "" for nothing */
} vn_episode;

/* Reads a file's name, its extension with it or not */
void vn_read(const char *file, vn_episode *out);

typedef enum {
	VN_NO_SEASON,
	VN_SEASON,        /* "Season 2", "S02", "Specials", "Night Ferry S02" */
	VN_SEASON_BARE,   /* a number and nothing else: a season beside others */
	VN_EXTRAS,        /* "Extras": a show's when there is one, never makes one */
} vn_folder;

/* Whether a folder is a season's. `season` is its number, 0 for Specials and
 * Extras; `show` the name in front of it, "" for none. */
vn_folder vn_season(const char *folder, int *season, char show[VN_NAME]);

/* A film's title (a show's, from its folder) and the year it says, 0 for none */
void vn_film(const char *name, char title[VN_NAME], int *year);

/* Two names for one show: letters and digits alone, case aside. A year tells
 * two shows of one name apart ("Star Dock (1978)", "Star Dock (2003)"); one
 * that only one of them says does not, but one that is written as the name's
 * last word is the name's ("Base 1999" is not "Base"). */
bool vn_same(const char *a, const char *b);

/* A download's sample of a film: "sample", "Film-sample" */
bool vn_sample(const char *name);

/* Order by name, a number in it as a number: "Episode 9" before "Episode 10" */
int vn_cmp(const char *a, const char *b);

#endif

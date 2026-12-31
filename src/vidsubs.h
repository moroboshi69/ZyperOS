/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_VIDSUBS_H
#define ZYPEROS_VIDSUBS_H

#include <stdbool.h>
#include <stddef.h>

/* The subtitles and the sound tracks of the video that plays (DESIGN.md
 * 11.93): which it has, which are on, and what is said now.
 *
 * Subtitles are the .srt files beside the video and the text tracks in it
 * (src/subs.h), the tracks as the videos' index has them (src/mp4idx.h); a
 * file is read here, a track by the daemon as the picture reaches it. What is
 * chosen is kept for every video ("videosubs", "videosound": a language and a
 * title, subs_choose), so the next episode opens with the same; how late they
 * are is the video's own ("videodelay.<path>"), as its file is what is off. */

/* The player's hooks: a video is about to play (mp4c_tracks_by), and words of
 * its text track have come (mp4c_subs_by) */
void vidsubs_play(const char *track, int *sound, int *subs);
void vidsubs_said(const char *track, int stream, double at, double dur, const char *text);

/* Each pass with a video on the player: true when what is said changed */
bool vidsubs_step(void);
/* What is said now, "" for nothing */
const char *vidsubs_text(void);

/* The subtitles it has, and the `i`th's name ("English", "English · SDH");
 * `beside`: a file beside the video, else a track in it. False where the
 * launcher's fonts have none of its letters. */
int  vidsubs_n(void);
bool vidsubs_name(int i, char *out, size_t n, bool *beside);
/* The one that is on, -1 for off; chosen */
int  vidsubs_on(void);
void vidsubs_set(int i);
/* How big they are drawn (ds_caption_size), and how late, in quarters of a
 * second: turned by one, kept */
int  vidsubs_size(void);
void vidsubs_size_turn(int dir);
int  vidsubs_delay(void);
void vidsubs_delay_turn(int dir);

/* Its sound tracks, the one that is heard (-1 not known), and the next */
int  vidsubs_sounds(void);
int  vidsubs_sound_on(void);
void vidsubs_sound_name(int i, char *out, size_t n);
void vidsubs_sound_turn(int dir);

/* The languages of video `track`'s subtitles, for its page: "English,
 * Deutsch", or how many; "" for none */
void vidsubs_of(const char *track, char *out, size_t n);

#endif

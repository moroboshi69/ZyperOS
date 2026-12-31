/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SUBS_H
#define ZYPEROS_SUBS_H

#include <stdbool.h>
#include <stddef.h>

/* A video's subtitles as words (DESIGN.md 11.93): an .srt file beside it, and
 * the text of a track inside it, which the daemon hands on as the picture
 * reaches it (src/mp4d/vid.c). Only the words: a file's fonts, colors and
 * places are dropped.
 *
 * Pure: no player, no screen and no FFmpeg, so tools/subs-check.c holds it,
 * and the daemon and the launcher read a track's text with the same code. */

/* The longest text of one cue, its end included */
#define SUB_TEXT 900

typedef struct {
	double at, end;         /* seconds of the video; end 0: until the next one */
	char  *text;            /* its lines, '\n' between two */
} sub_cue;

typedef struct {
	sub_cue *v;             /* by `at` */
	int      n, cap;
} sub_list;

void subs_free(sub_list *l);
/* A cue in its place; one already there (the same time and words: a seek
 * reads some again) is not put twice. Empty words are no cue. */
bool subs_put(sub_list *l, double at, double end, const char *text);
/* What is said at second `t`: every cue on then, a line's end between two,
 * the older first. "" for nothing. True when there is something. */
bool subs_at(const sub_list *l, double t, char *out, size_t n);
/* An .srt file's cues, `n` bytes of it: UTF-8 with or without its mark,
 * UTF-16 with one, and Windows' Western set (1252) where it is not UTF-8. A
 * cue it cannot read is left out. How many it had. */
int subs_srt(const char *buf, size_t n, sub_list *out);

/* What a text track's packet holds, as each format carries it: `codec` is
 * FFmpeg's name ("subrip", "mov_text", "ass", "webvtt"...). False for a
 * format that is pictures, or with no words in it. */
bool subs_packet(const char *codec, const void *data, size_t size, char *out, size_t n);
/* Whether `codec` is text at all */
bool subs_is_text(const char *codec);

/* Whether `file` is a subtitle file of `video` (both names alone, no folder):
 * the same name with .srt, or with what it is before that: "Low
 * Tide.pt-BR.srt", "Low Tide.English.srt", "Low Tide.en.forced.srt". Its
 * language goes into `lang` and what else it says into `title`, "" for none. */
bool subs_beside(const char *video, const char *file, char *lang, size_t ln, char *title, size_t tn);
/* A language's name in itself, from its code as files have it ("en", "eng",
 * "pt-BR", "por"), or NULL for one not known */
const char *subs_lang_name(const char *code);
/* Whether the launcher's fonts have that language's letters: Latin, Cyrillic,
 * Simplified Chinese, Japanese and Korean. Traditional Chinese is told by the
 * code or by the track's title. One not known is taken to be drawn. */
bool subs_lang_drawn(const char *code, const char *title);
/* Two codes for one language: "eng" and "en", "pt-BR" and "por" */
bool subs_same_lang(const char *a, const char *b);

/* The track of `n` that is what was chosen before, on another video: `want`
 * is its language and title ("eng/SDH", "/" for one that says neither). One
 * in that language, the same title before another, one that is not only for
 * what is foreign ("forced") before one that is; where `loose`, one that says
 * no language where there is none in it. -1 for none, or nothing wanted. */
typedef struct { const char *lang, *title; } sub_name;
int subs_choose(const sub_name *v, int n, const char *want, bool loose);

#endif

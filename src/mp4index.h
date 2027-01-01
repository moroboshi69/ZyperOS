/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MP4INDEX_H
#define ZYPEROS_MP4INDEX_H

#include <stdbool.h>
#include <stddef.h>

/* The music index: what each song's tags say, read once and kept on the card.
 *
 * MP4's library is the card's folders (src/mp4lib.h), and a song there is a
 * file name: no length, no number, no year, and an artist only as far as a
 * folder is one. The tags have all of it, and only the daemon can read them
 * (it links FFmpeg; the launcher does not). Asking it about every file on the
 * way into a screen was never a choice, so it is asked once: the daemon reads
 * every song in Music/ on a thread of its own at idle priority
 * (src/mp4d/index.h) and writes this file, and the launcher loads it. A song
 * whose size and time are the ones the file has is not read again.
 *
 * One file, Music/.media/index.tsv, beside the covers: text, one line a song,
 * and a cache and nothing more. A missing, cut or foreign file is no index,
 * and MP4 shows its folders' names as it always did.
 *
 * Pure: no SDL and no FFmpeg, so the daemon and the launcher both compile it
 * and tools/mp4index-check.c holds its format. */

#define MI_FILE ".media/index.tsv"   /* under Music/, and the videos' under Videos/ */

/* The most a line's numbers may be. The reader refuses a file with a number
 * out of them, so the writer writes 0, not known, in its place: a song
 * whose file says an impossible length cannot cost the card its index */
#define MI_MS_MAX   (1 << 30)
#define MI_NO_MAX   999999     /* a track's number, a disc's */
#define MI_YEAR_MAX 2999
#define MI_SIDE_MAX (1 << 16)  /* a video's picture, across or down */
#define MI_FPS_MAX  (1 << 30)  /* its pictures a second x 1000 */

/* Where a song's words are (the lyrics column) */
enum { MI_LYRICS_NONE, MI_LYRICS_TAG };

typedef struct {
	const char *path;           /* relative to the card: "Music/..." */
	long long   size, mtime;    /* the file's, when its tags were read */
	int         ms;             /* how long it plays; 0 not known */
	int         track, disc;    /* its number and its disc's; 0 none */
	int         year;           /* 0 none */
	int         lyrics;         /* MI_LYRICS_* */
	/* "" where the file says nothing */
	const char *title, *artist, *album_artist, *album, *genre;
} mi_song;

typedef struct {
	mi_song *songs;
	int      n;
	/* the file as it was read, which every string above points into, and
	 * the table mi_find looks a path up in */
	char    *buf;
	int     *slot;
	int      slots;
} mi_index;

/* Read `file` into `out`, true when it was an index. False leaves `out`
 * empty, and mi_find then finds nothing. */
bool mi_load(const char *file, mi_index *out);
void mi_free(mi_index *ix);

/* The song at `path` (relative to the card), or NULL */
const mi_song *mi_find(const mi_index *ix, const char *path);

/* Write `n` songs to `file`, whole or not at all (src/atomic.h) */
bool mi_write(const char *file, const mi_song *songs, int n);

/* ---- the videos' index -----------------------------------------------------------
 *
 * The same for Videos/, in a file of its own beside its covers: what only
 * FFmpeg can say of a video, so a row has its length, a video too big for the
 * handheld is marked before it is started, and the player's menus know the
 * file's sound and subtitle tracks. */

typedef struct {
	const char *path;           /* relative to the card: "Videos/..." */
	long long   size, mtime;    /* the file's, when it was read */
	int         ms;             /* how long it plays; 0 not known */
	int         w, h;           /* its picture; 0 none */
	int         fps_milli;      /* pictures a second x 1000; 0 not known */
	const char *codec;          /* FFmpeg's name for its format, "" none */
	/* Its sound and its subtitle tracks (mi_track_put writes them, and
	 * mi_track_at reads them), "" none */
	const char *sound, *subs;
} mi_video;

typedef struct {
	mi_video *videos;
	int       n;
	char     *buf;
	int      *slot;
	int       slots;
} mi_videos;

bool mi_videos_load(const char *file, mi_videos *out);
void mi_videos_free(mi_videos *ix);
const mi_video *mi_video_find(const mi_videos *ix, const char *path);
bool mi_videos_write(const char *file, const mi_video *videos, int n);

/* One track of a video's: the stream it is in the file, its language as the
 * file has it ("eng", "" none), what it calls itself ("" nothing), and
 * whether a subtitle track is text (a picture's cannot be drawn as words) */
typedef struct {
	int  stream;
	bool text;
	char lang[16], title[80];
} mi_track;

/* A track after those already in `list` (room n); false when it does not fit */
bool mi_track_put(char *list, size_t n, const mi_track *t);
/* The `i`th of `list`; false when there is none */
bool mi_track_at(const char *list, int i, mi_track *out);

/* A tag's number: "3", "03" and "3/12" are 3; 0 for none */
int mi_number(const char *tag);
/* A date tag's year: the first four digits that are one, 1000 to 2999, so
 * "2021", "2021-03-05" and "05/03/2021" are 2021; 0 for none */
int mi_year(const char *tag);

#endif

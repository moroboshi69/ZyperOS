/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MP4LIB_H
#define ZYPEROS_MP4LIB_H

#include <stdbool.h>
#include <stddef.h>

#include "library.h"

/* What is in /mnt/SDCARD/Music, /mnt/SDCARD/Audiobooks and /mnt/SDCARD/Videos,
 * as MP4's shelf browses it: artists, their albums, and each
 * album's tracks. A book is an album that came from Audiobooks - an author,
 * the book, its files - and is read by the same two shapes; what differs is
 * what the launcher does with it. Videos is read deeper and by more than its
 * folders, below.
 *
 * READ FROM THE FOLDERS, NOT THE TAGS. The launcher does not link FFmpeg - the
 * daemon does, and asking it about every file on the card would be a request
 * per track on the way into a screen. Folder and file names are what the card
 * is organized by anyway, and they are what the person who filled it chose.
 *
 * Two shapes are understood:
 *
 *   Music/<artist>/<album>/<tracks>    the ordinary one
 *   Music/<name>/<tracks>              a folder of tracks with no artist above
 *                                      it - a podcast, a compilation - which is
 *                                      its own artist with one album
 *
 * VIDEOS is read at any depth, as people keep it (Videos/TV/<show>/Season 1/
 * and Videos/Movies/<film>/ as much as a file straight in Videos), and is made
 * of shows, music videos and films:
 *
 *   A show is one album (`show`) with every episode of every season in the
 *   order they are watched, so the queue is the whole show and a season's last
 *   episode is followed by the next one's first. A folder is a show when it
 *   has season folders, or when its files have episode numbers; season folders
 *   with the show's name in front ("Night Ferry S02") beside each other are
 *   one show too, and so are files of one show in a folder of many.
 *   Music Videos and Music Clips hold individual clips, also in an
 *   artist folder. A folder choice takes precedence over the name.
 *   Any other video is a film (`solo`), an album of one.
 *   A folder that holds only folders is not on the shelf: what is in it is.
 *
 * What a name says is src/vidname.h's.
 *
 * Tracks sort by file name, which puts "01 ..." before "02 ..."; the number
 * is then taken off the name that is shown. Pure: directory reads and the
 * videos' kept list (ml_videos), so tools/mp4lib-check.c can hand it a folder and look. */

/* `season` and `episode` are a show's: season 0 is its Specials, episode -1 a
 * file with no number. `titled`: `name` is the episode's own title; without
 * one it is only its number ("S01E03"), and a page says Episode 3. */
typedef struct {
	char name[128];
	char path[LIB_PATH];
	short season, episode;
	bool titled;
} ml_track;

/* The three kinds MP4's one shelf holds, each from its own folder. ML_ALL is
 * no album's kind but a shelf's: every album of every kind on one shelf, which
 * MENU > Show calls All and starts on (2026-11-09: "Tudo", albums and videos
 * mixed together). The same number as ML_KINDS, so a table of the three is
 * never read at it. */
typedef enum { ML_MUSIC, ML_BOOKS, ML_VIDEOS, ML_KINDS, ML_ALL = ML_KINDS } ml_kind;
/* `singles`: Music/Singles, the songs the launcher moved there from the top of
 * Music/, where they were in no folder and so on no shelf (Eric's call,
 * 2026-10-05). An ordinary album in every way but one: it is no record, so
 * Album Art leaves it alone, and its cover is the one the launcher puts at
 * Music/.media/Singles.png. Now Playing shows the playing song's own picture
 * when its file carries one (np_cover). */
/* `solo`: a film, an album of one video. `show`: every episode of one show.
 * `own`: the folder is this film's or this show's alone, so its picture and
 * its cover's place are the folder's; without it they go by the name, beside
 * whatever else is in there. `dir` is how much of the first track's path is
 * that folder, `year` what a film's or a show's name says (0 for nothing).
 * `book` is kind == ML_BOOKS, kept for everything written before videos. */
typedef struct {
	char name[128];
	int first, n;                       /* tracks[first..] */
	bool book, singles, solo, show, own, clip;
	short year;
	int dir;
	ml_kind kind;
} ml_album;
#define ML_SINGLES "Singles"
typedef struct { char name[128]; int first, n; bool book; ml_kind kind; } ml_artist; /* albums[first..] */

typedef struct {
	ml_artist *artists; int nartists;
	ml_album  *albums;  int nalbums;
	ml_track  *tracks;  int ntracks;
} ml_lib;

/* Scan `root`. False only when the folder is not there; an empty folder is an
 * empty library and true. `path` in each track is relative to `root`. */
bool ml_scan(const char *root, ml_lib *out);

/* A card's three folders into one library: <card>/Music, <card>/Audiobooks,
 * whose albums and artists are marked `book`, then <card>/Videos. One library
 * rather than three, so that "which album is this track in" has one answer
 * whichever kind is playing. Paths are relative to the card - "Music/...",
 * "Audiobooks/..." and "Videos/..." - and so is everything built from them.
 * False only when none of the folders is there. */
bool ml_scan_card(const char *card, ml_lib *out);

/* The videos of <card>/Videos as a list: each one's path from the card, ended
 * by a NUL, one after another in the order a read finds them, folders at any
 * depth. Everything the shelf shows of them comes from this list, so a start
 * makes the shelf from the last one it kept and reads the folders after its
 * first frame (src/shelfbuild.c). `folder`: Videos/ is there. */
typedef struct {
	char  *text;
	size_t len, cap;
	int    n;
	bool   folder;
} ml_videos;

void ml_videos_read(const char *card, ml_videos *out);
bool ml_videos_same(const ml_videos *a, const ml_videos *b);
bool ml_videos_copy(const ml_videos *from, ml_videos *to);
void ml_videos_free(ml_videos *v);
/* Kept in `path`, whole or not at all. A file that is missing, cut short or
 * not this is no list: false, and `out` is empty. */
bool ml_videos_save(const char *path, const ml_videos *v);
bool ml_videos_load(const char *path, ml_videos *out);
/* A folder choice applies to its children unless a closer choice wins.
 * Music videos are single tracks, never episodes or films. */
typedef enum { ML_FOLDER_AUTO, ML_FOLDER_CLIPS, ML_FOLDER_SHOW, ML_FOLDER_FILMS } ml_folder_type;
typedef struct ml_folder_rule {
	struct ml_folder_rule *next;
	ml_folder_type type;
	char rel[LIB_PATH];
} ml_folder_rule;

void ml_clip_artist(const ml_track *t, char *out, size_t n);
bool ml_scan_card_typed(const char *card, const ml_videos *v, ml_lib *out, const ml_folder_rule *rules);

/* ml_scan_card with the videos of `v`, and Videos/ not read */
bool ml_scan_card_with(const char *card, const ml_videos *v, ml_lib *out);

/* How many albums of one kind: books, or music; ML_ALL, every album. */
int ml_count(const ml_lib *l, bool books);
int ml_count_kind(const ml_lib *l, ml_kind k);
void ml_free(ml_lib *lib);

/* Whether a file name is audio MP4 plays, by extension. An .mp4 counts: in
 * Music it is a song, and if it has a picture too the player shows it. */
bool ml_is_audio(const char *name);
/* Whether a file name is a video MP4 plays, by extension: what Videos lists.
 * Which of them play at full speed is a matter of size and codec, not of
 * name; see src/mp4d/vid.c. */
bool ml_is_video(const char *name);

/* The name a track is shown by: no extension, and no leading track number -
 * "03 High And Dry.mp3" is "High And Dry". */
void ml_track_name(const char *file, char *out, int n);

/* Names as the shelf shows them, the card untouched. A name with no spaces
 * whose words are joined by dots or underscores, the way some downloads come
 * ("American.Music", "Used.To.Be", "Violent.Femmes.-.Why.Do.Birds.Sing_..."),
 * gets spaces; "R.E.M." does not, a word of three letters or more being what
 * tells words from initials. An album's also loses its artist in front
 * ("Artist - "), a release year and everything after it, and words that only
 * name a format ("Mp3", "320kbps"). */
void ml_clean_words(char *s);
void ml_clean_album(char *s, const char *artist);

/* The same, as names to rename to on the card (Tidy names, on the transfer
 * page): a file keeps its track number and its extension, so "01..American.
 * Music.mp3" is "01 American Music.mp3", and a folder is named as the shelf
 * shows it. False when there is nothing to change. */
bool ml_tidy_file(const char *name, char *out, size_t n);
bool ml_tidy_folder(const char *name, const char *artist, char *out, size_t n);

/* The album `track` - a path relative to the root - is in, or -1. By folder,
 * not by name: two artists can each have a "Greatest Hits", and the folder is
 * the one thing that tells them apart. A video by its file: a show's are in
 * many folders and a folder has many films. */
int ml_album_of(const ml_lib *l, const char *track);

/* Where album `al`'s cover is kept, without its extension: in a .media folder
 * beside the album's own, named after it - the way box art sits in
 * Roms/<system>/.media. Music/Radiohead/The Bends keeps its cover in
 * Music/Radiohead/.media/The Bends.jpg, and a folder of tracks straight under
 * the root keeps its in Music/.media. The scan skips dot folders, so a .media
 * is never taken for an album. "" for an album with no tracks. */
void ml_cover_base(const char *root, const ml_lib *l, int al, char *out, size_t n);
/* The same for one file, `path` relative to the root: the .media beside it,
 * named after it without its extension. Videos/Film.mp4 keeps its cover in
 * Videos/.media/Film.jpg, and a song of Singles, whose songs share no cover,
 * its own in Music/Singles/.media. */
void ml_file_cover_base(const char *root, const char *path, char *out, size_t n);

/* A picture kept in album `al`'s own folder: cover, folder or poster, .jpg or .png,
 * in any case, and failing those the folder's only picture - a book is often
 * a folder of files and one image named after the book. For an album whose
 * files carry no picture of their own. */
bool ml_folder_image(const char *root, const ml_lib *l, int al, char *out, size_t n);

/* One video's own picture: where the frame MP4 takes of it is kept, without
 * its extension (.media beside the file, named after it), and a picture kept
 * beside it under its name (Film.jpg, or Film-thumb.jpg as Kodi names them) */
void ml_video_base(const char *root, const ml_lib *l, int track, char *out, size_t n);
bool ml_video_image(const char *root, const ml_lib *l, int track, char *out, size_t n);

/* A show's seasons, in the order they are watched (Specials last): how many,
 * and the `k`th's number, its first episode's place in the album and how many
 * it has. False past the last. */
int ml_seasons(const ml_lib *l, int al);
bool ml_season(const ml_lib *l, int al, int k, int *season, int *first, int *n);

/* The orders MP4's shelf can be in, which its menu's Sort By steps through.
 *
 * By artist is the folder's own order, the scan's: artists alphabetically,
 * then each one's albums. By album is the same albums by their own titles, the
 * artist breaking a tie - two artists can each have a "Greatest Hits". Case
 * does not count and leading articles do, in both, as on a games shelf.
 *
 * Nothing here orders by date or by listening. MP4 keeps no record of what
 * was played, and the card knows no release years - the tags that carry them
 * are read by the daemon, not the scan. */
typedef enum { ML_BY_ARTIST, ML_BY_ALBUM, ML_ORDERS } ml_order;

/* What the setting stores, and what the menu row shows - which for books is
 * Author and Title, the same two orders under the names a book goes by. */
const char *ml_order_name(ml_order o);
const char *ml_order_label(ml_order o, bool books);
/* The same for any kind: on videos the two orders are Folder - Videos as it
 * is laid out, its folders and then its loose films - and Title, and so they
 * are on All's shelf. */
const char *ml_order_label_kind(ml_order o, ml_kind k);
/* The order a stored name is. By artist for one it does not know. */
ml_order ml_order_index(const char *name);

/* The shelf of one kind in order `by`: out[k] is the album card k is, for
 * every album that is a book or is not, as `books` says. Returns how many.
 * Out of memory it is the scan's order, which is a shelf and not a wrong one. */
int ml_shelf_order(const ml_lib *l, ml_order by, bool books, int *out);
/* ...of any kind. ML_ALL is every album, music, books and videos mixed: by
 * title in the album order, and in the folder order by the folder each is
 * in - the artist's, the author's, the series' - so Music/Radiohead and
 * Videos/Breaking Bad stand where their names put them, rather than every
 * song before every film. A film loose in Videos goes by its own name. */
int ml_shelf_order_kind(const ml_lib *l, ml_order by, ml_kind k, int *out);

#endif

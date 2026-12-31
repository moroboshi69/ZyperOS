/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MP4BROWSE_H
#define ZYPEROS_MP4BROWSE_H
#include "mpage.h"
#include "ds/pixel.h"
#include "mp4songs.h"

/* These are views of the music index and the scanned video library.
 * Playback and the queue stay with the existing players. */
typedef enum { MBR_ALBUMS, MBR_ARTISTS, MBR_CLIPS, MBR_ALL, MBR_SHOWS, MBR_FILMS, MBR_COUNT } mb_kind;
mp4_exit mp4_browser(app *a, mb_kind initial);
/* A library choice changes the current tab without nesting another browser. */
mp4_exit mp4_library_tab(app *a, mb_kind current, mb_kind *target);
mp4_exit mp4_video_library(app *a, mb_kind *target);
void mb_text_line(SDL_Renderer *r, TTF_Font *font, const char *s, int x, int cy, int width, SDL_Color ink,
                  unsigned phase, uint32_t *wait);
void mb_backdrop(SDL_Renderer *r, SDL_Texture *pic, int bottom, float opacity);
void mb_glyph(SDL_Renderer *r, ds_pixel p, int cx, int cy, int size);
void mb_image_in(SDL_Renderer *r, SDL_Texture *tex, SDL_Rect box, int radius, bool crop);
void mp4_film_shot(app *a, int row);
void mp4_episode_body(app *a, mpage *p, const shelf_frame *sf, uint32_t *wait, int album, int track);
const ms_lib *music_model(void);
mp4_exit music_artist_open(app *a, int artist, bool play);
int video_show_next(int al);
/* The Details of the song `path`, over a page: true to leave it, `how` said */
bool music_song_more(app *a, mpage *p, const char *path, mp4_exit *how);
/* The Details of an album (`artist` -1), or of an artist (`album` -1) */
bool music_list_more(app *a, mpage *p, int album, int artist, mp4_exit *how);
mp4_exit video_item_open(app *a, int al, int ep);
bool video_item_more(app *a, mpage *p, int al, int ep, const int *films, int nfilms, mp4_exit *how);
void video_mark_toggle(int track);
/* A video from its start; and the whole season episode `ep` is in, watched */
mp4_exit video_from_start(app *a, int al, int ep, const int *films, int nfilms);
void video_season_watched(int al, int ep);
#endif

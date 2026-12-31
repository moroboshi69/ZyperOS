/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MP4_SCREEN_H
#define ZYPEROS_MP4_SCREEN_H

/* MP4 (DESIGN.md 11.21): the covers asked for and loaded, the play mode,
 * what MP4 is open over, audiobooks and their chapters, Album Art, and
 * album covers sent from the web page. The screens are src/mp4_screen.c;
 * Now Playing is src/nowplaying_screen.c. */
#include "mp4art.h"
#include "mp4queue.h"
#include "app.h"
#include "panel.h"

/* What main.c uses of it; each is described where it is defined */
bool cover_file(int al, char *out, size_t n);
bool cover_none(int al);
/* A video's own picture, by its number in the library: one beside it, or a
 * frame MP4 takes of it. False while that is not known, or for none. */
bool video_picture(int track, char *out, size_t n);
void cover_recheck(int al);
void cover_shape(SDL_Surface **ps);
void mp4_card_want(app *a, int s, int i);
/* A on the MP4 system card opens the resume panel without starting playback. */
void mp4_browse(app *a);
/* Its Captures alone, from What's New */
void mp4_captures(app *a);
void mp4_set_mode(muq_mode mode);
/* A player opened over a page returns to that page on SELECT over PICO-8. */
extern bool g_mp4_paged;
/* The list of books, and the home panel's direct play and chapter actions. */
mp4_exit mp4_books(app *a);
mp4_exit mp4_home_book(app *a, int al, bool chapters);
/* X on a book: Play, and its files. Over Now Playing, on the book that is on:
 * Rewind After a Break, the Sleep Timer, its files and Lock Screen. */
mp4_exit mp4_book_more(app *a, int al, bool now, void (*under)(app *, void *), void *ctx);
char *albums_wanted(size_t *len, char *why, size_t wn);
char *album_pick(int id, const char *json, size_t n, size_t *len,
                 char *why, size_t wn);
void xfer_after_write(const char *abs);

/* Album Art's albums to ask about (every one with no cover, or one too
 * small), up to `max`: how many; and a cover that arrived for album `al`
 * from release group `rg`, remembered and shown. For Downloads' music lane
 * (src/musicdl.h). */
int  mp4_art_jobs(mp4art_job *jobs, int max);
void mp4_art_landed(app *a, int al, const char *rg);
/* Album Art's own panel is open, with its run or about to start it: the
 * lane starts no run of its own under it (there is one run, src/mp4art.h) */
bool mp4_art_panel(void);

#endif

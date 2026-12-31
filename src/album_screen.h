/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_ALBUM_SCREEN_H
#define ZYPEROS_ALBUM_SCREEN_H

/* Album's page (DESIGN.md 11.68): the card's pictures on a page of their
 * own, where the home's Screenshots shelf was. Two tabs on L1 and R1: the
 * Library, every picture in one stream under a heading a day, and the
 * Albums (Favorites, Pictures, one a game, Recently Deleted). src/album.h is
 * what it shows, src/albumgrid.h where, src/album_view.c the picture on the
 * whole screen.
 *
 * My picks in the Album lab (2026-12-22), each in one place:
 * 1. Its own page, not a shelf's four Views.
 * 2. Five pictures in a row (DS_ALBUM_TILE, src/albumgrid.h).
 * 3. A picture cut to a square from its middle; the viewer shows all of it.
 * 4. Delete, in Details (X), asks nothing: the picture stays 30 days in Recently Deleted
 *    (ALB_KEEP_DAYS, src/album.h). */
#include "album.h"
#include "app.h"
#include "texload.h"

#include <stdbool.h>

/* The art workers' private places for Album's pictures (src/texload.h): a
 * tile's, idx the cell; the viewer's; and a game's cover */
#define ALBUM_TILE_SYS (-210)
#define ALBUM_VIEW_SYS (-211)

/* Captures or Photos, a page of MP4's: from its home and from Search */
mp4_exit album_page(app *a, alb_section s);
/* The same on the capture `path`, at once: it opens, or its Details do, and
 * leaving it is leaving the page. The page alone when it is not there. */
mp4_exit album_page_on(app *a, alb_section s, const char *path, bool details);
/* The game of the capture `path`, or the folder of the picture, by itself */
mp4_exit album_page_whole(app *a, alb_section s, const char *path);
/* A capture's game as its shelf names it */
void album_game_name(app *a, const alb_item *it, char *out, size_t n);
/* A picture the workers made for the page, the viewer or an album's corner
 * (texload_deliver's result): true when it was Album's, taken or freed. The
 * shelf's own pass gives it every result it gets, since a menu over the page
 * draws through that pass. */
bool album_put(texload_got *g);

/* When a picture was taken (shot_secs), as Album says it: "Yesterday 21:40",
 * "3 months ago" */
void album_when_words(long when, char *out, size_t n);

/* --album NAME, for a shot: library, library-scrolled, albums, open,
 * deleted, deleted-empty, empty, or delete-now (X on the first picture); and the viewer's (src/album_view.h):
 * viewer, viewer-bars-off, viewer-photo, viewer-broken, sheet,
 * sheet-deleted; the shot itself */
extern const char *shot_album;
extern int shot_album_day[3];     /* --album-day: year, month, day; 0 for today */
void album_shot(app *a);

#endif

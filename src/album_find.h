/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_ALBUM_FIND_H
#define ZYPEROS_ALBUM_FIND_H

/* Search in Album (DESIGN.md 11.68): its games, its folders, its photos and the
 * clips the player named, each once, over the page as a list with a picture
 * each. What is typed finds as Search Games does (src/search.h). */
#include "album_state.h"
#include "texload.h"

typedef enum {
	ALBUM_FIND_NONE,       /* closed: the page as it was */
	ALBUM_FIND_ALBUM,      /* a game or a folder, which `path` is the newest of */
	ALBUM_FIND_ONE,        /* a photo or a clip, `path` */
	ALBUM_FIND_GONE        /* the page is to go too */
} album_found;
/* `under` draws the page; `path` room for alb_item's */
album_found album_find(album_state *st, void (*under)(app *a, void *ctx), char *path, size_t n);
/* A picture the workers made for the list (ALBUM_FIND_SYS) */
void album_find_got(SDL_Renderer *r, texload_got *g);
/* A shot: what `query` finds */
void album_find_shot(album_state *st, void (*under)(app *a, void *ctx), const char *query);

#endif

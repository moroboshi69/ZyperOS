/* SPDX-License-Identifier: GPL-3.0-only */
/* An app's icon as the Apps shelf draws it (DESIGN.md 11.102): the maker's
 * pixel art on its flat plate, a square, made the shelf's cover. The picture
 * is scaled by whole pixels' nearest, never smoothed, so its cells stay
 * whole, and its corners are rounded here, 19% of its side: a plate's own
 * shape, not a cover's radius-card. With Corners on Square it is square.
 *
 * Three plates: an app's icon.png; the plain plate of an app with no icon
 * (none beside its pack yet, or one that is no picture), in the theme's
 * raised; and the store's entry, the arrow into a tray on the accent, the
 * one icon that is the system's own. A stopped app's is drawn grey, at 70%
 * of its light.
 *
 * An icon's file is a stranger's: it is held to an icon's size from its own
 * header before it is decoded, and decoded as a PNG only (apps_icon_read,
 * src/appshelf.h). One that is refused has the plain plate.
 *
 * Surfaces only, no renderer and no theme read: the colors come in the
 * order, so an art worker makes it (src/texload.h) and the frame only makes
 * its texture. */
#ifndef ZYPEROS_APPICON_H
#define ZYPEROS_APPICON_H

#include <SDL.h>
#include <stdbool.h>

/* The side an icon is made at: over the cover row's largest (328), so the
 * row only ever draws it smaller */
#define APPICON_SIDE   512
/* Its corners, of its side (DESIGN.md 11.102) */
#define APPICON_CORNER 0.19f
/* A stopped app's light (11.102) */
#define APPICON_STOPPED_LIGHT 0.70f

typedef enum { APPICON_APP = 1, APPICON_STORE } appicon_kind;

typedef struct {
	appicon_kind kind;
	bool grey;        /* a stopped app's */
	bool square;      /* Corners: Square */
	unsigned plate;   /* 0xRRGGBB: the plain plate's raised, the store's accent */
	unsigned mark;    /* 0xRRGGBB: the store's mark, on-accent */
} appicon_order;

/* The icon for `o` from the picture at `path` (NULL or "" for none), ARGB,
 * APPICON_SIDE square; the caller frees it. `plain`, when not NULL: it is a
 * plate of the order's colors (no picture was read, or it is the store's),
 * so it is the theme's and is made again when the theme or the accent
 * changes; a maker's picture is no theme's. NULL with no memory. */
SDL_Surface *appicon_make(const appicon_order *o, const char *path, bool *plain);

#endif

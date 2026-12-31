/* SPDX-License-Identifier: GPL-3.0-only */
/* One frame read back (plat_grab_next), for everyone who asked for it: the
 * screenshot, the lock and Quick Settings may ask in the same frame. Each
 * gets a surface of its own and frees it, so none may free another's; the
 * frame itself goes to one of them, and to nobody only when nobody asked.
 * A copy that could not be made is NULL, as a frame that was not read is.
 * tools/sheetdoor-check.c holds every set of askers. */
#ifndef ZYPEROS_FRAMEGRAB_H
#define ZYPEROS_FRAMEGRAB_H

#include <SDL.h>
#include <stdbool.h>

typedef struct {
	SDL_Surface *shot, *lock, *sheet;
} frame_grab;

static inline frame_grab frame_grab_share(SDL_Surface *frame, bool shot, bool lock, bool sheet)
{
	frame_grab g = { NULL, NULL, NULL };

	if (sheet) g.sheet = frame && (lock || shot) ? SDL_DuplicateSurface(frame) : frame;
	if (lock) g.lock = frame && shot ? SDL_DuplicateSurface(frame) : frame;
	if (shot) g.shot = frame;
	if (!shot && !lock && !sheet && frame) SDL_FreeSurface(frame);
	return g;
}

#endif

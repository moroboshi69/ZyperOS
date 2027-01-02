/* SPDX-License-Identifier: GPL-3.0-only */
/* Album's pages as a video tape shows them (DESIGN.md 11.68): its lists, its
 * menus, Help, a picture and the slideshow, with VHS Effect on. A recorder's
 * blue screen and letters are the look's (look_tape, ui_tape); this is the
 * tape: each whole frame, as it is shown, smeared, its colors a little apart,
 * its lines not quite straight, with the noise and the lines of a television
 * on it. So nothing of a page has to know. A clip that plays has the same from
 * diatom/src/tapelook.h, and is not drawn through here. */
#ifndef ZYPEROS_TAPEGLASS_H
#define ZYPEROS_TAPEGLASS_H

#include <SDL.h>
#include <stdbool.h>

/* On or off from the next frame, letters and colors with it. Between two
 * frames; the frame thread's. */
void tapeglass(bool on);
bool tapeglass_on(void);

/* The frame in `r`'s target, a texture, through it. Nothing while it is off.
 * plat_grab_frame's, once a frame. */
void tapeglass_draw(SDL_Renderer *r);

/* A shot's: all of it in one place, however late it is drawn */
void tapeglass_still(bool still);

/* The renderer is about to go: its textures go now */
void tapeglass_forget(void);

#endif

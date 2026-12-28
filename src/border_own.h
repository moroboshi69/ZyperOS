/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_BORDER_OWN_H
#define ZYPEROS_BORDER_OWN_H

/* Your Own border's picture as a list and the frame show it: SDL alone, no
 * launcher (tools/border-own-check.c). */
#include <SDL.h>
#include <stdbool.h>
#include <stddef.h>

/* The picture at `png` cut to the shape `w` x `h` from its middle and made
 * that size, smoothly, opaque: a surface the caller frees, or NULL */
SDL_Surface *border_own_surface(const char *png, int w, int h);

/* The same for the picture `file`, kept while it is the same file at the same
 * size: a list draws it many times, and one sent from a phone over the last
 * has its name. `key` the file with its size and its time, to know its
 * picture by. The picture stays this one's. */
SDL_Surface *border_own_kept(const char *file, int w, int h, char *key, size_t n);

/* How border_own_surface makes a picture, as a number: one more with each
 * change to its cut, its scale or its colors, so no made file of before is
 * taken for one of now */
#define BORDER_OWN_MADE_AS 1

/* That key for `file` at `w` x `h`, with nothing read but the file's facts */
void border_own_key(const char *file, int w, int h, char *key, size_t n);

/* `s`, ARGB8888 at the surface's size, written to `path` as a DTOV file
 * (Diatom's overlay format, which Diatom's Border and your PICO-8's shim
 * read): true when it is there whole */
bool border_write_dtov(SDL_Surface *s, const char *path);

/* THE MADE FILE. A picture may be many times the screen (BORDER_PNG_MAX), and
 * to decode it costs a second and a hundred megabytes on a small handheld: so
 * it is made the surface's size once, when it is chosen (the page puts it in,
 * a list draws it), and kept as a DTOV file with the key of the picture it is
 * of beside it. A game's start then sends that file and decodes nothing.
 * border_own_made_is: `made` is whole and of the picture `key` names.
 * border_own_made_put: `s` written as `made`, its folders made, for `key`,
 * the picture on the card before its key is; false on a card that did not
 * take it, with no made file left there. */
bool border_own_made_is(const char *made, const char *key);
bool border_own_made_put(SDL_Surface *s, const char *made, const char *key);

#endif

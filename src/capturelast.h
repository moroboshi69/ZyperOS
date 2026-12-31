/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_CAPTURELAST_H
#define ZYPEROS_CAPTURELAST_H

/* The screenshot or clip looked at last, for the large picture on the media
 * app's home (DESIGN.md 11.93): what was used last is one press away there,
 * and a capture is one of the four it can be. Kept in the handheld's settings
 * and written when it changes alone. */
#include "album.h"

#include <stdbool.h>

/* The viewer had this one last, called `name` there */
void captures_last_is(const alb_item *it, const char *name);
/* A song, a video or a book has been on since: that is what was used last */
void captures_last_passed(void);
/* That one, looked for on the card; false for none. *latest: nothing else of
 * the app has been on since. */
bool captures_last(alb_item *it, char *name, size_t n, bool *latest);
/* Another number after each change, so nobody looks at the card to know */
unsigned captures_last_gen(void);

#endif

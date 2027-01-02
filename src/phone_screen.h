/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PHONE_SCREEN_H
#define ZYPEROS_PHONE_SCREEN_H

#include <stdbool.h>

#include "app.h"

/* Album's Send to Phone: a page with a code that a phone on the same Wi-Fi
 * opens `path` with, a picture or a video, until the page closes
 * (src/filelink.h). Returns once it has. */
void phone_screen(app *a, const char *path);
/* Whether a phone can show that kind of file: no clip of a rewind, which only
 * ZyperOS plays */
bool phone_takes(const char *path);
/* The page with a code of a made-up link, for a shot: 0 waits, 1 sends, 2 sent,
 * 3 with no Wi-Fi */
void phone_preview(app *a, int state);

#endif

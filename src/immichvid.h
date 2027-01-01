/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_IMMICHVID_H
#define ZYPEROS_IMMICHVID_H

/* A video of the server's, for Album's viewer: Immich's own smaller copy where
 * it made one, else the file itself, brought in parts (src/farvid.h). Nothing
 * of it is kept on the card. farvid_close ends it. */
#include <stdbool.h>
#include <stddef.h>

/* `id` as the photo's; `path` is what MP4 plays */
bool immvid_open(const char *id, char *path, size_t n);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SYNCSTART_H
#define ZYPEROS_SYNCSTART_H

/* A game's start with Sync on, its wait (sync_before_game, src/sync_screen.c):
 * for Wi-Fi on its way, then for a newer save on its way. The loading picture
 * says for what, and B plays with the save this handheld has. A file of its
 * own so tools/syncstart-check.c runs it with no window. */

#include "app.h"

/* The game's folder, its name and the rest as syncd_fetching takes them;
 * `t0`: when the start began, plat_now_ms */
void sync_start_wait(app *a, const char *folder, const char *stem, const char *base, const char *bios, unsigned t0);

#endif

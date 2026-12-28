/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SHOTS_SCREEN_H
#define ZYPEROS_SHOTS_SCREEN_H

/* Album's group on the home (DESIGN.md 11.68; src/shelfbuild.c builds it
 * from the Screenshot hotkey's pictures, src/shotname.h names their files):
 * which shelf it is, and the word that a game took a picture. The group is
 * a card on the home and nothing more: A on it opens Album's page
 * (src/album_screen.h), which is where the pictures are shown. Until
 * 2026-12-22 it was a shelf of its own, the Screenshots shelf, with a
 * shelf's four Views. */
#include "app.h"

#include <stdbool.h>

/* Whether shelf `s` is Album's group */
bool shots_shelf(app *a, int s);

/* Diatom said a shot was written (main.c's on_hotkey): one picture more, which
 * the group says once the game ends (shelf_album_pass, src/shelfbuild.h) */
void shots_taken(void);
/* Album's pictures are others, and maybe as many: counted again later */
void shots_changed(void);
/* What both said since it was last asked: how many were taken, -1 for nothing */
int  shots_take_new(void);

#endif

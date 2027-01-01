/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SHOTS_SCREEN_H
#define ZYPEROS_SHOTS_SCREEN_H

/* The word that a game took a picture (the Screenshot hotkey's,
 * src/shotname.h names their files), for the count of what MP4's Captures
 * have (src/shelfbuild.h, DESIGN.md 11.68). */
/* Diatom said a shot was written (main.c's on_hotkey): one picture more, which
 * is counted once the game ends (shelf_album_pass, src/shelfbuild.h) */
void shots_taken(void);
/* Album's pictures are others, and maybe as many: counted again later */
void shots_changed(void);
/* What both said since it was last asked: how many were taken, -1 for nothing */
int  shots_take_new(void);

#endif

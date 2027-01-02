/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_ALBUMVHS_H
#define ZYPEROS_ALBUMVHS_H

#include <stdbool.h>

/* VHS Effect in Album (DESIGN.md 11.68): one setting, turned in Album Settings
 * and in a clip's Details, where it shows at once. MP4's films have one of
 * their own (src/vidtape.h). */
typedef enum { ALBUM_VHS_OFF, ALBUM_VHS_CLIPS, ALBUM_VHS_ALL, ALBUM_VHS } album_vhs_is;

album_vhs_is album_vhs(void);
void album_vhs_turn(int d);
/* Album is open, or not: with All Album its pages are a tape's (src/tapeglass.h) */
void album_vhs_page(bool open);
/* One of Album's clips is, or not: its menu and Help are with Clips Only too, and
 * nothing of this file's is over a recorded one that plays, whose player has its
 * own (src/vidtape.h). Back to the page's with ALBUM_VHS_PAGE. */
typedef enum { ALBUM_VHS_PAGE, ALBUM_VHS_PLAYS, ALBUM_VHS_OVER } album_vhs_place;
void album_vhs_at(album_vhs_place where);
/* Its value, as a row has it */
const char *album_vhs_word(void);
/* A shot's: as `is`, and not kept */
void album_vhs_shot(album_vhs_is is);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_ALBUMVHS_H
#define ZYPEROS_ALBUMVHS_H

/* VHS Effect in Album (DESIGN.md 11.68): one setting, turned in Album Settings
 * and in a clip's Details, where it shows at once. MP4's films have one of
 * their own (src/vidtape.h). */
typedef enum { ALBUM_VHS_OFF, ALBUM_VHS_CLIPS, ALBUM_VHS_ALL, ALBUM_VHS } album_vhs_is;

album_vhs_is album_vhs(void);
void album_vhs_turn(int d);
/* Its value, as a row has it */
const char *album_vhs_word(void);

#endif

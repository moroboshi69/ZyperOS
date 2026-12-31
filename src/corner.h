/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_CORNER_H
#define ZYPEROS_CORNER_H

/* What a frame has at the top right, for a sign beside the frame that stands
 * left of it (src/recsign.h). Who draws something there says so, in each frame
 * that has it: the top bar its marks, Album's viewer its count. A frame in
 * which nobody does has nothing there. */

/* The left edge of the first of them, in units */
void corner_taken(int left);
/* This frame is drawn over the last one, and has what that had */
void corner_kept(void);
/* The screen was cleared, or what was there is covered */
void corner_none(void);
/* The frame is whole, at its present (plat_set_frame) */
void corner_frame_end(void);
/* That edge in the frame being drawn, or in the last one until it is said for
 * this; 0 for nothing there */
int corner_left(void);

#endif

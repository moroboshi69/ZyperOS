/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef PRIVATE_PANEL_H
#define PRIVATE_PANEL_H

/* The launcher's panel in a file, for a capture of it on a computer: written
 * by tools/private-watch.c, read by tools/private-panel.c */
#include <stdint.h>

#define PANEL_W 640
#define PANEL_H 480
/* A block in the captured picture's corner, one color for a frame with a
 * secret on it and one for a frame with none; the card has neither */
#define PANEL_BLOCK 64

typedef struct {
	uint32_t seq;                   /* odd while it is written; 0: no frame yet */
	uint32_t bits;                  /* the secrets on it */
	uint32_t px[PANEL_W * PANEL_H];
} panel_shared;

#endif

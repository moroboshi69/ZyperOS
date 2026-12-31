/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PIXTAPE_MAT_H
#define ZYPEROS_PIXTAPE_MAT_H

/* The seven tapes' materials (DESIGN.md 11.64): one table for the tape of
 * Now Playing (src/pixtape.h) and the small one of Quick Settings' song tile
 * (src/pixtape_small.h). No SDL, here and in src/pixtape_mat.c, so a check
 * of plain C reads it too. */

#include <stdbool.h>

#include "mp4look.h"

/* A style's materials and its print: the shell, the paper and the ink the
 * words are in (0xRRGGBB) */
typedef struct {
	unsigned shell, rim, inside, paper, hub, ink, dim, mark, print, outline;
	unsigned deco, deco2;   /* its stripes or bands; 0 for none or the cover's */
	float    shell_a;       /* Clear's see-through shell */
	bool     light_shell, dark_paper, worn;
} pt_mat;

const pt_mat *pt_material(mp4t_id style);

#endif

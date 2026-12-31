/* SPDX-License-Identifier: GPL-3.0-only */
/* The seven tapes' materials: see pixtape_mat.h. */
#include "pixtape_mat.h"

/* Each style's colors, the lab's (DESIGN.md 1: a tape keeps its own, as a
 * cover does); the outline the dark navy-to-black the home's art has round
 * a light thing and near black round a dark one */
static const pt_mat MAT[MP4T_COUNT] = {
	[MP4T_PINSTRIPE] = { 0x1c1d1c, 0x3b3d3c, 0x0e0f0e, 0xf3ecd8, 0xefeee8, 0x22201c, 0x6e6757, 0x22201c,
	                     0x22201c, 0x09090b, 0xdf442b, 0, 1, false, false, false },
	[MP4T_BAND]      = { 0x1c1d1c, 0x3b3d3c, 0x0e0f0e, 0xf4efe0, 0xefeee8, 0x22201c, 0x6e6757, 0x22201c,
	                     0xffffff, 0x09090b, 0, 0, 1, false, false, false },
	[MP4T_FERRIC]    = { 0xe9e0c9, 0xc3b796, 0x2a211c, 0xf6f0de, 0xefeee8, 0x2b241e, 0x7a6c58, 0x2b241e,
	                     0xf6f0de, 0x5a4a36, 0x5d4032, 0xa8b39a, 1, true, false, false },
	[MP4T_METAL]     = { 0x171717, 0x2e2e2d, 0x070707, 0x131313, 0xd9d6cb, 0xd8b763, 0xa98f4f, 0xd8b763,
	                     0xd8b763, 0x030303, 0, 0, 1, false, true, false },
	[MP4T_CLEAR]     = { 0xecede8, 0x969892, 0, 0xf5f4ee, 0xf1f0ea, 0x1d1f1d, 0x666a66, 0x1d1f1d,
	                     0x1d1f1d, 0x7d7f79, 0, 0, 0.22f, true, false, false },
	[MP4T_RED]       = { 0xc93a2b, 0x9a291d, 0x1a0f0c, 0xf2ead6, 0xefeee8, 0x1f1c18, 0x6c6455, 0x1f1c18,
	                     0x1f1c18, 0x5e140d, 0x1f1c18, 0, 1, false, false, false },
	[MP4T_WORN]      = { 0x1e1f1e, 0x3c3e3d, 0x0f100f, 0xf1e8cf, 0xe8e6dc, 0x2a2520, 0x5e5548, 0x2a2520,
	                     0x2a2520, 0x09090b, 0xc2513b, 0, 1, false, false, true },
};

const pt_mat *pt_material(mp4t_id style)
{
	return &MAT[style >= 0 && style < MP4T_COUNT ? style : MP4T_DEFAULT];
}

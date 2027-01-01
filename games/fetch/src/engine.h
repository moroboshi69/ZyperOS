/* SPDX-License-Identifier: GPL-3.0-only */
/* Fetch: what src/engine.asm does for the game, and its shared words */
#ifndef FETCH_ENGINE_H
#define FETCH_ENGINE_H
#include <snes.h>

extern u16 nmi_ready, nmi_len, nmi_palette, nmi_sky, nmi_bright, nmi_cam, nmi_back;
extern u16 nmi_queue[160];       /* VRAM word address, source, its bank | VMAIN << 8, bytes */
extern u16 nmi_drift[4];
extern u16 busy_now;            /* lines since the blank began, at ms_end */
extern u16 ms_x, ms_y, ms_p, ms_attr, ms_o, ms_last;

extern u16 snd_queue[8], snd_in, snd_out, mus_volume, mus_again, mus_level, mus_low, mus_high;

/* An effect at a place of the picture (0 to 255), so many half tones up */
#define SOUND(id, x, note) { snd_queue[(snd_in >> 1) & 7] = (id) | (((x) & 0xe0) | (u16)(note) << 8); snd_in += 2; }

void sound_load(void);
void fetch_nmi(void);
void lines_init(void);
void draw(u16 what, s16 x, s16 y, u16 attr);
void ms_draw(void);
void fx_move(void);
void ms_end(void);

/* A sprite's priority, and another palette than its own: ms_attr */
#define PRIO(p)    ((p) << 12)
#define RECOLOR(n) ((n) << 9)
#endif

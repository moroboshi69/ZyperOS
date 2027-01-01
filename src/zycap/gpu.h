/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYCAP_GPU_H
#define ZYCAP_GPU_H

/* The panel's framebuffer made into the picture an encoder takes, by the GPU:
 * NV12, upright, the whole size or half of each side. The CPU then only copies
 * a third of the panel's bytes, from memory it caches: 9 % of a core where its
 * own read took 25 to 36 (Pixel 2 and R36S, 640x480 at 30, 2026-12-23), and a
 * Super Nintendo game on an R36S lost 0.7 % of its frames in place of 7.8.
 *
 * A lossless share uses an upright full-size XRGB target instead.
 * Its context is the GPU's lowest in rank. */
#include "panel.h"
#include "source.h"

bool gpu_open(void);
void gpu_close(void);

/* False for a failing GPU. Missing a slot is a skip; a NULL result
 * means no pixels ready, with a pollable fence for any pending work. */
bool gpu_submit(const panel_fb *f, const cap_slot *is, bool turn);
source_job *gpu_submitted(void);
int gpu_fd(void);
bool gpu_take(source_job *job, double *ms, const uint8_t **px);
bool gpu_done(void);

#endif

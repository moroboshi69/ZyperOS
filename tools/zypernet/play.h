/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_PLAY_H
#define ZYPERNET_PLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "zypernet.h"

/* Desktop lab only. Call on the main thread. Sample the local controls
 * once per new frame, and suppress sound and video during replay. */
bool play_open(double fps, double sample_rate, bool headless);
int play_pad(zn_pad *pad, bool n64); /* 1 pad, 0 quit, -1 display failure */
void play_video(const void *data, unsigned w, unsigned h, size_t pitch, unsigned format);
void play_audio(const int16_t *data, size_t frames);
void play_close(void);

#endif

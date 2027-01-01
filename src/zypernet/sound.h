/* SPDX-License-Identifier: GPL-3.0-only */
/* The game's sound for a guest: the share's 16-bit mono samples (gameshare.h)
 * in a quarter of the bytes, for the page's own reader (res/web/play/sound.js).
 *
 * Message, little-endian:
 *   byte 0      'U'
 *   byte 1      1 when sound was left out before this one (the guest's link
 *               was too slow, or it has just asked): the page drops what it
 *               has queued; else 0
 *   bytes 2-3   samples a second, u16
 *   bytes 4-5   the predictor before the first sample, i16
 *   byte 6      the step's index before it, 0 to 88
 *   byte 7      0
 *   rest        two samples a byte, the first in the low half: IMA ADPCM
 *
 * Each message says its own start, so one that is left out costs its own
 * time and nothing after it. 32000 samples a second are 16 kB. */
#ifndef ZYPERNET_SOUND_H
#define ZYPERNET_SOUND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ZN_SND_HEAD    8
#define ZN_SND_SAMPLES 1024                         /* in one message, at most */
#define ZN_SND_MAX     (ZN_SND_HEAD + ZN_SND_SAMPLES / 2)

typedef struct { int pred, index; } zn_snd;         /* zero to start */

/* `n` samples (even, ZN_SND_SAMPLES at most) into out: the message's length */
size_t zn_snd_pack(zn_snd *s, const int16_t *in, size_t n, uint32_t rate, bool lost, uint8_t *out);

/* The page's half, for the checks: the samples, 0 for a message that is not
 * one */
size_t zn_snd_unpack(const uint8_t *msg, size_t len, int16_t *out, size_t cap, uint32_t *rate, bool *lost);

#endif

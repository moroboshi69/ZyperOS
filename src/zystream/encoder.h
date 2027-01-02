/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zystream/encoder.h: a picture in, an H.264 packet out, at once (libx264
 * with nothing held back), and the sound as Opus. Viewers at the same rate share one
 * encoder. It opens itself for the first picture and again for one of another
 * size: the capture goes to half size when a game loses frames. */
#ifndef ZYSTREAM_ENCODER_H
#define ZYSTREAM_ENCODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "source.h"

/* The picture as one H.264 access unit, its NALs each after its length in 4
 * bytes (rtp_h264's input), valid until the next call. `key` asks for a whole
 * new picture (a viewer came, or asked); one of a new size is one anyway.
 * False when it could not be made. `fps` is the rate the source runs at. */
bool enc_picture(const src_picture *p, int fps, bool key, const uint8_t **au, size_t *n);

/* A separate reference chain for viewers whose link has no room for the whole
 * rate (bits.h), at `kbps`. `half`: it gets every second picture alone. */
bool enc_slow_picture(const src_picture *p, int fps, bool half, int kbps, bool key, const uint8_t **au, size_t *n);
void enc_video_close(bool slow);

/* ENC_SOUND frames of sound, 16-bit stereo, as one Opus packet; its length, or 0 */
#define ENC_SOUND 960        /* 20 ms */
int  enc_sound(const int16_t *pcm, uint8_t *out, int cap);

void enc_close(void);
bool enc_is_open(void);

/* What it cost since it opened first, for a test; and since the last call,
 * how many pictures took longer to make than their share of a second */
typedef struct {
	int64_t pictures, bytes, keys, us, us_max, late;
	double  seconds;
} enc_stat;
void enc_stats(enc_stat *s);
int  enc_late_since(int *pictures);

/* The most bits a second for a size and a rate: a home Wi-Fi carries it, and
 * a scene cut does not become seconds of delay */
int  enc_kbps(int w, int h, int fps);

#endif

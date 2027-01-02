/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYSTREAM_PIXELS_H
#define ZYSTREAM_PIXELS_H

#include "channel.h"

/* An independent XRGB image, LZ4 block, on negotiated SCTP stream 0.
 * Each ordered message starts with five little-endian u32s: frame id,
 * total compressed bytes, offset, width | height << 16, and its time on the
 * clock of this viewer's H.264 (RTP's, 90000 a second): the page shows the
 * newest picture of both ways. Offset zero replaces any incomplete image. One
 * u32 id acknowledges a painted image. With no width and height it is the
 * start of an image alone, which measures the link and is acknowledged and
 * not shown (way.h).
 * Slow viewers hold at most one image, never a chain of old deltas. */
#define ZS_HEAD 20u

typedef struct zs_image zs_image;
typedef struct {
	zs_image *image;
	size_t sent, size;              /* what is sent of it, and what is to be */
	uint32_t waiting, stamp;
	int64_t started, ack_ms, took;  /* the mean, and the last one's */
	bool pending, whole;
} zs_pixels;

zs_image *pixels_pack(const uint8_t *xrgb, int w, int h);
void pixels_trim(void);
void pixels_release(zs_image *image);
void pixels_cancel(zs_pixels *p);
/* `most` bytes of it alone for a trial, 0 for all */
void pixels_start(zs_pixels *p, zs_image *image, size_t most, uint32_t stamp, int64_t now);
/* One has begun and is not acknowledged yet */
static inline bool pixels_busy(const zs_pixels *p) { return p->image || p->waiting; }
bool pixels_ack(zs_pixels *p, const uint8_t *msg, size_t n, int64_t now);
/* -1 failed, 0 blocked or done, 1 more to send. */
int pixels_send(zs_pixels *p, zs_channel *channel);
#endif

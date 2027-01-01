/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYSTREAM_PIXELS_H
#define ZYSTREAM_PIXELS_H

#include "channel.h"

/* An independent XRGB image, LZ4 block, on negotiated SCTP stream 0.
 * Each ordered message starts with four little-endian u32s: frame id,
 * total compressed bytes, offset, width | height << 16. Offset zero
 * replaces any incomplete image. One u32 id acknowledges a painted image.
 * Slow viewers hold at most one image, never a chain of old deltas. */
typedef struct zs_image zs_image;
typedef struct {
	zs_image *image;
	size_t sent;
	uint32_t waiting;
	int64_t started, ack_ms;
	bool pending;
} zs_pixels;

zs_image *pixels_pack(const uint8_t *xrgb, int w, int h);
void pixels_trim(void);
void pixels_release(zs_image *image);
void pixels_cancel(zs_pixels *p);
void pixels_start(zs_pixels *p, zs_image *image, int64_t now);
bool pixels_ack(zs_pixels *p, const uint8_t *msg, size_t n, int64_t now);
/* -1 failed, 0 blocked or done, 1 more to send. */
int pixels_send(zs_pixels *p, zs_channel *channel);
#endif

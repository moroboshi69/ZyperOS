/* SPDX-License-Identifier: GPL-3.0-only */
#include "pixels.h"
#include "../capshare.h"
#include "../../diatom/vendor/lz4/lz4.h"

#include <stdlib.h>

struct zs_image {
	int refs, cap;
	uint32_t id, size, shape;
	uint8_t data[];
};

/* Keep one allocation across captures. Concurrent viewers can retain
 * different frames. When the last reader releases one, reuse its room. */
static zs_image *spare;

void pixels_trim(void)
{
	free(spare);
	spare = NULL;
}

static void put(uint8_t *dst, uint32_t v)
{
	for (unsigned i = 0; i < 4; i++) dst[i] = (uint8_t)(v >> (i * 8));
}

zs_image *pixels_pack(const uint8_t *xrgb, int w, int h)
{
	static uint32_t serial;
	if (!xrgb || w <= 0 || h <= 0 || (unsigned)w > CAP_MAX_W || (unsigned)h > CAP_MAX_H) return NULL;
	const int n = w * h * 4, cap = LZ4_compressBound(n);
	if (spare && spare->cap < cap) pixels_trim();
	zs_image *image = spare ? spare : malloc(sizeof *image + (size_t)cap);
	if (!image) return NULL;
	if (!spare) image->cap = cap;
	spare = NULL;
	int len = LZ4_compress_default((const char *)xrgb, (char *)image->data, n, cap);
	if (!len) { free(image); return NULL; }
	if (!++serial) ++serial;
	image->refs = 1;
	image->id = serial;
	image->shape = (uint32_t)w | ((uint32_t)h << 16);
	image->size = (uint32_t)len;
	return image;
}

void pixels_release(zs_image *image)
{
	if (!image || --image->refs) return;
	if (!spare) spare = image;
	else free(image);
}

void pixels_cancel(zs_pixels *p)
{
	pixels_release(p->image);
	*p = (zs_pixels){0};
}

void pixels_start(zs_pixels *p, zs_image *image, size_t most, uint32_t stamp, int64_t now)
{
	image->refs++;
	p->image = image;
	p->sent = 0;
	p->whole = !most || most >= image->size;
	p->size = p->whole ? image->size : most;
	p->stamp = stamp;
	p->pending = false;
	p->started = now;
}

bool pixels_ack(zs_pixels *p, const uint8_t *msg, size_t n, int64_t now)
{
	if (n != 4) return false;
	uint32_t id = 0;
	for (unsigned i = 0; i < 4; i++) id |= (uint32_t)msg[i] << (i * 8);
	if (!id) return false;
	/* A privacy or visibility change can retire an image mid-flight. */
	if (id == p->waiting) {
		p->waiting = 0;
		p->took = now - p->started;
		p->ack_ms = p->ack_ms ? (3 * p->ack_ms + p->took + 2) / 4 : p->took;
	}
	return true;
}

int pixels_send(zs_pixels *p, zs_channel *channel)
{
	zs_image *image = p->image;
	uint8_t msg[ZS_CHUNK];
	if (!image) return 0;
	size_t n = p->size - p->sent;
	if (n > sizeof msg - ZS_HEAD) n = sizeof msg - ZS_HEAD;
	put(msg, image->id);
	put(msg + 4, (uint32_t)p->size);
	put(msg + 8, (uint32_t)p->sent);
	put(msg + 12, p->whole ? image->shape : 0);
	put(msg + 16, p->stamp);
	memcpy(msg + ZS_HEAD, image->data + p->sent, n);
	int rc = channel_send(channel, msg, n + ZS_HEAD);
	if (rc != 1) return rc;
	p->sent += n;
	if (p->sent < p->size) return 1;
	p->waiting = image->id;
	p->image = NULL;
	pixels_release(image);
	return 0;
}

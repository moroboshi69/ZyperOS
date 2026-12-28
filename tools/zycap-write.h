/* SPDX-License-Identifier: GPL-3.0-only */
/* The capture's shared memory (src/capshare.h) written as the capture will
 * write it, into a file: for tools/zycap-feed.c, which is a stand-in capture
 * for zystream on a computer, and for tools/zysource-check.c. One writer. */
#ifndef ZYCAP_WRITE_H
#define ZYCAP_WRITE_H

#include <fcntl.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include <sys/mman.h>

#include "../src/capshare.h"

typedef struct { uint8_t *base; int fd; } zcw;

static inline bool zcw_open(zcw *z, const char *path)
{
	cap_head *h;

	z->fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
	if (z->fd < 0 || ftruncate(z->fd, (off_t)CAP_SIZE)) return false;
	z->base = mmap(NULL, CAP_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, z->fd, 0);
	if (z->base == MAP_FAILED) return false;
	h = (cap_head *)z->base;
	h->magic = CAP_MAGIC;
	h->version = CAP_VERSION;
	h->rate = 48000;
	return true;
}

/* Where the next picture's pixels go, and then the picture as shown at `at` */
static inline uint8_t *zcw_pixels(zcw *z)
{
	const cap_head *h = (const cap_head *)z->base;

	return z->base + CAP_HEAD + (size_t)((h->latest + 1) % CAP_SLOTS) * CAP_SLOT_BYTES;
}

static inline void zcw_picture(zcw *z, uint32_t w, uint32_t hh, uint32_t fmt, uint32_t flags, int64_t at)
{
	cap_head *h = (cap_head *)z->base;
	const uint32_t s = (h->latest + 1) % CAP_SLOTS;
	cap_slot *sl = &h->slot[s];

	__atomic_store_n(&sl->seq, sl->seq + 1, __ATOMIC_RELEASE);
	sl->w = w; sl->h = hh; sl->fmt = fmt; sl->flags = flags;
	sl->aspect = (uint32_t)((uint64_t)w * 65536 / hh);
	sl->frame = h->frames + 1;
	sl->at = at;
	__atomic_store_n(&sl->seq, sl->seq + 1, __ATOMIC_RELEASE);
	h->frames++;
	__atomic_store_n(&h->latest, s, __ATOMIC_RELEASE);
}

/* n frames of sound, 16-bit stereo, at the ring's end */
static inline void zcw_sound(zcw *z, const int16_t *pcm, uint32_t n)
{
	cap_head *h = (cap_head *)z->base;
	int16_t *ring = (int16_t *)(void *)(z->base + CAP_SOUND_AT);

	for (uint32_t i = 0; i < n; i++) memcpy(ring + 2 * ((uint64_t)(h->sound_end + i) % CAP_RING), pcm + 2 * i, 4);
	__atomic_store_n(&h->sound_end, h->sound_end + n, __ATOMIC_RELEASE);
}

/* The pair: the sound's count `at` is now */
static inline void zcw_tick(zcw *z, int64_t at)
{
	cap_head *h = (cap_head *)z->base;
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	__atomic_store_n(&h->tick_seq, h->tick_seq + 1, __ATOMIC_RELEASE);
	h->tick_at = at;
	h->tick_ns = (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
	__atomic_store_n(&h->tick_seq, h->tick_seq + 1, __ATOMIC_RELEASE);
}

#endif

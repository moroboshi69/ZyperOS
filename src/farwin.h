/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_FARWIN_H
#define ZYPEROS_FARWIN_H

/* A video that is not on the card: the part of it that is here, in one file
 * of /tmp, which is memory. The launcher writes it (src/farvid.h: it has the
 * server's address, the key and the network's rules) and MP4's daemon reads
 * it (src/mp4d/far.h), which knows nothing of any server.
 *
 * The file is a head of one page, mapped by both, and FAR_SLOTS blocks read
 * and written with pread and pwrite: never mapped, so a window that is gone is
 * an error and not a signal. Each video has a file of its own; the launcher
 * takes its name away as it is done, and the memory goes with the last one
 * that has it open.
 *
 * A PLAY names it "<the card>/.far/<id>": no file of the card, and the id is
 * the head's, so that a PLAY that comes late opens nothing of the next one. */
#include <stdint.h>

#ifndef FAR_PATH
#define FAR_PATH    "/tmp/zyperos-far"
#endif
#define FAR_DIR     "/.far/"
#define FAR_MAGIC   0x4d503457u           /* "MP4W" */
#define FAR_VERSION 1u
#define FAR_BLOCK   (256 * 1024)
#define FAR_SLOTS   128                   /* 32 MB */
#define FAR_READERS 4
#define FAR_HEAD    4096
/* A launcher that has not been heard for this long is gone, and so is what a
 * reader waits for */
#define FAR_GONE_MS 5000

enum { FAR_OPEN, FAR_CLOSED, FAR_REFUSED };
enum { FAR_FREE, FAR_OPENING, FAR_READING };

/* One place that reads: the sound's and the picture's are two */
typedef struct {
	uint32_t live;               /* FAR_FREE ... */
	uint32_t pid;                /* whose, so that a daemon started again takes a dead one's */
	uint32_t waits;              /* it is at a block that is not here */
	uint32_t pad;
	uint64_t at;                 /* the next byte it reads */
} far_reader;

typedef struct {
	uint32_t magic, version;
	uint32_t id;
	uint32_t state;              /* FAR_OPEN ... */
	uint32_t beat;               /* the launcher's: another number several times a second */
	uint32_t uses;               /* counts up with each block read */
	uint64_t size;               /* the whole file's; 0 while it is not known */
	uint64_t tag[FAR_SLOTS];     /* the block in each slot, plus one; 0 for none, or while it is written */
	uint32_t used[FAR_SLOTS];    /* `uses` as it was last read */
	uint32_t keep[FAR_SLOTS];    /* read while the file was opened: a seek opens it again */
	far_reader reader[FAR_READERS];
} far_head;
_Static_assert(sizeof(far_head) <= FAR_HEAD, "the head is one page");

#define FAR_GET(p)    __atomic_load_n(&(p), __ATOMIC_ACQUIRE)
#define FAR_SET(p, v) __atomic_store_n(&(p), (v), __ATOMIC_RELEASE)

/* The slot block `b` is in, -1 for none */
static inline int far_slot(const far_head *h, uint64_t b)
{
	for (int i = 0; i < FAR_SLOTS; i++)
		if (FAR_GET(h->tag[i]) == b + 1) return i;
	return -1;
}

#endif

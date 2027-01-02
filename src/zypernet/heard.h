/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_HEARD_H
#define ZYPERNET_HEARD_H

#include <stdbool.h>
#include <stdint.h>

/* Whether the other handheld is there, asked of this one's kernel and never of
 * a game: two linked Game Boys say nothing to each other while both play alone,
 * while one has its menu open, or while it waits on the other one. The two
 * kernels ask each other once a second, whatever the games do. */

/* Nothing at all from the other kernel for this long is a lost link. A
 * hotspot's start and a state's save take less than that, and the kernel
 * answers through both. */
enum { HEARD_LOST_MS = 6000, HEARD_EACH_MS = 1000 };

typedef struct {
	uint32_t own, other;   /* the connection's addresses */
	uint32_t segs;         /* what came in on it, and when that last changed */
	int64_t at;
} heard;

/* `fd`, a connected TCP socket, asks from here on. False when it cannot. */
bool heard_begin(heard *h, int fd, int64_t now);
/* Once in HEARD_EACH_MS. False when nothing came for HEARD_LOST_MS, and at once
 * when this handheld's address is on no interface any more or the other one's
 * is not on its network: what goes out then goes to another network. */
bool heard_still(heard *h, int fd, int64_t now);

#endif

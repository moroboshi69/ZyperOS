/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYCAP_SIGN_H
#define ZYCAP_SIGN_H

/* No picture of a share goes out unless its sign is on the panel, and the
 * capture sees for itself whether it is: the sign stands on a plane of the
 * display's own, over the frame (src/recplane.h), and the planes are what the
 * capture looks at for each picture (panel.c). Nobody's word is taken for it,
 * so a program that draws no sign, one that crashed and a display that took
 * none all come out the same: not up.
 *
 * The whole decision is sign_up, with nothing of the kernel in it. */
#include "../recplane.h"

#include <stdbool.h>
#include <stdint.h>

/* A plane that shows something, as the kernel tells it */
typedef struct {
	uint32_t      crtc, fb;
	uint32_t      w, h, fmt;     /* its framebuffer's */
	recplane_mark mark;          /* what stands behind the framebuffer's last row; zeros where it was not read */
	bool          lives;         /* the program the mark names still runs */
} sign_plane;

#define SIGN_FMT 0x34325241u       /* AR24, what the cursor's window is given */

/* A share's sign is up, among the `n` planes of one look */
bool sign_up(const sign_plane *p, int n);

/* The kernel has a new plane up to a refresh before the panel shows it. So the
 * sign counts from the look after the one that found it, and once it has been
 * there for a refresh of the slowest panel, 50 a second. One look without it
 * begins anew. All zeros to begin with; `now` in nanoseconds. */
#define SIGN_SHOWN_NS 20000000ll
typedef struct { bool was; int64_t since; } sign_seen;
bool sign_look(sign_seen *s, bool up, int64_t now);

/* The plane list ties the sign to the panel buffer being sampled.
 * A deferred GPU look checks again at completion. An intervening
 * missing sign revokes earlier queued signatures, and an unsigned
 * submission never gains a signature. The separate screen and reader
 * epochs in zycap.c also revoke jobs across privacy changes. The CPU
 * readers confirm their signs after the copy too. */

#endif

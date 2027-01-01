/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PKUSB_H
#define ZYPEROS_PKUSB_H

/* A USB pad as the handheld's own joypad over a port (tools/portkeys.c): the
 * two hold one set of buttons. A button both hold goes down with the first
 * and up with the last, so a port never sees it let go while a thumb is still
 * on it, and a stick is whichever pad's is pushed.
 *
 * By the joypad's own codes, which a USB pad's buttons are turned into first.
 * Pure: tools/pkusb-check.c holds it. */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PKUSB_KEYS  0x300   /* KEY_CNT */
#define PKUSB_BITS  (8 * (int)sizeof(long))
#define PKUSB_LONGS ((PKUSB_KEYS + PKUSB_BITS - 1) / PKUSB_BITS)

typedef struct {
	unsigned long own[PKUSB_LONGS], usb[PKUSB_LONGS];
	bool pushed[2];             /* the USB pad's left and right stick */
} pkusb;

static inline bool pkusb_edge(unsigned long *mine, const unsigned long *other, int code, bool down)
{
	const int w = code / PKUSB_BITS;
	const unsigned long b = 1UL << (code % PKUSB_BITS);

	if (code < 0 || code >= PKUSB_KEYS) return true;
	if (down) mine[w] |= b;
	else mine[w] &= ~b;
	return !(other[w] & b);
}

/* An edge of `code` on the joypad, or on a USB pad: whether it is one of the
 * two together, and goes on */
static inline bool pkusb_own(pkusb *u, int code, bool down) { return pkusb_edge(u->own, u->usb, code, down); }
static inline bool pkusb_out(pkusb *u, int code, bool down) { return pkusb_edge(u->usb, u->own, code, down); }

/* The joypad's keys as the kernel has them (EVIOCGKEY, `n` longs), after
 * lost events; and into `down` those of the two together */
static inline void pkusb_resync(pkusb *u, unsigned long *down, int n)
{
	int i;

	memset(u->own, 0, sizeof u->own);
	for (i = 0; i < n && i < PKUSB_LONGS; i++) {
		u->own[i] = down[i];
		down[i] |= u->usb[i];
	}
}

/* A stick's position of -0x7fff..0x7fff on an axis of min..max */
static inline int pkusb_axis(int v, int min, int max)
{
	const long mid = ((long)min + max) / 2;

	return (int)(mid + (v < 0 ? (long)v * (mid - min) : (long)v * (max - mid)) / 0x7fff);
}

#endif

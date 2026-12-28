/* SPDX-License-Identifier: GPL-3.0-only */
/* A handheld on Share Games' Send To (src/share_screen.c, DESIGN.md 11.101),
 * and the cursor's row in its list. The list is built again at every pass:
 * the handhelds that answer on this network in the order they answered, then
 * the networks handhelds made of their own, a scan's, by signal. So a row can
 * come or go over the cursor's. Pure, no SDL: tools/sharetarget-check.c
 * holds it. */
#ifndef ZYPEROS_SHARE_TARGET_H
#define ZYPEROS_SHARE_TARGET_H

#include <stdbool.h>
#include <string.h>

#include "share.h"
#include "wifi.h"

typedef struct {
	char name[SHARE_NAME_MAX];
	char addr[16];                 /* on this network; "" for one on its own */
	char ssid[WIFI_SSID_MAX], bssid[20];
	bool own;
	bool cable;                    /* the other end of the USB-C cable */
} share_target;

/* Whether two rows are one handheld: by the way to it, never by its name,
 * which two can carry. On this network its address there; on a network of
 * its own that network's BSSID where both scans read one, else its name. */
static inline bool share_target_same(const share_target *a, const share_target *b)
{
	if (a->own != b->own) return false;
	if (!a->own) return !strcmp(a->addr, b->addr);
	if (a->bssid[0] && b->bssid[0]) return !strcmp(a->bssid, b->bssid);
	return !strcmp(a->ssid, b->ssid);
}

/* The cursor's row in the list just built. `held` is the handheld the
 * cursor was on as the list was last drawn, NULL for none: the cursor goes
 * with its row when one came, went or was sorted over it. `sel` where its
 * handheld is gone or none was drawn, the last row where the list is
 * shorter. */
static inline int share_target_sel(const share_target *t, int n, int sel, const share_target *held)
{
	int i;

	for (i = 0; held && i < n; i++)
		if (share_target_same(&t[i], held)) return i;
	return sel >= n ? (n ? n - 1 : 0) : sel;
}

/* Whether Send To has looked long with nobody found: `alone` is when it
 * began, or last had one on its list. A handheld on its home answers in a
 * second, so one that has not in ten may have no Share Games at all. */
#define SHARE_LOOK_LATE_MS 10000u
static inline bool share_look_late(unsigned alone, unsigned now)
{
	return now - alone >= SHARE_LOOK_LATE_MS;
}

#endif

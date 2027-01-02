/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_NEAR_H
#define ZYPERNET_NEAR_H

/* The handhelds that a guest can join: each makes a Wi-Fi network of its own
 * for the match, and a scan hears them. No SDL and no system call here. */

#include "session.h"

/* A handheld's own network for a guest: "ZyperOS-", the game's system by its
 * tag, "-" and the handheld's name ("ZyperOS-GBC-Pixel 2 7F2A"), so the list
 * has the two before anybody joins. WPA2 takes 32 bytes: every tag and name
 * fits.
 *
 * It has no code to type, so its password is the same on every ZyperOS
 * handheld and keeps nobody out who wants in, as with a Wi-Fi network that
 * the two share. What goes over it is in TLS, the host has one seat and sees
 * who took it, and nothing else of the launcher's is served there
 * (zn_own_radio, device.h). */
#define ZN_OWN_PREFIX "ZyperOS-"
#define ZN_OWN_PASS   "zyperos-players"
typedef struct {
	char ssid[33];
	char bssid[18];   /* its radio's address, "" when the scan gave none: two
	                   * handhelds under one name are two rows */
} zn_own;
/* False for a name that is empty, too long or not plain ASCII */
bool zn_own_name(const mp_profile *system, const char *name, zn_own *out);
/* Its system and its handheld's name; NULL for a network that is none */
const mp_profile *zn_own_read(const char *ssid, char *name, size_t n);

#define ZN_NEAR_MAX  8
#define ZN_HEARD_MAX 24       /* networks in one scan (wifi.h's WIFI_MAX_NETS) */
typedef struct {
	char name[24];              /* the other one's word: for the screen alone */
	const mp_profile *profile;
	zn_own own;
} zn_host;
typedef struct {
	zn_host host[ZN_NEAR_MAX];
	unsigned count, selected;
} zn_near;

/* The list follows a scan's networks. One that is still there keeps its row
 * and a new one comes last, so a scan never moves another handheld under the
 * cursor; the cursor goes with its handheld. Past ZN_NEAR_MAX the new ones
 * wait for a row: `heard` has up to ZN_HEARD_MAX, so that more networks than
 * rows take none away that is still there. */
void zn_near_heard(zn_near *n, const zn_own *heard, int count);
bool zn_near_same(const zn_host *a, const zn_host *b);

#endif

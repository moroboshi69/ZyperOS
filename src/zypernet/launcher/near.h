/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_NEAR_H
#define ZYPERNET_NEAR_H

/* The handhelds that a guest can join, in one list: those that wait on the
 * Wi-Fi network it has joined (the program's search, session.h's rooms) and
 * those with a network of their own, which a Wi-Fi scan hears. No SDL and no
 * system call here. */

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

#define ZN_NEAR_MAX 8
typedef struct {
	char name[24], title[64];   /* the other one's words: for the screen alone.
	                             * No title on a network of its own */
	const mp_profile *profile;
	uint8_t id;                 /* the program's number for it, 0 on a network of its own */
	zn_own own;
} zn_host;
typedef struct {
	zn_host host[ZN_NEAR_MAX];
	unsigned count, selected;
} zn_near;

/* The list follows the program's search, or a scan's networks. One that is
 * still there keeps its row and a new one comes last, so a search never moves
 * another handheld under the cursor; the cursor goes with its handheld. */
void zn_near_rooms(zn_near *n, const mp_session *s);
void zn_near_heard(zn_near *n, const zn_own *heard, int count);
bool zn_near_same(const zn_host *a, const zn_host *b);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_OWNNET_H
#define ZYPEROS_OWNNET_H

/* Another handheld's own network, looked for and joined for a while: the
 * Link Cable's Join (src/link_screen.c) and Share Games' Send To
 * (src/share_screen.c). Over src/wifi.h's scan and its temporary join, with
 * the two things both screens need round them: the radio as it was before
 * the first scan, put back when the join ends, and the supplicant asked for
 * the join's state at most twice a second. One at a time in the launcher:
 * the Link Cable's is in a game, Share Games' on the home. */

#include <stdbool.h>

/* A scan again this long after the last one's results (link.c's RESCAN_MS),
 * and a join given up after this long: a wrong code and a host out of reach
 * look the same to the supplicant (link.c's JOIN_MS) */
#define OWNNET_RESCAN_MS 3000u
#define OWNNET_JOIN_MS   30000u
#define OWNNET_SCAN_REFUSED (-2)   /* link.h's LINK_SCAN_REFUSED */

/* The code of a handheld's own network: four digits from the kernel's random,
 * 0000 to 9999 each as likely, into `out` (5 bytes at least). False when there
 * was no randomness. */
bool ownnet_code(char *out, unsigned n);

/* A scan begun: the supplicant up first if it was down (wifi_up, which can
 * block while the radio comes on), remembered so the end puts it back. With a
 * hotspot's end or a press on the switch at work it begins after that, in its
 * poll, which says OWNNET_SCAN_REFUSED when it would not */
bool ownnet_scan_start(void);
int  ownnet_scan_poll(void);     /* as wifi_scan_poll */
/* The join's state (wifi_join_temp_poll: 1 joined, with this end's address;
 * 0 not yet; -1 no join asked), the supplicant asked at most twice a second:
 * each ask is a fork of wpa_cli out of the launcher */
int  ownnet_join_poll(char *addr, unsigned n);
/* The join over (wifi_join_temp_end: the saved networks back), and the
 * radio down again if the first scan found it down */
void ownnet_join_end(void);
/* At the launcher's start, the same for one that died between the two (a
 * crash): it left word of how it found Wi-Fi, in memory as the supplicant's
 * own state is, so a power-off takes both */
void ownnet_left(void);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
/* The hotspot's end, off the launcher's loop.
 *
 * Closing File Transfer's hotspot, Player 2's or the Link Cable's stood the
 * launcher still: hostapd's moment to put the radio back, the chip's driver
 * out, and the Wi-Fi the player had up again, whose waits have no end of
 * their own. Now this same program is started again beside the launcher
 * (HOTEND_ARG, as BTJOB_ARG) with those waits in it, and the launcher draws
 * on. It outlives the launcher, so a port or a restart right after a close
 * still gets its Wi-Fi back.
 *
 * It is one of Wi-Fi's own turns (src/wifinow.h, wifi_turn_job): "turning on"
 * from the close to the supplicant's answer, a press meanwhile kept for after
 * it, and the next hotspot waits for it too. */
#ifndef ZYPEROS_HOTEND_H
#define ZYPEROS_HOTEND_H

#include <stdbool.h>

#define HOTEND_ARG "--hotspot-end"

typedef struct {
	const char *script;   /* /etc/init.d/wpa_supplicant */
	const char *iface;    /* whose address goes; "" for none */
	/* Processes of the launcher's, 0 for none. The first three are waited
	 * for: the supplicant's stop, a radio still coming on, and a turn that
	 * was under way. The two servers are ended. */
	long        first[3];
	long        udhcpd, hostapd;
	bool        off;      /* the radio off, by the script's stop */
	bool        wifi;     /* then Wi-Fi on, by its start */
} hotend;

/* All of it, waited for: in the job, and in the launcher when no job could be
 * started. `was`: the launcher's own process name, NULL when this is it */
void hotend_run(const hotend *h, const char *was);

/* Started beside the launcher. False when it could not be. */
bool hotend_start(const hotend *h);

/* HOTEND_ARG's main */
int hotend_main(int argc, char *argv[]);

/* `addr` on `iface` and the interface up, or "0.0.0.0" and down: ioctls, so
 * nothing to fork */
void hotend_addr(const char *iface, const char *addr, bool up);

/* For the check: the program to start for the job */
void hotend_program(const char *program);

#endif

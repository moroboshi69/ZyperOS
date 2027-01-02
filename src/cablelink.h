/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_CABLELINK_H
#define ZYPEROS_CABLELINK_H

/* One USB-C cable between two handhelds, as each end's port makes it a
 * network: the Link Cable's Host and Join on the cable (src/zypernet/launcher/link.h, where
 * the cable's two ends are told whole; src/link_screen.c) and Share Games'
 * cable (src/sharecable.h, src/share_screen.c). The end that gives power is
 * the USB host: usbrole makes its port one for the plug on it, and it meets
 * the other's network gadget as it meets a phone's, with the one address
 * the other's udhcpd gives. The end that is fed binds that gadget, as USB
 * File Transfer does, at its own address (src/cableid.h). Each end's start,
 * its look and its end are here, over the platform's hooks, so both features
 * do the same on the port; which end does what, and when, is the feature's.
 * One at a time in the launcher: the Link Cable's is in a game, Share
 * Games' on the home.
 *
 * `who` begins each line these say in the log: "link" for the Link Cable,
 * "share" for Share Games. */

#include <stdbool.h>

#include "usbpeer.h"

/* The port as the cable's ends read it: usbrole's state (`known` when it
 * was read whole) and what the PHY says is on the port. Two small files:
 * the caller looks five times a second at most. */
typedef struct {
	bool      known;
	usb_power power;
	usb_peer  peer;
} cable_look;
void cablelink_look(cable_look *out);

/* The fed end: its network gadget bound, as USB File Transfer binds it, and
 * this plug never told of (Computer Connected) after: the handheld that
 * powers it looks like a computer. True when the gadget is bound, or will
 * be once the work asked for is done (plat_usb_link). */
bool cablelink_host_up(void);
/* ...and let go, unless Developer Mode or a Developer (SSH) answer keeps it
 * (usblink_after_transfer) */
void cablelink_host_down(void);
/* The fed end's own address (plat_cable_id) is on an interface now: it comes
 * on the gadget a moment after the bind is asked for. True with it in `own`
 * and the other end's, its udhcpd's one lease, in `other`. */
bool cablelink_host_addr(char *own, unsigned on, char *other, unsigned pn);

/* The giving end: the port the host for the plug on it, through usbrole and
 * every one of its safety rules (rule.h): it never gives power while power
 * comes in, so two ends that both ask cannot both. A port that is a host
 * already is taken as it is. Then this one's own cable address off
 * (plat_cable_join). False, with nothing done, when the port may not be the
 * host: no usbrole state, power comes in, or nothing wants it. */
bool cablelink_join_start(const char *who);
/* The other one's network gadget, met as a phone's is (cdc_ncm,
 * plat_phone_link), the address its udhcpd gives in `addr`, and the other
 * handheld's, the other end of that lease's /30 (cableid.h), in `host`:
 * 1 with both, 0 not yet. Asked twice a second at most (0 between). -1 once
 * the port gives no power any more (the cable out); it waits without a
 * limit otherwise. Each step said once in the log. `stand_in`, when not
 * NULL, is asked in the port's place at the same pace (the Link Cable's desk
 * mode, whose cable is a computer's network). */
typedef int (*cablelink_stand_in)(char *addr, unsigned n, char *host, unsigned hn);
int  cablelink_join_poll(const char *who, char *addr, unsigned n, char *host, unsigned hn,
                         cablelink_stand_in stand_in);
/* This one's own cable address back (plat_cable_join). The port stays the
 * host until the cable comes out: usbrole alone writes the role, and ends it
 * with the plug. */
void cablelink_join_end(void);

/* While the two are on the cable, the cable out, looked at five times a
 * second at most. The fed end's (`host`): power no longer comes in (vbus
 * 0), so the gadget has nobody on it. The giving end's: the port no longer
 * gives power (a Pixel 2's usbrole ends the host with the plug), or the
 * other's network went (cdc_ncm's interface gone: an R36S's port is a host
 * from its start and stays one with nothing on it). */
bool cablelink_out(const char *who, bool host);

#endif

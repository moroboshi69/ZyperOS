/* SPDX-License-Identifier: GPL-3.0-only */
/* Share Games' USB-C cable on the handheld's own port: what
 * src/sharecable.h's machine is done with, over src/cablelink.h, the cable's
 * two ends as the Link Cable has them. Each change of the port, and each
 * thing done on it, is said once in the log, for a test on two handhelds. */
#include "sharecable.h"

#include <stdio.h>
#ifdef ZYPEROS_DESK
#include <stdlib.h>
#endif
#include <string.h>

#include "cablelink.h"
#include "zypernet/launcher/link.h"       /* link_cable_side: which end of the cable a port is */
#include "platform.h"

static const char *peer_word(usb_peer peer)
{
	return peer == USB_PEER_COMPUTER ? "computer" : peer == USB_PEER_CHARGER ? "charger" : "nothing";
}

/* Where this handheld has the cable's ends (the profile's link_cable) and
 * usbrole's state can be read; elsewhere nothing of the cable runs */
static void cop_port(sharecable_port *out)
{
	static char said[200];
	char line[200];
	cable_look l;

	memset(out, 0, sizeof *out);
	if (!plat_link_cable()) return;
	cablelink_look(&l);
	if (!l.known) {
		snprintf(line, sizeof line, "no usbrole state, the PHY's %s: no cable here", peer_word(l.peer));
	} else {
		const usb_power *p = &l.power;
		link_side side = link_cable_side(p->plug && p->ask, p->host, l.peer == USB_PEER_COMPUTER);

		out->can = true;
		out->plug = p->plug;
		if (side == LINK_SIDE_GIVES) {
			out->end = SHARECABLE_END_GIVES;
			out->asks = !p->host;
			out->handheld = plat_usb_handheld();
		} else if (side == LINK_SIDE_TAKES) {
			out->end = SHARECABLE_END_FED;
			out->handheld = p->fed != USBPOWER_FED_COMPUTER;
		}
		snprintf(line, sizeof line, "%s (plug %u ask=%d host=%d pin=%d vbus=%d fed=%d, the PHY's %s, %s)",
		         side == LINK_SIDE_GIVES ? "this port gives the power"
		         : side == LINK_SIDE_TAKES ? "this port is fed with data"
		         : "nothing on the port (an end that waits for power looks so)",
		         p->plug, p->ask, p->host, p->pin, p->vbus, p->fed, peer_word(l.peer),
		         side == LINK_SIDE_GIVES ? (out->handheld ? "a ZyperOS handheld on its bus" : "no ZyperOS handheld on its bus")
		         : side == LINK_SIDE_TAKES ? (out->handheld ? "no computer said" : "a computer feeds it")
		         : "nothing to meet");
	}
	if (strcmp(line, said)) {
		snprintf(said, sizeof said, "%s", line);
		fprintf(stderr, "share: the cable: %s\n", line);
	}
}

static bool cop_join_start(void) { return cablelink_join_start("share"); }

static int cop_join_poll(char *self, unsigned sn, char *other, unsigned on)
{
	return cablelink_join_poll("share", self, sn, other, on, NULL);
}

static void cop_join_end(void)
{
	cablelink_join_end();
	fprintf(stderr, "share: the cable: its network left; the port stays the host until the cable comes out\n");
}

static bool cop_host_up(void)
{
	bool ok = cablelink_host_up();

	fprintf(stderr, "share: the cable: this one's network gadget %s\n", ok ? "asked for" : "could not be bound");
	return ok;
}

static void cop_host_down(void)
{
	cablelink_host_down();
	fprintf(stderr, "share: the cable: this one's network gadget let go\n");
}

static bool cop_out(bool fed) { return cablelink_out("share", fed); }
static unsigned cop_now(void) { return plat_now_ms(); }

const sharecable_ops sharecable_port_ops = {
	cop_port, cop_join_start, cop_join_poll, cop_join_end,
	cop_host_up, cablelink_host_addr, cop_host_down, cop_out, cop_now,
};

bool sharecable_port_can(void)
{
	static unsigned at;
	static bool can;
	unsigned now = plat_now_ms();
	cable_look l;

#ifdef ZYPEROS_DESK
	if (getenv("ZYPEROS_DESK_CABLE")) return true;     /* src/zypernet/launcher/device.c */
#endif
	if (!plat_link_cable()) return false;
	if (at && now - at < 1000u) return can;
	at = now ? now : 1;
	cablelink_look(&l);
	can = l.known;
	return can;
}

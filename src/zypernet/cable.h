/* SPDX-License-Identifier: GPL-3.0-only */
/* The Game Boy's Link Cable between two handhelds: two games, each with its
 * own save, and one connection that is the cable. No game and no save is sent,
 * and nothing is kept in step: the two games talk over the cable as two Game
 * Boys do, so they can be two editions, or a Game Boy game and a Game Boy
 * Color game.
 *
 * This makes the connection and gives it away. One handheld hosts and the
 * other one joins it, each says in one message who it is, and the launcher
 * gets the connection itself over the socket that it started this with. The
 * launcher gives it to the game's core (retro_zyperos_link_use,
 * mk/patches/gambatte-link.patch), so a byte goes from core to core and through
 * no other program. Then this ends. A link is made again by a new run.
 *
 * There is no TLS here, on purpose. It would prove nothing: the two players
 * compare no number for a Link Cable, as they do for a match (peer.h), so a
 * device between the two could make both sides' TLS itself. Who the other one
 * is, is proven by the way, as for a browser without a door (door.h): on the
 * host's own Wi-Fi network by its password, which has the code that the host
 * shows, and on the USB cable by the cable. So this runs on these two alone.
 * Any address but the handhelds' own (10.42.0.0/16, src/captive.h and
 * src/cableid.h) is refused, and so is anyone outside the network that the
 * address is on, as it is when they come and not as it was at the start
 * (cableid_near). The launcher asks the same while it is linked
 * (launcher/linkway.h). */
#ifndef ZYPERNET_CABLE_H
#define ZYPERNET_CABLE_H

#include <netinet/in.h>
#include <stdbool.h>

enum { CABLE_NAME = 24, CABLE_GAME = 96 };

typedef struct {
	bool host;
	struct in_addr own, other;   /* other: the host, for the one that joins */
	unsigned port;
	const char *name, *game;           /* this handheld's, and the title it plays */
} cable_end;

/* The addresses this may run on, and 127.0.0.0/8 for the checks */
bool cable_own(struct in_addr a);

/* Until the other one is there. NULL once "LINKED name<tab>game" and the
 * connection went to the launcher, which has closed its end, or the word of
 * ERROR: "version" when the other one speaks another version of this,
 * "network" when the address is no longer this handheld's, or "connection" when
 * the launcher has gone. The host waits without a limit, and the one that joins
 * asks again every half second: its host may still be on the way to Host. The
 * launcher ends either. */
const char *cable_meet(const cable_end *e);

#endif

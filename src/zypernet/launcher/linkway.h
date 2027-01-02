/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_LINKWAY_H
#define ZYPERNET_LINKWAY_H

/* The Link Cable's connection, as the launcher has it: link.h's meet,
 * meet_poll, heard and cut. ZyperNet's program makes it (../cable.h) and gives
 * it here, the game gets a copy, and the launcher keeps this one for two
 * things that the core cannot do while it waits in its read: see that the other
 * handheld went, and end the connection for both. Nothing is read from it and
 * nothing written. One at a time. */

#include "link.h"

/* The program and the port of every one after this (NULL: ZyperNet's own) */
void     linkway_use(const char *exe, const char *port);
bool     linkway_meet(const char *own, const char *host, const char *name, const char *game);
link_met linkway_poll(char *name, unsigned namen, char *game, unsigned gamen);
/* The connection, for the game's copy, or -1 */
int      linkway_fd(void);
/* LINK_BROKEN too once the address of this handheld is on no interface, or
 * the other one's is no longer on its network: what goes out then goes to
 * another network, and no Link Cable is on one (../cable.h) */
int      linkway_heard(void);
void     linkway_cut(void);

#endif

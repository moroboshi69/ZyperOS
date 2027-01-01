/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PLAYER2_H
#define ZYPEROS_PLAYER2_H

/* Player 2 on the device: p2_ops, what src/p2.h is done with here, the way a
 * browser comes in, what the in-game menu's Multiplayer row says, and the
 * suggestion over a game that two can play. Its pages are Multiplayer's
 * (src/multiplayer_screen.c). The code is src/player2.c. */
#include <stdbool.h>

#include "p2.h"

/* Once, as the launcher starts */
void p2_setup(void);

/* ---- the way a browser comes in ------------------------------------------
 *
 * Each page of the ways calls player2_way_look from the page before it on, so
 * the network's name has come by the time the ways open. */
void player2_way_look(void);
/* The way to open on: a computer that is on the cable, else the way last
 * started on the network the handheld has joined, else the hotspot, else the
 * cable where the port can be held for one. P2_NO_LINK with none. */
p2_link player2_way(void);
/* The way that starts now, first in the memory of this network (p2.way) */
void player2_way_keep(p2_link way);
/* The network's name, "" for none, hidden while somebody watches */
const char *player2_way_net(void);
/* The hotspot took the network away and has ended: the Wi-Fi is on its way
 * back to it, with no address yet */
bool player2_wifi_returns(void);

/* --player2 KIND: what the row says in a shot. False for an unknown one. */
bool player2_shot_parse(const char *kind);
extern bool g_shot_p2;

#endif

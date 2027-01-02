/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_DEVICE_H
#define ZYPERNET_DEVICE_H

/* ZyperNet on the device: what ways.h, seats.h and browser.h are done with
 * here, the way a browser comes in, and what the in-game menu's Multiplayer row
 * says. The pages are src/multiplayer_screen.c's. */
#include <stdbool.h>

#include "browser.h"

/* Once, as the launcher starts */
void zn_setup(void);

/* ---- the way a browser comes in ------------------------------------------
 *
 * Each page of the ways calls zn_way_look from the page before it on, so
 * the network's name has come by the time the ways open. */
void zn_way_look(void);
/* The way to open on: a computer that is on the cable, else the way last
 * started on the network the handheld has joined, else the hotspot, else the
 * cable where the port can be held for one. ZN_WAY_NONE with none. */
zn_way zn_way_first(void);
/* The way that starts now, first in the memory of this network */
void zn_way_keep(zn_way way);
/* The network's name, "" for none, hidden while somebody watches */
const char *zn_way_net(void);
/* The hotspot took the network away and has ended: the Wi-Fi is on its way
 * back to it, with no address yet */
bool zn_wifi_returns(void);
/* The handheld's ready name on the way, NULL for none */
const char *zn_path_name(const zn_path *p);

/* ---- two handhelds on a network of their own (near.h) ---------------------- */

/* The radio can be taken for one, or to look for one: NULL, or why not */
const char *zn_own_problem(void);

/* --seat KIND: what the row says in a shot. False for an unknown one. */
bool zn_shot_parse(const char *kind);
extern bool g_shot_seat;

#endif

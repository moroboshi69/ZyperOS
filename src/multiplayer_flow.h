/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MULTIPLAYER_FLOW_H
#define ZYPEROS_MULTIPLAYER_FLOW_H

#include "zypernet/launcher/session.h"

/* The Internet Room, two handhelds through a relay that the players have: its
 * row is not on the list, its pages, its program and their tests stay. */
enum { MP_INTERNET_ROOM = 0 };

/* A DS browser's SEND follows authentication and the request for a game, and
 * the game that runs here closes for it: asked there. Another handheld is
 * picked on a page that says so, and nothing is asked after it.
 * Never take a press on the preceding page, even in the same frame. */
typedef struct { bool needed, drawn; } mp_consent;

static inline bool mp_ask_restart(mp_consent *c, mp_stage stage, bool visible, bool pressed)
{
	if (!c->needed || stage != MP_SEND) return false;
	if (c->drawn && visible && pressed) c->needed = false;
	c->drawn = true;
	return true;
}

#endif

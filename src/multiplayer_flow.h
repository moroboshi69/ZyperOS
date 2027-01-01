/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MULTIPLAYER_FLOW_H
#define ZYPEROS_MULTIPLAYER_FLOW_H

#include "zypernet/launcher/session.h"

/* The broker reports PAIR only once a peer has answered. For a DS
 * browser, SEND follows authentication and the request for a game.
 * Never take a press on the preceding page, even in the same frame. */
typedef struct { bool needed, drawn; } mp_consent;

static inline bool mp_ask_restart(mp_consent *c, mp_stage stage, bool phone, bool visible, bool pressed)
{
	if (!c->needed || stage != (phone ? MP_SEND : MP_PAIR)) return false;
	if (c->drawn && visible && pressed) c->needed = false;
	c->drawn = true;
	return true;
}

#endif

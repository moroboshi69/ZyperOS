/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MULTIPLAYER_LOCAL_H
#define ZYPEROS_MULTIPLAYER_LOCAL_H

#include "app.h"
#include "zypernet/launcher/ways.h"

typedef enum mp_local_mode { MP_PHONE, MP_USB, MP_TURNS, MP_WIRELESS } mp_local_mode;

/* A fresh match on this handheld. True once the game went into play.
 * No existing save, state or persistent game option is selected here. */
bool multiplayer_local(app *a, const system_cfg *s, const game_entry *g, mp_local_mode mode, zn_path *ready);

/* The same with the other handheld of a session that is ready (MP_READY):
 * the DS's over its own radio, every other one the same game on both. One
 * menu, one way out. It says by itself what went wrong. `way` is the session's,
 * which is moved along until the match is over. */
bool multiplayer_wireless(app *a, const mp_session *session, zn_path *way);

/* From the game tick while the resident owns the screen. */
void multiplayer_local_tick(void);

#ifdef ZYPEROS_DESK
void multiplayer_local_shot(app *a, bool ds, bool held);
#endif

#endif

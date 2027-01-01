/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MULTIPLAYER_LOCAL_H
#define ZYPEROS_MULTIPLAYER_LOCAL_H

#include "app.h"
#include "multiplayer.h"

typedef enum mp_local_mode { MP_PHONE, MP_USB, MP_TURNS, MP_WIRELESS } mp_local_mode;

/* A fresh match on this handheld. True once the game went into play.
 * No existing save, state or persistent game option is selected here. */
bool multiplayer_local(app *a, const system_cfg *s, const game_entry *g, mp_local_mode mode);

bool multiplayer_wireless(app *a, const mp_session *session);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MULTIPLAYER_SCREEN_H
#define ZYPEROS_MULTIPLAYER_SCREEN_H

#include "app.h"
#include "multiplayer.h"

/* A game's details can host or join. Connections can join without a
 * local game. Return true after a launch, so the parent menu exits. */
bool multiplayer_page(app *a, const system_cfg *system, const game_entry *game);
typedef enum { MP_BACK, MP_HANDHELDS, MP_WEB, MP_PAD, MP_PASS, MP_LINK, MP_QUIT } mp_action;
struct gm_ctx;
mp_action multiplayer_ingame(app *a, struct gm_ctx *menu, const system_cfg *system,
                              const game_entry *game, bool link);
void multiplayer_after_game(app *a, bool clean_stop);
void multiplayer_quick_clear(void);
extern const char *multiplayer_preview;
void multiplayer_shot(app *a, const char *kind);

#endif

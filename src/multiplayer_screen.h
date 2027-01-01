/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MULTIPLAYER_SCREEN_H
#define ZYPEROS_MULTIPLAYER_SCREEN_H

#include "app.h"
#include "zypernet/launcher/session.h"
#include "panel.h"
#include "zypernet/launcher/ways.h"

/* A game's details can host or join. Connections can join without a
 * local game. Return true after a launch, so the parent menu exits. */
bool multiplayer_page(app *a, const system_cfg *system, const game_entry *game);
typedef enum { MP_BACK, MP_HANDHELDS, MP_WEB, MP_PAD, MP_PASS, MP_LINK, MP_QUIT } mp_action;
/* Over the paused game `bg`, its menu `style` and `ctx` behind a message.
 * MP_QUIT: the game ends, for the match that was agreed to or by X. MP_LINK:
 * the Link Cable's own page. MP_BACK: back to the menu, which closes when a
 * second player has joined the game that runs (g_menu_closing). */
mp_action multiplayer_ingame(app *a, SDL_Texture *bg, const menu_style *style, void *ctx, const system_cfg *system,
                             const game_entry *game, bool link);
/* A fresh match on this handheld waits, paused, for its browser on the way
 * that `ready` holds, which goes to the session. True when it plays. */
bool multiplayer_stream(app *a, const system_cfg *system, const game_entry *game, const char *core, zn_path *ready);
/* A match with the other handheld waits for this game's end, its page
 * ("Starting") on the panel: the shelf is not drawn between the two */
bool multiplayer_next(void);
void multiplayer_after_game(app *a, bool clean_stop);
void multiplayer_quick_clear(void);
extern const char *multiplayer_preview;
void multiplayer_shot(app *a, const char *kind);

#endif

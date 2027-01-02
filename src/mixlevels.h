/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MIXLEVELS_H
#define ZYPEROS_MIXLEVELS_H

#include <stdint.h>

/* Game Volume: how loud a game is while MP4 plays over it, in as many steps
 * as Volume's row has. 0 is only the music, the default; the top is the game
 * as loud as it is alone, bit for bit. With no music it means nothing: the
 * game is always whole then. */
#define MIX_LEVELS 20
#define MIX_GAME_DEFAULT 0

/* What the mix is told of it. Past the top the game has a boost of its own
 * (src/boost.h), `boost` dB over the one Volume gives the game and the song
 * alike; the two together are no more than `most` dB, this handheld's whole
 * boost. Four bytes, as the level alone was: a port's plugin, which is in the
 * system and not on the card, has this request's layout too (zymix.c). */
typedef struct {
	uint8_t level;   /* 0 to MIX_LEVELS */
	uint8_t boost, most;
	uint8_t none;    /* 0 */
} mix_gamevol;

#endif

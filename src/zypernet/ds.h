/* SPDX-License-Identifier: GPL-3.0-only */
/* A Nintendo DS in the guest's browser, which meets the handheld's by radio.
 *
 * The browser runs its own DS. It gets the cartridge once, after the host's
 * YES, checks its sum, and after GO both directions carry DS radio datagrams
 * that radio.h found valid, never video. The guest names no file, and no word
 * of its reaches the launcher.
 *
 * One guest. Before the host's YES it can leave, and the next one is waited
 * for. From the YES on the page is shut, and the guest's end is the end.
 *
 * To the launcher, a line each: "JOINED", "SEND bytes", "LEFT", "LOBBY NDS",
 * "READY NDS". From it: "YES" to SEND and to LOBBY, or "NO", which ends the
 * session, and "AGAIN" to LEFT. What it says between LEFT and AGAIN was for
 * the guest that left. */
#ifndef ZYPERNET_DS_H
#define ZYPERNET_DS_H

#include <stddef.h>
#include <stdint.h>

#include "web.h"

typedef struct {
	const char *title;
	int cart;                       /* the cartridge's file, open */
	size_t size;
	const uint8_t *sha;             /* its SHA-256 */
	int (*listen_local)(int type);  /* the socket that the handheld's DS comes to */
} ds_game;

/* NULL for a game played to its end, or why not */
const char *ds_serve(web_page page, const ds_game *game);

#endif

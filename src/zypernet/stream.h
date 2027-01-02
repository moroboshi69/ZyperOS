/* SPDX-License-Identifier: GPL-3.0-only */
/* A browser is the second player of the game that runs here: the game's
 * picture and sound go to it, and its buttons come back.
 *
 * Diatom shares the game (gameshare.h), and the share says what the system
 * gives a guest: its buttons and how many play at once. Each guest has a port
 * of its own, told to it with its player's number: the first is player 2, a
 * newcomer takes the lowest free port, and one that comes when every port is
 * in use is told so. Each has its own pad and its own chain of pictures.
 *
 * It is a process of its own, so the network is on neither the game's thread
 * nor the launcher's frame loop, and below both (nice). The video worker reads
 * and compresses one picture at a time (video.h), and the socket loop never
 * waits for it. A guest's buttons wake poll() straight away. While a page
 * loads or a picture or sound is wanted, there is a look every 2 ms. With no
 * guest, or only pads, it waits for input or for the next deadline.
 *
 * It ends with the game: Diatom clears the share's magic and removes the file
 * when the guest is turned off or the game ends, so either one is the game
 * ending, and the guests are told "ended". SIGTERM, or the launcher gone,
 * with the share still there, is the second player turned off while the game
 * goes on, and they are told "stopped": the page keeps trying, and comes back
 * when it is turned on again. */
#ifndef ZYPERNET_STREAM_H
#define ZYPERNET_STREAM_H

#include "web.h"

/* The guests of the game shared at `share`, until it ends. NULL then, or why
 * it could not go on. With `session`, the share of that session alone: another
 * one is left where it is, and waited past. */
const char *stream_serve(web_page page, const char *share, const char *session);

#endif

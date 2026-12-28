/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PLACE_H
#define ZYPEROS_PLACE_H

/* Where you were: the shelf and the game left, kept across the restart
 * after every game, and the game playing when the power went, for the next
 * start to go back into. Each is described in src/place.c. */
#include "app.h"

#include <stdbool.h>
#include <stddef.h>

void remember_place(app *a);
void restore_place(app *a);
/* The start's place again once the second card's games are on the shelves
 * (src/card2_shelf.c), when its shelf was not on the home at the start (a
 * system the second card alone has games for) and the player is still on
 * the home where the start put them. True when the cursor moved there. */
bool place_restore_pending(app *a);
/* The game being played, written as it starts and cleared as it ends */
void playing_set(app *a);
void playing_clear(void);
/* ...after the home's first frame, for a start: the card's answer to the
 * removal then does not hold the home (src/startwrites.h). A record written
 * since (playing_set) is left alone (src/playrec.h has the rule). One case
 * this leaves, which was not there when the removal came before the first
 * frame: a launcher killed before its list ran (a power cut in a start's
 * first seconds) leaves the stale record, and the next start judges it
 * again. It comes to the same verdict unless what made it stale came back
 * meanwhile (the card with the game's file is in again): then that start
 * goes back into the game. */
void playing_clear_later(void);
/* A deliberate power-off (POWER, Auto Off, the battery, the charging
 * screen) marks the record, so the next start continues that game; a crash
 * or a power cut leaves it unmarked, and the next start is the home.
 * _asked as it is asked for, before the game writes its state; _clean once
 * the way out is done. A handheld that goes dark between the two (POWER held)
 * continues the game too, when its state was written. */
void playing_mark_asked(void);
void playing_mark_clean(void);
/* Back into the game a power-off left, when it has a state to resume. On a
 * handheld with a second card slot, a game on no shelf at the start keeps
 * its record: the second card's games join seconds later */
bool playing_restore(app *a);
/* A game was up at the last power-off: this start may go back into it */
bool playing_left(void);
/* The home as it was last, for a start's first picture (src/shelf_draw.c):
 * kept when it changes; read into an app of its own, NULL when not to be
 * trusted; and over, true when the library's home is the same one */
void home_saved_write(app *a);
app *home_saved_read(const char *last, const char *startup);
/* ...from its text, the cursor at `cursor`, or -1: by `last` and `startup` */
app *home_saved_app(const char *text, int cursor, const char *last, const char *startup);
bool home_first_read(const char **rows, size_t *n, const char **text, int *cursor);
const int32_t *home_first_icons(void);   /* its eight, the focus first */
bool home_saved_over(app *a, int cursor);
/* Whether a record waits for the second card's games, and its system's tag
 * and its file: the shelf that is read first (src/card2_shelf.c) */
bool playing_waits(char *tag, size_t tn, char *file, size_t fn);
/* Once the second card's games are on the shelves at the start
 * (src/card2_shelf.c): the game the record named and no shelf had, if the
 * player is still on the home where the start put them; true with the
 * cursor on it, to go back into it as the start would. The record is
 * cleared when the game is not on that card either, and kept for the next
 * start when the player has moved. */
bool playing_restore_joined(app *a);

#endif

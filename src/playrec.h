/* The "playing" record's file, and the one lock on it.
 *
 * The record says which game is running, and with its third line, "off",
 * that the power-off was asked for: the next start then goes back into that
 * game (src/place.c). A start that finds a record it cannot go back into
 * removes it. Since the start's own writes go to the card after the first
 * frame, on a thread of their own (src/startwrites.h), that removal can
 * come while the launcher's thread writes the file itself. So every write
 * and removal of the file is here, under one lock, with one fact beside it:
 * a removal that still waits.
 *
 * The rule: a removal that waits never touches a record written after it
 * was asked for. A new record calls it off, once it is on the card; so does a
 * plain removal. And a
 * record that waits to be removed is never marked "off": the mark removes it
 * in place of marking it.
 *
 * One wait that is not a fault: a game started at the very moment the
 * waiting removal is inside its call, on a card that answers late, waits at
 * this lock for that one answer.
 *
 * tools/startwrites-check.c holds the rule. */
#ifndef ZYPEROS_PLAYREC_H
#define ZYPEROS_PLAYREC_H

#include <stdbool.h>

/* A new record: the game's system and file. On the card, it calls a waiting
 * removal off; refused by the card (false), the removal still waits */
bool playrec_write(const char *path, const char *tag, const char *file);

/* The record removed, now. A waiting removal is called off with it */
void playrec_clear(const char *path);

/* The record is stale: its removal waits (playrec_stale_go runs it) */
void playrec_stale(const char *path);

/* The waiting removal, if it still waits: for the start's list */
void playrec_stale_go(void);

/* `lines` put under the record, written out ("off", src/place.c). Nothing with
 * no record. A record whose removal waits is removed, not marked */
void playrec_mark(const char *path, const char *lines);
/* ...the one line "off" */
void playrec_mark_clean(const char *path);

/* Does a removal wait? */
bool playrec_stale_waits(void);

#endif

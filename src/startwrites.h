/* The start's writes: after the first frame, not before it.
 *
 * A start reads the card for what its first frame shows: the place, the game
 * to go back into. It also had small writes of its own before that frame: a
 * note taken off the card, a row out of the database, a stale record removed.
 * A card can take seconds to answer one small write (the Board's 409: the
 * home came after 5 to 27 s on such a card, the launcher waiting for one
 * directory entry), and the home waited with it.
 *
 * So what a start must write goes on this list, and a thread of its own
 * writes it once the first frame is up (startwrites_go), or right before a
 * start opens something that can stay for hours in place of the home: the
 * game it goes back into, the tutorial, MP4. The home is drawn and answers
 * meanwhile. The order of the list is kept. Whoever needs all of
 * it on the card waits for it: the power-off, and the launcher's end
 * (startwrites_wait_all). A power cut before the list ran leaves the card as
 * a start that was cut before these writes always left it.
 *
 * tools/startwrites-check.c holds the rules. */
#ifndef ZYPEROS_STARTWRITES_H
#define ZYPEROS_STARTWRITES_H

#include <stdbool.h>

#define STARTWRITES_MAX 8

/* One write for after the first frame, with a name for the log. From the
 * launcher's thread. After the list began the thread takes it too, at once
 * when nothing is before it. Over the list's size, or after an end waited
 * for the list (startwrites_wait_all): it runs here, at once, as before this
 * list (false) */
bool startwrites_add(const char *name, void (*fn)(void));

/* The first frame is up, or what comes in its place opens: the list begins,
 * on a thread of its own. Once; nothing to do with an empty list */
void startwrites_go(void);

/* Wait until the whole list is on the card. It begins the list first if it
 * had not begun (a launcher that ends, or turns off, before a first frame).
 * Returns the ms it waited */
unsigned startwrites_wait_all(void);

/* Is the list done (or was there none)? */
bool startwrites_done(void);

#endif

#ifndef ZYPEROS_SENDLINK_H
#define ZYPEROS_SENDLINK_H

/* The words between an app's keeper and portkeys for a send to another
 * handheld (zy_send), on two pipes that launch.sh makes for one run of an
 * app, outside its box.
 *
 * portkeys is the one place that stops an app and hands the screen over,
 * so the keeper, which took the app's request and judged its paths
 * (src/sendask.h), asks portkeys to show the system's pages:
 *
 *   keeper -> portkeys   "send N<tab>NAME<tab>FILE"   N the request's number,
 *                        NAME the app's id, which is what the keeper has
 *                        of it (the launcher, which knows the app by its
 *                        folder, has its name for the pages), FILE the
 *                        keeper's file of real paths
 *   portkeys -> keeper   "taken N"   it read the line and found the file,
 *                                    BEFORE it stops the app
 *                        "end N WORD"   the pages are closed and the app
 *                                    runs again: sent, part, none, refused
 *
 * One line is one write, under PIPE_BUF, so it is whole or not there.
 *
 * What can go wrong, and what the keeper does (sendlink_step):
 *
 *   - Nobody reads the keeper's pipe, or portkeys never says "taken": after
 *     SENDLINK_TAKE_MS the request ends refused. The app was never stopped.
 *   - portkeys goes away after "taken" (it was started again, or it ended):
 *     its end of the pipe closes, the keeper sees it, ends the request with
 *     none, and CONTINUES THE APP itself: an app never stays stopped for a
 *     send.
 *   - A line of an earlier request (a number that is not the one asked, a
 *     line read by a portkeys that was started again): dropped. portkeys for
 *     its part shows no page for a line whose file is gone, and the keeper
 *     removes the file at every end.
 *   - The player leaves the app (MENU+START) or the handheld is turned off
 *     while a page is open: the app ends, the keeper ends with it, and
 *     nothing is asked of anybody.
 *
 * Pure: no file is touched here. The two programs do the reading and the
 * writing, and tools/sendlink-check.c drives both ends by hand.
 */

#include <stdbool.h>
#include <stddef.h>

/* The two pipes in the folder that launch.sh makes for a run of an app:
 * the keeper's line to portkeys, and portkeys's lines back. And how the
 * keeper names a request's file of real paths in that folder: this, then
 * the number it gave the request. */
#define SENDLINK_ASK_PIPE  "ask"
#define SENDLINK_SAID_PIPE "said"
#define SENDLINK_LIST      "list."

/* How long the keeper waits for "taken" before the request ends refused */
#define SENDLINK_TAKE_MS 2000
/* The longest line: a number, a name of 24 characters in any language, a path */
#define SENDLINK_LINE 1024

enum sendlink_end { SENDLINK_SENT, SENDLINK_PART, SENDLINK_NONE, SENDLINK_REFUSED };

/* "send N<tab>NAME<tab>FILE\n" into `out`: its length, 0 where the name or
 * the file has a tab or a line break, is empty, or the line is too long */
size_t sendlink_ask(char *out, size_t cap, unsigned n, const char *name, const char *file);
/* That line read back (no line break at its end): true with the three */
bool sendlink_ask_read(const char *line, unsigned *n, char *name, size_t name_cap, char *file, size_t file_cap);

size_t sendlink_taken(char *out, size_t cap, unsigned n);
size_t sendlink_ended(char *out, size_t cap, unsigned n, enum sendlink_end end);

/* The keeper's side of one request */
enum sendlink_at { SENDLINK_IDLE, SENDLINK_ASKED, SENDLINK_TAKEN };
struct sendlink {
	enum sendlink_at at;
	unsigned n;       /* the request asked, when not idle */
	long asked_ms;
};

/* What the keeper does next */
enum sendlink_do {
	SENDLINK_WAIT,          /* nothing yet */
	SENDLINK_OVER,          /* the request is over: tell the app `end`, remove the file */
	SENDLINK_OVER_CONTINUE, /* the same, and continue the app first: it may be stopped */
};

void sendlink_init(struct sendlink *l);
/* A request is asked: false where one is asked already */
bool sendlink_begin(struct sendlink *l, unsigned n, long now_ms);
/* One event at the keeper: a `line` from portkeys (NULL for none), `gone`
 * where portkeys's end of the pipe closed, and the time. */
enum sendlink_do sendlink_step(struct sendlink *l, const char *line, bool gone, long now_ms, enum sendlink_end *end);

#endif

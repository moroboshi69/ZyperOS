/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SENDKEEP_H
#define ZYPEROS_SENDKEEP_H

/* An app's send to another handheld, at the app's keeper (tools/zyapp.c):
 * everything between a record of the app's and its answer. The keeper is
 * outside the app's box and is the one that judges what an app names.
 *
 *   The app writes its list, a path a record, and then the request
 *   (src/cardask.h, CARDASK_SEND_PATH and CARDASK_SEND). The list is held
 *   to its request's number and count (src/sendask.h), every path is
 *   judged and turned into the real one, and a list with one path that
 *   may not be sent is refused whole.
 *
 *   How often is the gate's (src/sendask.h, "How often"): one at a time,
 *   and no page inside the gap after one's end: a request asked then
 *   waits its turn. Its list is judged at once, so one that is no list is
 *   refused at once; and judged AGAIN when its turn comes, and only then
 *   turned into real paths and written down, since the app ran on
 *   meanwhile and what it named may be another thing by then.
 *
 *   The real paths go into a file in a folder that launch.sh makes for
 *   this run of the app, outside the box and beside the two pipes to
 *   portkeys: made new, never through a link, the keeper's alone to read.
 *   The app never sees a real path, and never the file.
 *
 *   portkeys is asked by one line and answers by two (src/sendlink.h): it
 *   stops the app, shows the system's pages, continues the app, and says
 *   the end. Where it does not take the line, the request is refused and
 *   the app was never stopped. Where it goes away after it took it, the
 *   keeper's caller continues the app (SENDKEEP_CONTINUE): an app never
 *   stays stopped for a send.
 *
 *   The file is removed at every end, and the app has one answer for its
 *   request: all sent, some, none, refused.
 *
 * No clock of its own: its caller gives the time, so tools/sendkeep-check.c
 * holds it on real pipes and files with a clock moved by hand. Its caller
 * ignores SIGPIPE, as the keeper does for the app's own pipes: a line
 * written to a pipe whose reader has gone is an error to act on here
 * (refused, and asked anew the next time), never the keeper's end. */

#include "cardask.h"
#include "sendask.h"
#include "sendlink.h"

#include <stdbool.h>
#include <stdint.h>

/* The two pipes in the run's folder: the keeper's line to portkeys, and
 * portkeys's lines back */
#define SENDKEEP_ASK  SENDLINK_ASK_PIPE
#define SENDKEEP_SAID SENDLINK_SAID_PIPE

struct sendkeep {
	const char *dir;      /* the run's folder; NULL: this handheld sends nothing for an app */
	const char *app;      /* the app's id, which the pages name it by */
	const char *root[2];  /* the two cards' tops as the system has them; [1] NULL with no second card in */
	struct sendask_got got;
	struct sendask_got kept;  /* the list of the request at work or waiting, as the app named it */
	struct sendgate gate;
	struct sendlink link;
	uint32_t id;          /* the app's number of the request at work or waiting its turn; 0 for none */
	bool held;            /* it waits for the gap after the last one's end to be over */
	long held_at;         /* ...which is then */
	unsigned n;           /* the last number given to a line for portkeys */
	char file[160];       /* the file of real paths of the request at work; "" for none */
	int to_fd, from_fd;   /* the two pipes, -1 while not open */
	char line[SENDLINK_LINE];
	size_t nline;
};

void sendkeep_init(struct sendkeep *k, const char *dir, const char *app);
void sendkeep_end(struct sendkeep *k);

/* A record of the app's. False: not a send's, the caller's own to deal
 * with. True: dealt with here, and *answer is the result to give the app
 * for ask->id now, or -1 where there is nothing to say (a path of a list,
 * or a request that portkeys was asked for: its answer comes by
 * sendkeep_tick). */
bool sendkeep_asked(struct sendkeep *k, const struct cardask *ask, long now_ms, int *answer);

enum { SENDKEEP_NOTHING, SENDKEEP_ANSWER, SENDKEEP_CONTINUE };

/* Once a pass of the caller's loop. `readable`: portkeys's pipe has bytes;
 * `gone`: its writer closed it. SENDKEEP_ANSWER: the request is over, *id
 * and *result are the app's answer. SENDKEEP_CONTINUE: the same, and the
 * app is to be continued FIRST, as it may be stopped and portkeys, which
 * stopped it, is gone. */
int sendkeep_tick(struct sendkeep *k, long now_ms, bool readable, bool gone, uint32_t *id, int *result);

/* Milliseconds until sendkeep_tick has something to do with nothing to
 * read (a request's turn comes; portkeys did not take the line in time);
 * -1 for none */
int sendkeep_wait(const struct sendkeep *k, long now_ms);

/* The descriptor to ask for bytes and for a closed writer; -1 for none */
int sendkeep_fd(struct sendkeep *k);

#endif

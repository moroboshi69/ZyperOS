/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PKSEND_H
#define ZYPEROS_PKSEND_H

/* portkeys's side of an app's send to another handheld (src/sendlink.h),
 * less the pipes and the pages themselves: what it reads is made into
 * whole lines here, a line is held to a request for a file of THIS run,
 * and the launcher's exit status is turned into the word for the keeper.
 * No file is touched: tools/pksend-check.c drives it by hand.
 *
 * portkeys trusts the keeper, which is the system's own and wrote the
 * file. All the same a line is only taken for a file that is one of the
 * keeper's in the folder launch.sh made for this run, by its name: the
 * launcher is never started on a path that a line names freely. */

#include "sendlink.h"

#include <stdbool.h>
#include <stddef.h>

struct pk_send {
	char line[SENDLINK_LINE];
	size_t n;
	bool over; /* the line at hand is too long for any of the keeper's: dropped to its end */
};

void pk_send_init(struct pk_send *s);

/* Bytes read from the keeper's pipe, as many as there are: how many of
 * them were used (all of them, or up to the end of a line). *got: a whole
 * line that asks for a send was read, and its file is one of this run's;
 * the request's number, the app's name and the file. Called again with
 * the rest while bytes are left. */
size_t pk_send_feed(struct pk_send *s, const char *dir, const char *bytes, size_t len, bool *got,
                    unsigned *n, char *name, size_t name_cap, char *file, size_t file_cap);

/* `file` is "<dir>/list.<number>", the keeper's name for a request's file
 * (SENDLINK_LIST), and nothing else */
bool pk_send_file_in(const char *dir, const char *file);

/* The word for the keeper once the app runs again. `shown`: the launcher
 * was started for the pages; `exited`: its exit status, -1 where it did
 * not end by one. An end that the pages did not say (the launcher broke,
 * the player left the app or turned the handheld off from a page) is
 * none: the system cannot say that anything went, which is what the
 * keeper says too for a portkeys that went away. */
enum sendlink_end pk_send_end(bool shown, int exited);

#endif

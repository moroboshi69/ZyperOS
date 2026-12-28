/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SHAREOPEN_H
#define ZYPEROS_SHAREOPEN_H

#include <stdbool.h>
#include <sys/stat.h>

/* Whether a plain file or a folder may go to another handheld by its mode:
 * as user 0 with no capability and no group but 0 would be let in, which is
 * what an app in its box is. The owner's bits where the owner is 0, else the
 * group's where the group is 0, else everybody's: a file to read, a folder to
 * list and to go into. The launcher reads with every right, and a second card
 * can be ext4 (src/card2.h), where a file of another user with mode 0600 is
 * nobody's to send. On exFAT and FAT everything is user 0's and open.
 *
 * THE SAME RULE as src/sendask.h's sendask_open_to_app, which the apps' side
 * of a send asks of the path that was named; that header is not in this tree
 * yet. Once it is, this calls sendask_open_to_app itself. */
static inline bool share_open_to(const struct stat *st)
{
	const mode_t need = S_ISDIR(st->st_mode) ? 05 : 04;
	const mode_t has = st->st_uid == 0 ? st->st_mode >> 6 : st->st_gid == 0 ? st->st_mode >> 3 : st->st_mode;

	return (has & need) == need;
}

#endif

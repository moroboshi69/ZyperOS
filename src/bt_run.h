/* SPDX-License-Identifier: GPL-3.0-only */
/* The launcher's half of Bluetooth's jobs (btjob.h): what follows one, and its
 * words. */
#ifndef ZYPEROS_BT_RUN_H
#define ZYPEROS_BT_RUN_H

#include "btjob.h"

/* Turn it on or off: the setting kept and the job started. Returns at once;
 * nothing when a job is running. */
void bt_turn(bool on);

/* What a job that ended leaves to do, looked at each time the sound is routed
 * (aout_apply), so on every screen: after a connect the other headsets are let
 * go, once the sound has reached the new one. Never waits. */
void bt_follow(void);

/* What goes on now, as one line ("Connecting..."), or NULL. A connect goes on
 * until the other headsets are let go. */
const char *bt_doing(void);

/* The line for the job that ended since `seen`, once: NULL when none did. ""
 * for one with nothing to say. A failure is told here though it happened with
 * no page open. `seen` starts as bt_seen_now(). */
const char *bt_ended(long *seen);
long bt_seen_now(void);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
/* What Bluetooth's page and MENU's row show, asked with nothing waited on:
 * whether the adapter is on, and the headsets with who is connected.
 *
 * It is up to three programs (bluetoothctl show, bluetoothctl devices,
 * hcitool con), one after the other. The page and the row ran them every two
 * seconds inside a frame, up to 6 seconds each when BlueZ does not answer.
 * Now each frame asks whether the one that runs has ended. */
#ifndef ZYPEROS_BTLOOK_H
#define ZYPEROS_BTLOOK_H

#include "bt.h"

#include <stdbool.h>

typedef struct {
	bt_state  state;
	int       n;
	bt_device dev[BT_MAX];
	bool      all;       /* the page's answer; false: the paired ones alone, and
	                      * `state` known only when there is one */
	unsigned  count;     /* one more for each answer; 0: none yet */
} bt_look;

/* The last answer, and the next look moved on: one begins `every_ms` after the
 * last one ended. `all` is the page's, with the headsets a search found;
 * without it only the paired ones, which costs one program less. `now` is the
 * caller's clock in ms. Safe every frame. */
const bt_look *btlook_now(unsigned now, unsigned every_ms, bool all);

/* What is known is old (a job ended): the look that runs is given up and a new
 * one begins at the next btlook_now. The last answer stays until then, but
 * with `drop` (Bluetooth was turned on or off) there is none. */
void btlook_again(bool drop);

/* The look that runs, tended with no screen that asks: ended at its bound and
 * reaped. Starts nothing. */
void btlook_tend(void);

/* For the check: the two programs and what stands for the adapter */
void btlook_paths(const char *bluetoothctl, const char *hcitool, const char *adapter);

#endif

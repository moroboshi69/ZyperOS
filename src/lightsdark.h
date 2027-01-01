/* SPDX-License-Identifier: GPL-3.0-only */
/* Every LED light dark at once (DESIGN.md 11.27, "Dark"): one state, and the
 * two that ask for it. A press asks for it to stay (side_lights_dark_set), kept in
 * the device's database as Night Mode is; the FN switch on Lights Off asks for
 * as long as it is on (src/fnswitch.h), over that, and leaves it as it was.
 *
 * What the lights show is untouched under it, so they come back as they were:
 * the gauge is told the state alone (SIDE_LIGHTS_DARK_ON, src/sidelights.h),
 * and keeps it until told otherwise; one that starts again reads it from
 * SIDE_LIGHTS_DARK_FILE. */
#ifndef ZYPEROS_LIGHTSDARK_H
#define ZYPEROS_LIGHTSDARK_H

#include <stdbool.h>

/* The device database's key: 1 for dark, kept */
#define LIGHTS_DARK_KEY "lightsdark"

/* This handheld has lights that go dark. One light (plat_one_light) does
 * where its board's device tree says so (side_one_read, led-goes-dark: some
 * of the R36S's clones); the R36S's two colours are one line, so one of them
 * is always lit. */
bool side_lights_dark_can(void);
/* They are dark now, whoever asked */
bool side_lights_dark(void);
/* The FN switch asks for it: a press cannot light them, only set how they are
 * once it is off */
bool side_lights_dark_held(void);
/* Dark or as they were, kept. False with nothing changed: no lights that go
 * dark, or lit while the switch holds them dark. */
bool side_lights_dark_set(bool on);

/* A light changed on the LED Lights page, which is one to see: the kept dark
 * is over, also under the switch, whose own dark stays until it is off */
void side_lights_dark_end(void);

/* The FN switch's half (src/fnswitch_run.c), said at every flip */
void side_lights_dark_hold(bool on);
/* The launcher's start: a gauge that started with the handheld knows nothing
 * of what was kept */
void side_lights_dark_start(void);

#endif

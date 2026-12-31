/* SPDX-License-Identifier: GPL-3.0-only */
/* Turning the handheld off from the screen: a question first, since no key is
 * held down for it, then POWER's own way off (src/confirmq.h, CQ_POWER_OFF). */
#ifndef ZYPEROS_POWERASK_H
#define ZYPEROS_POWERASK_H

#include "app.h"
#include "panel.h"

/* Asked over the shelf, or over `over`'s backdrop, the cursor on Cancel, with
 * nothing done to a game under it. A button that was down as it came, or was
 * pressed in its first half second, counts once it has been let go
 * (usbpower_guard). The answer Power Off is POWER pressed there: `over`'s
 * power rule where it has one (over a paused game, which saves its state and
 * ends before the handheld goes off), else power_off. True then, and as true
 * where POWER, Auto Off or an empty battery came while it asked and the same
 * rule ran: the caller's screens close, as they do for POWER, on a charger
 * too, where the charging screen has come and gone. False for Cancel, B and
 * MENU: everything as it was. */
bool power_ask(app *a, const menu_style *over, void *ctx);

#endif

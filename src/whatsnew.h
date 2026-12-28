/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_WHATSNEW_H
#define ZYPEROS_WHATSNEW_H

/* MENU > Help > What's New (DESIGN.md 11.94): what this version adds that no
 * other screen says is new, a row a thing, and under the rows the picture
 * and the words of the one under the cursor. A opens it.
 *
 * The version and the things are one table, at the top of src/whatsnew.c: a
 * release changes that file and the words in res/strings/whatsnew.txt. A
 * thing has a line there from the change that adds it, and its own `has`
 * says whether this handheld and this image have it. With nothing to show
 * there is no row. */
#include "app.h"

#include <stdbool.h>

/* Whether this handheld has any of the things: MENU's row */
bool whatsnew_here(void);
void whatsnew_screen(app *a);

/* Host shot (--whatsnew KEY): the page with every thing of the table, as a
 * handheld that has them all shows it, the cursor on the one of that `key`;
 * false for none. "mp4:none": what A on MP4 says on a card with nothing to
 * play */
bool whatsnew_shot(app *a, const char *key);

#endif

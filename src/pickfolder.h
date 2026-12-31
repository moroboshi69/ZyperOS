/* SPDX-License-Identifier: GPL-3.0-only */
/* The folder picker (DESIGN.md 11.102, docs/apps.md "Card folders"): the
 * list the launcher shows when an app asks for a folder of the card's
 * (the SDK's zy_pick_folder), and the choice kept for the app.
 *
 * An app in its box draws nothing of the system's and sees none of the
 * card, so it cannot show this list itself: it ends, launch.sh's run_app
 * starts the launcher for the list alone (--pick-folder, src/main.c), and
 * starts the app again after. What is here is the part with no screen: which
 * folders are in the list, and the file the choice goes into, so a check
 * reaches both (tools/zyapp-check.c).
 *
 * The list is the folders at the card's top that a pick may be
 * (src/zyapp.h's zyapp_pick_ok, which asks the one table of the card's own
 * names, src/cardown.h): the player's own, never the system's, never one
 * the system runs programs from, never a link. So the list and what zyapp
 * start binds can never differ by a rule, only by a folder that went
 * since. */
#ifndef ZYPEROS_PICKFOLDER_H
#define ZYPEROS_PICKFOLDER_H

#include "zyapp.h"

#include <stdbool.h>

/* The launcher started for the list alone: this, the card's top and the
 * app's folder (src/main.c, pick_folder_main) */
#define PICKFOLDER_ARG "--pick-folder"

/* What the launcher's process ends with, for launch.sh, which starts the
 * app again only after one of the first two: the player was there and
 * answered. Any other status (the screen could not be shown: no display;
 * POWER or Auto Off in it; a signal's) ends the app's run, so an app is
 * never started again by a list nobody saw. A card with no folder to pick
 * has no list: its page says so in one line, and B there is B's answer. */
#define PICKFOLDER_CHOSEN 0   /* A: a folder written to the app's folders file */
#define PICKFOLDER_NONE   1   /* B: none chosen, in the list or on the page of a card with none */
#define PICKFOLDER_FAILED 2   /* no list was shown, or the choice was not written */
#define PICKFOLDER_POWER  3   /* POWER, or Auto Off's time: the handheld turns off */

/* The most folders the list shows: a card's top has a few dozen */
#define PICKFOLDER_MAX 200

/* The folders of `card`'s top that may be picked, into names, by name in
 * any case of their letters. How many; 0 for none or a card that is not
 * read. */
int pickfolder_list(const char *card, char names[][ZYAPP_PICK_MAX + 1], int most);

/* `name` chosen for the app whose folder is `app_dir` (<card>/Apps/<id>):
 * its folders file written whole, the names it had and this one last
 * (zyapp_picks_add). False, the file as it was, where the name is no pick
 * or the file is not written. */
bool pickfolder_keep(const char *app_dir, const char *name);

#endif

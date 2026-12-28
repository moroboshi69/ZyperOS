/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_COVERKEEP_H
#define ZYPEROS_COVERKEEP_H

/* A cover of the player's own that has no place left, in Pictures, where Album
 * shows it and gives it back (DESIGN.md 11.34). mf_file_use puts one beside
 * the game's two covers as <name>.png.kept, which costs a card nothing and so
 * cannot fail on a full one; from there it goes to
 * Pictures/Covers/<system folder>/<name>.png, or "<name> (2).png" where a file
 * has that name or a game in that folder is named so (its picture would be
 * that game's in Album). Never over another; the same picture is there once.
 * A name too long for Album is cut to what it shows. No SDL:
 * tools/media-check.c. */
#include <stdbool.h>
#include <stddef.h>

#define COVERKEEP_DIR "Pictures/Covers"

/* Those of one game, out to Pictures/ on the card at `card`: how many went.
 * One that cannot, on a full card, stays where it is and goes the next
 * time. A rename on the same card; from a second
 * one a copy, whole and on the card before the first goes. */
int coverkeep_out(const char *card, const char *roms, const char *folder, const char *stem);

/* Whether the picture at `path` (from the card's root) is one: its system's
 * folder, and its name without ".png". The name may end with the " (2)" that
 * coverkeep_out gave it: coverkeep_is says whether it is of the game `stem`. */
bool coverkeep_path(const char *path, char *folder, size_t fn, char *name, size_t nn);
bool coverkeep_is(const char *name, const char *stem);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_STARTER_H
#define ZYPEROS_STARTER_H

/* The free games a new card comes with (res/starter/games.txt), as the
 * launcher knows them: the list the card's first start put in
 * .userdata/shared/starter.txt after the games (plastron's zyperos.init). They
 * are ordinary games on their consoles' shelves. Being on the list is what
 * tells them from the player's own: the home's last card, the page after the
 * first one played, Storage's Free Games and the author in Details. A card
 * with no list has none, and nothing here shows. */
#include <stdbool.h>
#include <stddef.h>

#define STARTER_MAX 32
/* A notice's first part, what the launcher shows of it */
#define STARTER_NOTICE_MAX 4096

typedef struct {
	char folder[64], file[256], author[64], license[64], notice[128], sha256[65];
	unsigned long long bytes;
} starter_game;

/* Read the list `path`, keeping the games that are in `roms` at the size the
 * list gives: one deleted, or another file put in its place under the same
 * name, is not one of them. How many there are. */
int starter_read(const char *path, const char *roms);
int starter_count(void);
const starter_game *starter_at(int i);
/* The one that is `file` in `folder`, or NULL */
const starter_game *starter_find(const char *folder, const char *file);

/* The start of its notice (res/starter/licenses) in `dir`, the card's Licenses/:
 * who made it, its license by name and where its source is, up to the rule
 * above the license's whole text. False where the card has no such file. */
bool starter_notice(const char *dir, const starter_game *g, char *out, size_t n);
/* Whether the file at `path` is the game the card came with, by its SHA-256:
 * a player's own can have its name and its size. Reads the whole file: 1 it is,
 * 0 it is another, -1 it could not be read. */
int starter_same(const char *path, const starter_game *g);

/* `file` in `folder` renamed to `to` in the list `path`, whole or not at all.
 * False when it is not on it. */
bool starter_rename(const char *path, const char *folder, const char *file, const char *to);

/* `file` in `folder` off the list `path`, whole or not at all: it is the
 * player's own. False when it was not on it. */
bool starter_forget(const char *path, const char *folder, const char *file);

/* The home's last card, Add your games: its tag, and its art's key */
#define STARTER_ADD_TAG "ADD"

#endif

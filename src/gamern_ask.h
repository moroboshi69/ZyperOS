/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_GAMERN_ASK_H
#define ZYPEROS_GAMERN_ASK_H
/* A rename asked of a file by its path (the File Transfer page, src/hare.h):
 * whether the file is a game on a shelf, and then Rename on it (gamern.h), by
 * the rules the handheld's own Rename goes by. What both do around the plan is
 * here too.
 *
 * No SDL: tools/gamern-check.c links this. */
#include "config.h"
#include "gamern.h"
#include "library.h"

typedef struct {
	const system_cfg *s;
	const char       *folder2;   /* its folder on the second card, or NULL */
	/* The folder under Roms/ this entry reads: NULL the system's own, ""
	 * none. A shelf of several folders (src/library.h, "The folders of one
	 * shelf") has an entry for each, on either card */
	const char       *folder;
} gr_system;

typedef struct {
	const char *roms;            /* the system card's Roms/ */
	const char *roms2;           /* the second card's, or NULL without one in */
	const char *saves, *states, *cheats;
	const char *playing;         /* the .playing record (place.c), or NULL */
	/* The second card's filesystem serial, NULL with none in */
	const char *card2;
	unsigned keep_saves;         /* what Sync shares: gr_synced */
} gr_places;

/* gr_plan_run, then the game's rows in the library and its lines in the
 * collections follow. `rows` and `colls`: how many did */
void gr_do(const gr_plan *p, const char *tag, gr_done *d, int *rows, int *colls);

typedef enum {
	GR_ASK_NOT_A_GAME,   /* no game is that file or folder: renamed as any other */
	GR_ASK_DONE,         /* `partly`: some of its files kept the old name */
	GR_ASK_OPEN,         /* the game .playing names */
	GR_ASK_ENDING,       /* another extension */
	GR_ASK_IN_FOLDER,    /* a file inside the folder that is the game */
	GR_ASK_NAMED,        /* a sheet or an .m3u names it: `file` is that one */
	GR_ASK_REFUSED       /* `why` from gr_plan_make; GR_OK: the game would not move */
} gr_ask_how;

typedef struct {
	gr_ask_how how;
	gr_why why;
	bool partly;
	bool full;           /* GR_OK refused: the system card has no room */
	/* A game the shelves do not show: an earlier folder of its shelf has its
	 * launch path, or the system card has the second card's. Its files are
	 * renamed, and the favorite, play time and collections stay with the one
	 * shown. Under its new name it shows: the library is to be read again */
	bool hidden;
	/* Another folder of the shelf has a game at the old name, which the
	 * shelf now shows: the library is to be read again */
	bool twice;
	/* The game, of a system given (from GR_ASK_OPEN on) */
	int  system;
	char file[LIB_PATH], new_file[LIB_PATH], new_name[LIB_NAME];
} gr_asked;

/* A game's file, or a folder over games, taking another name or place within
 * its system's folder on the File Transfer page: the library keeps a game's
 * favorite, play time, details, choices and collections by its launch path,
 * which changes, while its saves and states go by its name and stay. A note
 * for each game that has any reaches the disk before the card is touched */
typedef enum {
	GR_MOVE_PLAIN,       /* nothing to follow: moved as anything */
	GR_MOVE_FOLLOWS,     /* noted: gr_moves_finish once it has moved */
	GR_MOVE_OPEN,        /* the game .playing names is it, or in it */
	/* Another folder of the shelf, on either card, has a game at the path one
	 * would get: the shelf shows one of the two, and what goes by the launch
	 * path would be written over */
	GR_MOVE_TAKEN,
	GR_MOVE_NOT_NOTED    /* the notes did not reach the disk: nothing may move */
} gr_move_how;
gr_move_how gr_move_note(const gr_places *at, const gr_system *sys, int n, const char *from,
                         const char *dst);
/* The starts that look for a noted game before its note goes */
#define GR_NOTE_STARTS 30
/* Whether there is any note: one read by the library's index, so a start with
 * none, as nearly every one is, does nothing more */
bool gr_moves_waiting(void);
/* Every note: a game at its new path has its rows follow, one still at the old
 * path never moved, in one transaction with the notes. `start_card`: at a
 * start, the system card, for its collections; NULL later. `card2_in`: the
 * serial of the second card that is in and was read, else NULL. At a start, a
 * game found at neither path (its card is out) has its rows set aside, so
 * that a new game of the old name gets none of them; they come to it when it
 * is found. After GR_NOTE_STARTS starts that had its card in and did not find
 * it, the note goes; a card that is out or will not be read counts none.
 * `shared`: what Sync shares (gr_synced), which stays under the old path too.
 * How many games' rows followed to a new path */
int gr_moves_finish(const char *start_card, const char *card2_in, unsigned shared);

/* `from`, a whole path on a card, to be named `to` in the same folder. The
 * games are read off the cards now, as the shelves list them, so one that
 * arrived a moment ago counts. Nothing is touched unless `how` comes back
 * GR_ASK_DONE */
void gr_ask(const gr_places *at, const gr_system *sys, int n, const char *from, const char *to,
            gr_asked *out);

#endif

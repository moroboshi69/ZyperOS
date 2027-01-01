/* The clocks of a game that is a process of its own, over a restart
 * (procstate.h).
 *
 * A process sleeps until times on the kernel's clock, which begins at 0 at
 * each start. Linux 5.6 has time namespaces for that, and CRIU keeps them:
 * nothing here is done there. The A133's Linux 4.9 has none. There the game
 * starts with a library in it (package/zyperos-oneclock) that adds one
 * offset, in the file PC_FILE, to what the kernel's clock says. A state
 * keeps the game's own time, and a load writes the offset that makes this
 * kernel's clock go on from it, before the process is made again. */
#ifndef DIATOM_PROCCLOCK_H
#define DIATOM_PROCCLOCK_H

#include <stdbool.h>
#include <stdint.h>

/* Not on the card: a load after a restart makes it anew */
#define PC_FILE "/run/zyperos-game-clock"

/* Before retro_init and after retro_deinit. Between the two each process of
 * the game's that starts has the library in it: Reset, from the menu or for an
 * option that asks for one, starts another, from inside the core. The offset
 * is 0 at the first, and a later one goes on with what stands. */
void pc_starts(void);
void pc_ended(void);

/* Diatom's environment without the library, for what it starts itself: CRIU,
 * and a screen recording's encoder, which would read the game's shifted
 * clocks. A copy for the caller to free, taken on the thread that starts and
 * ends games; NULL with no memory. */
char **pc_environ(void);

/* The game's time as it stands, into the work folder. True where nothing is
 * needed. */
bool pc_save(const char *work);

/* The game's time from the work folder: the offset written for it. False: no
 * such state here, and nothing written. `before` is what pc_back puts back
 * for the game that runs on when the load fails. */
bool pc_load(const char *work, int64_t *before);
void pc_back(int64_t before);

#endif

/* Save Rewind Data: the last seconds of a rewind's tape beside a save state, as
 * "<state less .state>.rew", so a game goes on with something to rewind.
 * A file of its own: the state is the same with it and without it, and any
 * other program reads it as ever. It has the changes between the kept states
 * and the pad's answers, no pictures (rewind.h, rw_pack), and it goes with
 * one state file: the state's sum is in it, and beside another state it is
 * left alone. */
#ifndef DIATOM_REWSAVE_H
#define DIATOM_REWSAVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* `raw` (rw_pack's, freed here) goes beside the state at `state`, which is
 * whole on the card: on a thread, or at once. */
void rs_write(const char *state, uint8_t *raw, size_t n, bool at_once);
/* The state at `state` was written with none: one from before goes */
void rs_drop(const char *state);
/* The one on its way is on the card */
void rs_wait(void);
/* What is beside the state, malloc'd, and how many seconds ago it was
 * written; NULL where there is none, or it is another state's */
uint8_t *rs_read(const char *state, size_t *n, long *age);

#endif

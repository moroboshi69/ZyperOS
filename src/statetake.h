/* SPDX-License-Identifier: GPL-3.0-only */
/* A state that Diatom wrote whole as the power went, before it had its name.
 *
 * Diatom writes a state as <state>.tmp, has the card write it out, and then
 * renames it (diatom/src/save.c), so the state is always the old one or the
 * new one. When the power goes between the two (POWER held as a PSP game
 * writes its 18 MB), the new one is on the card with no name yet. Here the
 * launcher gives it its name, as Diatom would have, before it asks anything
 * of the state: at the start that goes back into a game, and as a game starts.
 *
 * Only a whole one: a state ends with its own sum
 * (diatom/include/diatom_statesum.h), and one that is not all there, or from
 * before the sum, stays as it is; the next state Diatom writes frees its name.
 * And only a newer one: the state may have come from another handheld since
 * (Sync). With no .tmp there, which is every other time, it is one stat.
 *
 * Plain C, no SDL: tools/statetake-check.c holds it. */
#ifndef ZYPEROS_STATETAKE_H
#define ZYPEROS_STATETAKE_H

#include <stdbool.h>

/* True when `state` had a newer one beside it and is that one now */
bool state_take(const char *state);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
/* Game Volume, for the checks that link the launcher's own objects without
 * main.c and the files split from it (mk/native.mk, CHECK_OBJS). levels.c is
 * one of those objects and asks aout_route.c for this, which needs main.c: here
 * it is at its top, with no boost, and nothing sets it. */
#include "../src/aout_route.h"
#include "../src/mixlevels.h"

int  aout_game_volume(void) { return MIX_LEVELS; }
bool aout_game_volume_set(int level) { (void)level; return false; }
int  aout_game_boost(void) { return 0; }
bool aout_game_boost_set(int cells) { (void)cells; return false; }

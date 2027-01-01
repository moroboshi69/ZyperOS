/* SPDX-License-Identifier: MPL-2.0 */
/* An optional core event. Include a sticky source and a pulse source.
 * Deliberately leave a stale pulse on load, reset and state restore. */
#define retro_load_game base_load
#define retro_run base_run
#define retro_reset base_reset
#define retro_unserialize base_restore
#include "stubcore.c"
#undef retro_load_game
#undef retro_run
#undef retro_reset
#undef retro_unserialize

static unsigned calls;
static char mode;
static bool pending;

bool retro_load_game(const struct retro_game_info *game)
{
	calls = 0;
	mode = game && game->data && game->size ? *(const char *)game->data : 0;
	pending = mode == 'S';
	return base_load(game);
}

void retro_reset(void)
{
	base_reset();
	if (mode != 'R') pending = mode == 'S';
}

bool retro_unserialize(const void *data, size_t size)
{
	bool ok = base_restore(data, size);
	if (ok) pending = mode == 'S';
	return ok;
}

void retro_run(void)
{
	base_run();
	calls++;
	if ((mode == 'L' && calls == 75) || (mode == 'P' && calls >= 6) || ((mode == 'W' || mode == 'R') && calls == 1)) pending = true;
}

bool retro_zypernet_multiplayer(void)
{
	if (mode == 'X') abort();  /* Temporary or non-shipped core: never poll. */
	bool value = pending;
	if (mode != 'P' && mode != 'R') pending = false;
	return value;
}

/* The test's server: the real reader of the ring, with no window, on the
 * GL of fake.c */
#include "../serve.h"

const char *gl32_win_name(void) { return "none (test)"; }
#include <stdlib.h>
#include <string.h>

/* A display that has every driver but one named "nosuch", as a handheld's SDL2 has not every name a port's script may set */
static bool win_try(void)
{
	const char *v = getenv("SDL_VIDEODRIVER");

	return !v || strcmp(v, "nosuch") != 0;
}

bool gl32_win_open(int *w, int *h)
{
	if (!gl32_win_tries(win_try)) return false;
	*w = 640;
	*h = 480;
	return true;
}
void gl32_win_interval(int interval) { (void)interval; }
void gl32_win_swap(void) { }
void gl32_win_reset(void) { }
void gl32_win_end(void) { }
int main(void) { return gl32_serve(); }

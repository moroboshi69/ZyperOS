/* The server's window: the part that differs between the real server (a
 * window on the handheld's driver) and the test's (none) */
#ifndef GL32_SERVE_H
#define GL32_SERVE_H

#include <stdbool.h>

int  gl32_serve(void);
const char *gl32_win_name(void);
/* The window over the whole screen with its context, made current; its size */
bool gl32_win_open(int *w, int *h);
/* The window's display driver. The server inherits SDL_VIDEODRIVER from
 * the port, which has it from the handheld's own script (the right one) or
 * from the port's script (maybe one this handheld does not have). So `try`
 * is called with it as it is, and when that fails once more without it,
 * for SDL's own choice. What `try` says the last time. */
bool gl32_win_tries(bool (*try)(void));
void gl32_win_interval(int interval);
void gl32_win_swap(void);
/* A new context in the old one's place, as a port's second one expects it: nothing bound, nothing kept */
void gl32_win_reset(void);
void gl32_win_end(void);

#endif

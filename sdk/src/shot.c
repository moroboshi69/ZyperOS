/* SPDX-License-Identifier: MIT */
/* A picture of one frame, for a check or for whoever lists the app with
 * its pictures, on a machine with no screen. (A script's `shot NAME` writes
 * the same picture of the frame its step names: keys.c.)
 *
 *   ZY_SHOT=FILE.bmp:N     the Nth frame the app shows (the first is 1) is
 *                          written to FILE.bmp as it is shown, and the app
 *                          goes on. Under a script a round of the app's
 *                          loop that shows nothing is a frame too (keys.c),
 *                          and its picture the one last shown.
 *
 * It is the frame as the renderer holds it when zy_present is called, the
 * frames of an open question among them (zy_ask shows its own). With SDL's
 * dummy video driver and its own drawing (SDL_VIDEODRIVER=dummy,
 * SDL_RENDER_DRIVER=software) no window opens. An app that draws with a
 * context of its own (ZY_OWN_GL) has no renderer to read, and gets none. */
#include "internal.h"

#include <SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void zy__shot_open(zy_app *app)
{
	const char *env = getenv("ZY_SHOT"), *colon = env ? strrchr(env, ':') : NULL;
	char *end;
	long at;

	app->shot[0] = '\0';
	app->shot_at = 0;
	if (!env || !*env) return;
	at = colon ? strtol(colon + 1, &end, 10) : 0;
	if (!colon || colon == env || !colon[1] || *end || at < 1 || (size_t)(colon - env) >= sizeof app->shot) {
		fprintf(stderr, "libzyper: ZY_SHOT is FILE.bmp:FRAME, the first frame being 1; \"%s\" is not, and no picture is written\n", env);
		return;
	}
	if (!app->renderer) {
		fprintf(stderr, "libzyper: ZY_SHOT: this app draws with its own OpenGL context, so there is no picture to write\n");
		return;
	}
	memcpy(app->shot, env, (size_t)(colon - env));
	app->shot[colon - env] = '\0';
	app->shot_at = at;
}

bool zy__shot_write(zy_app *app, const char *file)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, app->screen.w, app->screen.h, 32, SDL_PIXELFORMAT_ARGB8888);
	const bool ok = s && SDL_RenderReadPixels(app->renderer, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0 &&
	                SDL_SaveBMP(s, file) == 0;

	if (s) SDL_FreeSurface(s);
	return ok;
}

bool zy__shot_write_kept(zy_app *app, const char *file)
{
	if (app->kept) return SDL_SaveBMP(app->kept, file) == 0;
	SDL_SetError("no frame was shown before it");
	return false;
}

void zy__shot_frame(zy_app *app, bool unshown)
{
	if (!app->shot_at || app->frames != app->shot_at) return;
	if (!(unshown ? zy__shot_write_kept(app, app->shot) : zy__shot_write(app, app->shot)))
		fprintf(stderr, "libzyper: ZY_SHOT: frame %ld was not written to %s: %s\n", app->shot_at, app->shot, SDL_GetError());
}

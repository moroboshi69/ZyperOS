/* SPDX-License-Identifier: MIT */
/* The handheld's LEDs, for an app that asked for them and whose player
 * said yes.
 *
 * An app drives no LED. It says what happened, a thing done or a thing to
 * cheer, as the launcher itself says it, into a pipe the system gave it
 * (ZY_LIGHTS). The system shows it by the player's own LED settings and by
 * what else is lit, or not at all: how bright, which color, how often and
 * whether a battery warning comes first are the system's, never the app's. */
#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

static bool part(zy_app *app, zy_light_sign what)
{
	return app && (what == ZY_LIGHT_DONE || what == ZY_LIGHT_CHEER) && (app->facts.light_signs & (1u << what)) != 0;
}

bool zy_light_has(zy_app *app, zy_light_sign what)
{
	return part(app, what);
}

bool zy_light(zy_app *app, zy_light_sign what)
{
	const char *pipe = getenv("ZY_LIGHTS");
	const unsigned char record[ZY__LIGHTS_RECORD] = { ZY__LIGHTS_MARK, (unsigned char)what, 0, 0 };

	if (!app) return false;
	if (!part(app, what)) {
		zy__refuse("this handheld's LEDs have no such sign (zy_light_has)");
		return false;
	}
	if (!zy_allowed(app, "lights")) {
		zy__refuse("the app is not allowed the LEDs (asks lights in its manifest, and the player's yes)");
		return false;
	}
	if (!pipe || !*pipe) {
		zy__refuse("no LEDs are run here (the system names its pipe in ZY_LIGHTS)");
		return false;
	}
	/* Opened at the first sign and kept; with nobody reading it yet it
	 * does not open, and is asked again at the next */
	if (app->lights_pipe <= 0) {
		const int fd = open(pipe, O_WRONLY | O_NONBLOCK | O_CLOEXEC);

		if (fd < 0) return false;
		app->lights_pipe = fd + 1;
	}
	if (zy__pipe_put(app->lights_pipe - 1, record, sizeof record)) return true;
	if (errno == EPIPE) {
		close(app->lights_pipe - 1);
		app->lights_pipe = 0;
	}
	return false;
}

void zy__lights_close(zy_app *app)
{
	if (app->lights_pipe > 0) close(app->lights_pipe - 1);
	app->lights_pipe = 0;
}

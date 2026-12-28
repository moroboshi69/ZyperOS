/* SPDX-License-Identifier: MIT */
/* The system's art: the pixel pictures ZyperOS draws its systems and its
 * card's folders with, for an app whose lists are to wear them.
 *
 * The pictures are the system's own files, never an app's: an app that
 * carried copies would be a second place they are kept, and they are not
 * this library's to give away (they are ZyperOS's art, under its own
 * notice, and no part of this MIT code). So the library opens them where
 * the system has them, read only, and an app names a design by its key.
 *
 *   <folder>/<KEY>-still.png     one design, 128 pixels square, the same
 *                                picture in both themes
 *
 * The env ZY_ART names the folder. Not set: the image's copy of what it
 * puts on the card, /usr/share/zyperos/card/ZyperOS/system-icons, which an
 * app's box has read only with the rest of /usr; and on a computer art/
 * beside the program (sdk/Makefile copies the repository's stills there,
 * with their notice).
 *
 * The keys are the system's (cardnames.h, written from its own table):
 * a system's (GB, SNES, PS1), and the card's folders' (ROMS, BIOS, SAVES,
 * MUSIC). Which design a folder of a card wears is zy_card_art's to say
 * (card.c), from the table the launcher reads. */
#include "internal.h"

#include <SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define ART_IMAGE "/usr/share/zyperos/card/ZyperOS/system-icons"

static bool is_folder(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* The folder, looked for once an app; NULL where there is none */
static const char *art_dir(zy_app *app)
{
	struct zy_dirs *d = &app->dirs;
	const char *env = getenv("ZY_ART");

	if (d->art_asked) return d->art;
	d->art_asked = true;
	if (env && *env) {
		/* A whole path, as an app's own files are opened by one */
		d->art = realpath(env, NULL);
	} else if (is_folder(ART_IMAGE)) {
		d->art = strdup(ART_IMAGE);
	} else {
		char *base = SDL_GetBasePath();
		size_t n = strlen(base ? base : "./") + sizeof "art";

		if ((d->art = malloc(n))) snprintf(d->art, n, "%sart", base ? base : "./");
		SDL_free(base);
	}
	if (d->art && !is_folder(d->art)) {
		free(d->art);
		d->art = NULL;
	}
	return d->art;
}

zy_image *zy_image_open_art(zy_app *app, const char *key)
{
	const char *spelled, *dir;
	char path[1200];

	if (!zy__can_draw(app, "zy_image_open_art")) return NULL;
	if (!(spelled = zy__art_key(key))) {
		zy__refuse("zy_image_open_art: \"%.40s\" is no design of the system's art", key ? key : "");
		return NULL;
	}
	if (!(dir = art_dir(app))) {
		zy__fail("zy_image_open_art: the system's art is not there (the env ZY_ART names its folder)");
		return NULL;
	}
	if (snprintf(path, sizeof path, "%s/%s-still.png", dir, spelled) >= (int)sizeof path) {
		zy__fail("zy_image_open_art: the path of the system's art is too long");
		return NULL;
	}
	if (access(path, R_OK) != 0) {
		zy__fail("zy_image_open_art: the system's art has no %s-still.png in %s", spelled, dir);
		return NULL;
	}
	/* As the file has it: a design is drawn larger by the app, with sharp
	 * pixels (ZY_IMAGE_NEAREST), and never made smaller here */
	return zy_image_open_file(app, path, 0);
}

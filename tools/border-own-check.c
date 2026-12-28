/* SPDX-License-Identifier: GPL-3.0-only */
/* Your Own border's picture (src/border_own.c): kept while its file is the
 * same, read again when another is sent under its name. Run by check-border. */
#include "../src/border_own.h"

#include <SDL_image.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

static int checks, fails;

static void ck(int ok, const char *what)
{
	checks++;
	if (!ok) { fails++; printf("  FAIL %s\n", what); }
}

static void put(const char *path, int w, int h, Uint32 rgb, long when)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
	struct timeval t[2] = { { when, 0 }, { when, 0 } };

	SDL_FillRect(s, NULL, 0xff000000u | rgb);
	ck(IMG_SavePNG(s, path) == 0 && utimes(path, t) == 0, "a picture made");
	SDL_FreeSurface(s);
}

static bool shows(SDL_Surface *s, Uint32 rgb)
{
	return s && s->w == 32 && s->h == 24 && (((Uint32 *)s->pixels)[0] & 0xffffff) == rgb;
}

int main(void)
{
	char dir[] = "/tmp/zyborder-XXXXXX", path[64], key[200], was[200];
	SDL_Surface *a;

	if (!mkdtemp(dir)) return 1;
	snprintf(path, sizeof path, "%s/GB.png", dir);
	put(path, 64, 48, 0xc02020, 1790000000);
	a = border_own_kept(path, 32, 24, key, sizeof key);
	ck(shows(a, 0xc02020), "the picture at the surface's size");
	snprintf(was, sizeof was, "%s", key);
	ck(border_own_kept(path, 32, 24, key, sizeof key) == a && !strcmp(key, was), "asked again, it is the one kept");
	/* The same bytes' count and another time, then the same time and another count */
	put(path, 64, 48, 0x20c020, 1790000060);
	ck(shows(border_own_kept(path, 32, 24, key, sizeof key), 0x20c020) && strcmp(key, was), "another sent under its name is read");
	snprintf(was, sizeof was, "%s", key);
	put(path, 640, 480, 0x2020c0, 1790000060);
	ck(shows(border_own_kept(path, 32, 24, key, sizeof key), 0x2020c0) && strcmp(key, was), "one of the same time and another size too");
	a = border_own_kept(path, 64, 48, key, sizeof key);
	ck(a && a->w == 64 && a->h == 48, "and for another surface it is made at that size");
	/* The made file: the picture at the surface's size, kept for a game's start */
	{
		char made[96], of[100], k2[200];
		unsigned char hdr[8] = { 0 };
		FILE *f;

		snprintf(made, sizeof made, "%s/kept/borders/GB.dtov", dir);
		snprintf(of, sizeof of, "%s.of", made);
		a = border_own_kept(path, 32, 24, key, sizeof key);
		border_own_key(path, 32, 24, k2, sizeof k2);
		ck(!strcmp(key, k2), "the key with no picture read is the kept picture's");
		ck(!border_own_made_is(made, key), "no made file before one is put");
		ck(border_own_made_put(a, made, key) && border_own_made_is(made, key), "put, with its folders, it is this picture's");
		f = fopen(made, "rb");
		ck(f && fread(hdr, 1, 8, f) == 8 && !memcmp(hdr, "DTOV", 4) && hdr[4] == 32 && hdr[6] == 24, "a DTOV file of the surface's size");
		if (f) fclose(f);
		border_own_key(path, 64, 48, k2, sizeof k2);
		ck(!border_own_made_is(made, k2), "not another surface's");
		put(path, 64, 48, 0xc0c020, 1790000120);
		border_own_key(path, 32, 24, k2, sizeof k2);
		ck(!border_own_made_is(made, k2), "nor another picture's sent under the name");
		ck(truncate(made, 100) == 0 && !border_own_made_is(made, key), "one cut short is not trusted");
		{
			/* A card that takes no write: nothing is left of the try, the one from before too */
			char full[120];

			snprintf(full, sizeof full, "%s/kept/borders/GB.dtov.part", dir);
			ck(mkdir(full, 0700) == 0 && !border_own_made_put(a, made, key) && access(made, F_OK) != 0 && !border_own_made_is(made, key),
			   "one that did not go on leaves no file");
			rmdir(full);
		}
		ck(strstr(key, ".32x24.") && atoi(strrchr(key, '.') + 1) == BORDER_OWN_MADE_AS, "the key says how the picture was made");
		ck(border_own_made_put(a, made, key) && border_own_made_is(made, key) && unlink(of) == 0 && !border_own_made_is(made, key),
		   "nor one whose key is gone");
		unlink(made);
		snprintf(made, sizeof made, "%s/kept/borders", dir); rmdir(made);
		snprintf(made, sizeof made, "%s/kept", dir); rmdir(made);
	}
	unlink(path);
	ck(!border_own_kept(path, 32, 24, key, sizeof key), "none, once it is gone");
	rmdir(dir);
	printf("%s: Your Own border's picture, %d checks\n", fails ? "FAIL" : "ok", checks);
	return fails != 0;
}

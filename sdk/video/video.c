/* SPDX-License-Identifier: MIT */
/* The calls of zyper/video.h: what this handheld plays, and a decoded
 * picture as a texture of the app's renderer.
 *
 * Of libzyper it uses zy_renderer alone, so it runs beside any libzyper of
 * level 1, the one in an app's pack too. */
#include "internal.h"

#include <SDL.h>

#include <stdio.h>
#include <stdlib.h>

/* Where an image keeps the facts of the handheld it is, for an app started
 * without ZY_FACTS: libzyper's rule (sdk/src/app.c) */
#define FACTS_DEFAULT "/usr/share/zyperos/sdk/facts/default.txt"

/* The film a handheld measures itself with. An image has it and a computer
 * does not, so a computer that is run as such a handheld says no. */
#define FILM_DEFAULT "/usr/share/zyperos/sdk/measure.h264"
#define MEASURED     "zyvideo-measured.txt"

#define OPEN_MOST 2

struct zy_video {
	zyv_decoder  *decoder;
	SDL_Renderer *renderer;
	SDL_Texture  *texture;
	zy_picture    picture;
};

static int g_open;

/* A measured picture goes where an app's goes, into a texture */
static bool into_texture(void *with, const zyv_frame *f)
{
	return SDL_UpdateYUVTexture(with, NULL, f->plane[0], f->pitch[0], f->plane[1], f->pitch[1], f->plane[2], f->pitch[2]) == 0;
}

/* The lines this handheld measured itself, in the app's cache: made on the
 * first question, two to four seconds, and read from then on. NULL where it
 * keeps up with nothing. */
static const char *measured(zy_app *app, const char *facts)
{
	static char path[1024];
	static bool asked, good;
	const char *cache = getenv("ZY_CACHE_DIR"), *film = getenv("ZY_VIDEO_FILM");
	SDL_Texture *t;

	if (asked) return good ? path : NULL;
	if (!cache || !*cache || !zy_renderer(app)) return NULL;
	if (snprintf(path, sizeof path, "%s/" MEASURED, cache) >= (int)sizeof path) return NULL;
	asked = true;
	if ((good = zyv__measured_have(path, facts))) return path;
	t = SDL_CreateTexture(zy_renderer(app), SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, 640, 480);
	if (t) {
		good = zyv__measure(film && *film ? film : FILM_DEFAULT, path, facts, into_texture, t);
		SDL_DestroyTexture(t);
	}
	return good ? path : NULL;
}

static bool plays(zy_app *app, zy_codec codec, int w, int h, int fps, unsigned flags)
{
	const char *facts = getenv("ZY_FACTS");
	SDL_RWops *there;

	if (!facts || !*facts) {
		/* A computer with no handheld to be: no limit but its own */
		if (!(there = SDL_RWFromFile(FACTS_DEFAULT, "r"))) return true;
		SDL_RWclose(there);
		facts = FACTS_DEFAULT;
	}
	if (!zyv__facts_measured(facts) && !(facts = measured(app, facts))) return false;
	return zyv__facts_can(facts, codec, w, h, fps, (flags & ZY_VIDEO_LOW_DELAY) != 0);
}

static bool sensible(zy_codec codec, int w, int h)
{
	return codec >= 0 && codec < ZY_CODECS && w > 0 && h > 0 && w <= ZYV_SIDE && h <= ZYV_SIDE;
}

bool zy_video_can(zy_app *app, zy_codec codec, int w, int h, int fps, unsigned flags)
{
	return app && sensible(codec, w, h) && fps > 0 && plays(app, codec, w, h, fps, flags);
}

zy_video *zy_video_open(zy_app *app, zy_codec codec, int w, int h, unsigned flags)
{
	zy_video *v = NULL;

	if (!app || !zy_renderer(app)) zyv__no("video needs the app's renderer (and not ZY_OWN_GL)");
	else if (!sensible(codec, w, h)) zyv__no("no codec, or no size from 1 to %d a side", ZYV_SIDE);
	else if (g_open >= OPEN_MOST) zyv__no("%d videos are open, the most at once", OPEN_MOST);
	else if (!plays(app, codec, w, h, 0, flags)) zyv__no("this handheld does not play that (zy_video_can)");
	else if (!(v = calloc(1, sizeof *v))) zyv__no("no memory for a video");
	if (!v) return NULL;
	if (!(v->decoder = zyv__open(codec, w, h, (flags & ZY_VIDEO_LOW_DELAY) != 0))) {
		free(v);
		return NULL;
	}
	v->renderer = zy_renderer(app);
	g_open++;
	return v;
}

bool zy_video_put(zy_video *v, const void *unit, size_t bytes, long long pts)
{
	if (!v) return zyv__no("no video");
	return zyv__put(v->decoder, unit, bytes, pts);
}

const zy_picture *zy_video_take(zy_video *v)
{
	SDL_Texture *t;
	zyv_frame f;
	int w, h;

	if (!v || !zyv__take(v->decoder, &f)) return NULL;
	/* A picture of another size has a new texture. The old one stays until
	 * the new one is filled: the app may still draw the picture it has, and
	 * goes on with it where this one fails. */
	t = v->texture;
	if (t && (SDL_QueryTexture(t, NULL, NULL, &w, &h) != 0 || w != f.w || h != f.h)) t = NULL;
	if (!t && (t = SDL_CreateTexture(v->renderer, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, f.w, f.h)))
		SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
	if (!t || SDL_UpdateYUVTexture(t, NULL, f.plane[0], f.pitch[0], f.plane[1], f.pitch[1], f.plane[2], f.pitch[2]) != 0) {
		zyv__no("the picture is no texture: %s", SDL_GetError());
		if (t && t != v->texture) SDL_DestroyTexture(t);
		return NULL;
	}
	if (t != v->texture) {
		if (v->texture) SDL_DestroyTexture(v->texture);
		v->texture = t;
	}
	/* SDL has one rule for every such texture, read as it is drawn */
	SDL_SetYUVConversionMode(f.full ? SDL_YUV_CONVERSION_JPEG : f.bt709 ? SDL_YUV_CONVERSION_BT709 : SDL_YUV_CONVERSION_BT601);
	v->picture.texture = v->texture;
	v->picture.w = f.w;
	v->picture.h = f.h;
	v->picture.pixel_w = f.pixel_w;
	v->picture.pts = f.pts;
	return &v->picture;
}

void zy_video_close(zy_video *v)
{
	if (!v) return;
	if (v->texture) SDL_DestroyTexture(v->texture);
	zyv__close(v->decoder);
	free(v);
	g_open--;
}

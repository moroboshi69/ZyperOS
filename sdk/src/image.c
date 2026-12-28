/* SPDX-License-Identifier: MIT */
/* Pictures as an app has them: a texture made from a file's pixels
 * (decode.c reads the PNG, the JPEG or the BMP and makes it no larger than
 * was asked), drawn into a box in units, smooth or with each pixel sharp.
 *
 * A picture is opened in two ways. zy_image_open and zy_image_open_file
 * return it, and take as long as its decoding takes: tens of milliseconds
 * for a book's picture on a handheld, several frames. zy_image_start and
 * zy_image_start_file return at once with a number, and the picture comes
 * as the event ZY_EV_IMAGE on a later round of the app's loop, so no frame
 * waits for it.
 *
 * What is done where. The header's rule stands: one thread, the app's,
 * calls this library and SDL. A picture started is decoded to pixels on one
 * thread of the library's own, which reads the file or the bytes (its own
 * copy of them) and runs the decoder, and touches nothing else: not SDL,
 * not the renderer, not the app. The decoder keeps its numbers a thread
 * (decode.c), and so does zy_error (app.c), so a picture opened the first
 * way meanwhile is not disturbed. The texture is made on the app's thread,
 * in zy_image_take, from the pixels the thread left: a few milliseconds
 * for a page's picture, the part SDL does not let leave that thread.
 *
 * One picture is decoded at a time, in the order they were started, so the
 * decoder's memory is what one picture needs, as for the first way; and
 * LATER_MOST may wait, be at work or be decoded and not yet taken. A
 * picture that is refused (damaged, too large, not there) is refused as
 * the first way refuses it, by the same decoder, and comes as its event
 * all the same: zy_image_take then says NULL, and zy_error why. */
#include "internal.h"

#include <SDL.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* decode.c's own limit of a side: none is asked for over it */
#define SIDE_MOST 8192

struct zy_image {
	zy_app          *app;
	struct zy_image *next;
	SDL_Texture     *tex;
	int              w, h;
	bool             opaque;   /* every pixel solid: put with no blending */
};

/* The most a side may be: what was asked, and what the renderer takes as a
 * texture whatever was asked */
static int most_of(zy_app *app, int asked)
{
	SDL_RendererInfo info;
	int most = asked > 0 && asked < SIDE_MOST ? asked : SIDE_MOST;

	if (SDL_GetRendererInfo(app->renderer, &info) == 0) {
		if (info.max_texture_width > 0 && most > info.max_texture_width) most = info.max_texture_width;
		if (info.max_texture_height > 0 && most > info.max_texture_height) most = info.max_texture_height;
	}
	return most;
}

static zy_image *made(zy_app *app, unsigned char *px, int w, int h, bool opaque)
{
	const Uint64 t0 = SDL_GetPerformanceCounter();
	zy_image *image;
	bool given;

	if (!px) return NULL;
	image = calloc(1, sizeof *image);
	if (image) image->tex = SDL_CreateTexture(app->renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
	given = image && image->tex && SDL_UpdateTexture(image->tex, NULL, px, w * 4) == 0;
	/* For ZY_DEBUG's line of what a frame cost */
	app->cost.uploads++;
	app->cost.uploading += SDL_GetPerformanceCounter() - t0;
	if (!given) {
		zy__fail("no texture for a picture of %d x %d pixels: %s", w, h, image ? SDL_GetError() : "no memory");
		if (image && image->tex) SDL_DestroyTexture(image->tex);
		free(image);
		free(px);
		return NULL;
	}
	free(px);
	image->opaque = opaque;
	image->app = app;
	image->w = w;
	image->h = h;
	image->next = app->images;
	app->images = image;
	return image;
}

zy_image *zy_image_open(zy_app *app, const void *bytes, size_t n, int most_side_px)
{
	unsigned char *px;
	bool opaque;
	int w, h;

	if (!zy__can_draw(app, "zy_image_open")) return NULL;
	px = zy__image_pixels(bytes, n, most_of(app, most_side_px), &w, &h, &opaque);
	return made(app, px, w, h, opaque);
}

zy_image *zy_image_open_file(zy_app *app, const char *file, int most_side_px)
{
	unsigned char *px;
	char path[1024];
	bool opaque;
	FILE *from;
	int w, h;

	if (!zy__can_draw(app, "zy_image_open_file") || !zy__app_file(app, file, path, sizeof path, "zy_image_open_file")) return NULL;
	if (!(from = fopen(path, "rb"))) {
		zy__refuse("zy_image_open_file: no picture at %s", path);
		return NULL;
	}
	px = zy__image_file_pixels(from, most_of(app, most_side_px), &w, &h, &opaque);
	fclose(from);
	return made(app, px, w, h, opaque);
}

/* ---- A picture opened without stalling a frame ---- */

#define LATER_MOST 8

enum { LATER_FREE, LATER_WAITS, LATER_AT_WORK, LATER_DONE, LATER_SAID, LATER_GIVEN };

struct later {
	unsigned id;
	int      state;
	bool     cancelled;       /* while at work: what it comes to is thrown away */
	void    *bytes;           /* the picture's bytes, the library's own copy; or... */
	size_t   n;
	char     path[1024];      /* ...its file */
	int      most;
	unsigned char *px;        /* decoded: its pixels, or NULL with `why` */
	int      w, h;
	bool     opaque;
	char     why[256];
};

struct zy_later {
	pthread_t       thread;
	bool            started, stop;
	pthread_mutex_t lock;
	pthread_cond_t  wake;
	struct later    job[LATER_MOST];
	unsigned        next;
};

static void later_free(struct later *j)
{
	free(j->bytes);
	free(j->px);
	memset(j, 0, sizeof *j);
}

/* The job started longest ago that is in `state`, or NULL */
static struct later *later_oldest(struct zy_later *l, int state)
{
	struct later *old = NULL;
	int i;

	for (i = 0; i < LATER_MOST; i++)
		if (l->job[i].state == state && (!old || (int)(l->job[i].id - old->id) < 0)) old = &l->job[i];
	return old;
}

/* The library's thread: a picture at a time, to pixels. Nothing of SDL's
 * and nothing of the app's is touched here. */
static void *later_run(void *arg)
{
	struct zy_later *l = arg;
	struct later *j;

	pthread_mutex_lock(&l->lock);
	while (!l->stop) {
		unsigned char *px = NULL;
		char why[sizeof j->why] = "";
		int w = 0, h = 0;
		bool opaque = false;
		FILE *from;

		if (!(j = later_oldest(l, LATER_WAITS))) {
			pthread_cond_wait(&l->wake, &l->lock);
			continue;
		}
		j->state = LATER_AT_WORK;
		/* What it reads is its own while it is at work: the lock is for
		 * the list, not for the decoding */
		pthread_mutex_unlock(&l->lock);
		zy__fail_clear();
		if (j->bytes) {
			px = zy__image_pixels(j->bytes, j->n, j->most, &w, &h, &opaque);
		} else if ((from = fopen(j->path, "rb")) != NULL) {
			px = zy__image_file_pixels(from, j->most, &w, &h, &opaque);
			fclose(from);
		} else {
			zy__refuse("no picture at %s", j->path);
		}
		if (!px) snprintf(why, sizeof why, "%s", zy_error()[0] ? zy_error() : "the picture could not be opened");
		pthread_mutex_lock(&l->lock);
		free(j->bytes);
		j->bytes = NULL;
		if (j->cancelled) {
			free(px);
			later_free(j);
			continue;
		}
		j->px = px;
		j->w = w;
		j->h = h;
		j->opaque = opaque;
		memcpy(j->why, why, sizeof why);
		j->state = LATER_DONE;
	}
	pthread_mutex_unlock(&l->lock);
	return NULL;
}

/* A place for one more, the thread started the first time: its number, or
 * 0 with zy_error set. `bytes` is the library's to free from here. */
static unsigned later_start(zy_app *app, void *bytes, size_t n, const char *path, int most, const char *doing)
{
	struct zy_later *l = app->later;
	unsigned id = 0;
	int i;

	if (!l) {
		if (!(l = app->later = calloc(1, sizeof *l))) {
			zy__fail("%s: no memory", doing);
			free(bytes);
			return 0;
		}
		pthread_mutex_init(&l->lock, NULL);
		pthread_cond_init(&l->wake, NULL);
	}
	pthread_mutex_lock(&l->lock);
	for (i = 0; i < LATER_MOST && l->job[i].state != LATER_FREE; i++) {}
	if (i < LATER_MOST && !l->started) l->started = pthread_create(&l->thread, NULL, later_run, l) == 0;
	if (i < LATER_MOST && l->started) {
		struct later *j = &l->job[i];

		id = ++l->next ? l->next : ++l->next;
		j->id = id;
		j->bytes = bytes;
		j->n = n;
		j->most = most;
		if (path) snprintf(j->path, sizeof j->path, "%s", path);
		j->state = LATER_WAITS;
		pthread_cond_signal(&l->wake);
	}
	pthread_mutex_unlock(&l->lock);
	if (id) return id;
	free(bytes);
	if (i == LATER_MOST) zy__refuse("%s: %d pictures are started and not taken yet: take one, or cancel one", doing, LATER_MOST);
	else zy__fail("%s: no thread to decode on", doing);
	return 0;
}

unsigned zy_image_start(zy_app *app, const void *bytes, size_t n, int most_side_px)
{
	void *own;

	if (!zy__can_draw(app, "zy_image_start")) return 0;
	if (!bytes || !n) {
		zy__refuse("zy_image_start: a picture of no bytes");
		return 0;
	}
	/* The app's bytes are the app's again as this returns */
	if (!(own = malloc(n))) {
		zy__fail("zy_image_start: no memory for a picture's %zu bytes", n);
		return 0;
	}
	memcpy(own, bytes, n);
	return later_start(app, own, n, NULL, most_of(app, most_side_px), "zy_image_start");
}

unsigned zy_image_start_file(zy_app *app, const char *file, int most_side_px)
{
	char path[1024];

	if (!zy__can_draw(app, "zy_image_start_file") || !zy__app_file(app, file, path, sizeof path, "zy_image_start_file")) return 0;
	return later_start(app, NULL, 0, path, most_of(app, most_side_px), "zy_image_start_file");
}

bool zy__image_tick(zy_app *app)
{
	struct zy_later *l = app->later;
	struct later *j;

	/* A question or the keyboard is open: the picture is the app's, after it */
	if (!l || app->modals) return false;
	pthread_mutex_lock(&l->lock);
	if ((j = later_oldest(l, LATER_DONE))) j->state = LATER_SAID;
	pthread_mutex_unlock(&l->lock);
	return j != NULL;
}

unsigned zy__image_said(zy_app *app)
{
	struct zy_later *l = app->later;
	struct later *j;
	unsigned id = 0;

	if (!l) return 0;
	pthread_mutex_lock(&l->lock);
	if ((j = later_oldest(l, LATER_SAID))) {
		j->state = LATER_GIVEN;
		id = j->id;
	}
	pthread_mutex_unlock(&l->lock);
	return id;
}

/* The job `id`, with the list's lock held; NULL for none */
static struct later *later_of(struct zy_later *l, unsigned id)
{
	int i;

	for (i = 0; id && i < LATER_MOST; i++)
		if (l->job[i].state != LATER_FREE && l->job[i].id == id) return &l->job[i];
	return NULL;
}

zy_image *zy_image_take(zy_app *app, unsigned id)
{
	struct zy_later *l = app ? app->later : NULL;
	unsigned char *px = NULL;
	char why[sizeof ((struct later *)0)->why] = "";
	int w = 0, h = 0, state = LATER_FREE;
	bool opaque = false;
	struct later *j;

	if (!zy__can_draw(app, "zy_image_take")) return NULL;
	if (l) {
		pthread_mutex_lock(&l->lock);
		if ((j = later_of(l, id))) {
			state = j->state;
			if (state >= LATER_DONE) {
				px = j->px;
				j->px = NULL;
				w = j->w;
				h = j->h;
				opaque = j->opaque;
				memcpy(why, j->why, sizeof why);
				later_free(j);
			}
		}
		pthread_mutex_unlock(&l->lock);
	}
	if (state == LATER_FREE) {
		zy__refuse("zy_image_take: no picture was started with the number %u, or it was taken or cancelled", id);
		return NULL;
	}
	if (state < LATER_DONE) {
		zy__refuse("zy_image_take: the picture %u is not decoded yet: its ZY_EV_IMAGE has not come", id);
		return NULL;
	}
	if (!px) {
		/* As the decoder said it, on its thread */
		zy__refuse("%s", why);
		return NULL;
	}
	/* The texture is made here, on the app's thread */
	return made(app, px, w, h, opaque);
}

void zy_image_cancel(zy_app *app, unsigned id)
{
	struct zy_later *l = app ? app->later : NULL;
	struct later *j;

	if (!l) return;
	pthread_mutex_lock(&l->lock);
	if ((j = later_of(l, id))) {
		/* One at work is decoded to its end and thrown away there */
		if (j->state == LATER_AT_WORK) j->cancelled = true;
		else later_free(j);
	}
	pthread_mutex_unlock(&l->lock);
}

/* The thread ended and every picture it had or was to have freed: the one
 * at work is decoded to its end first */
static void later_close(zy_app *app)
{
	struct zy_later *l = app->later;
	int i;

	if (!l) return;
	pthread_mutex_lock(&l->lock);
	l->stop = true;
	pthread_cond_signal(&l->wake);
	pthread_mutex_unlock(&l->lock);
	if (l->started) pthread_join(l->thread, NULL);
	for (i = 0; i < LATER_MOST; i++) later_free(&l->job[i]);
	pthread_mutex_destroy(&l->lock);
	pthread_cond_destroy(&l->wake);
	free(l);
	app->later = NULL;
}

bool zy_image_probe(zy_app *app, const char *file, int *w, int *h)
{
	char path[1024];
	int pw = 0, ph = 0;
	FILE *from;
	bool ok;

	if (w) *w = 0;
	if (h) *h = 0;
	if (!app || !zy__app_file(app, file, path, sizeof path, "zy_image_probe")) return false;
	if (!(from = fopen(path, "rb"))) {
		zy__refuse("zy_image_probe: no picture at %s", path);
		return false;
	}
	ok = zy__image_file_size(from, &pw, &ph);
	fclose(from);
	if (!ok) {
		zy__refuse("zy_image_probe: %s is not a PNG, a JPEG or a BMP picture that can be read", path);
		return false;
	}
	if (w) *w = pw;
	if (h) *h = ph;
	return true;
}

bool zy_image_probe_bytes(zy_app *app, const void *bytes, size_t n, int *w, int *h)
{
	int pw = 0, ph = 0;

	if (w) *w = 0;
	if (h) *h = 0;
	if (!app) return false;
	if (!zy__image_bytes_size(bytes, n, &pw, &ph)) {
		zy__refuse("zy_image_probe_bytes: not a PNG, a JPEG or a BMP picture that can be read");
		return false;
	}
	if (w) *w = pw;
	if (h) *h = ph;
	return true;
}

bool zy_image_size(zy_image *image, int *w, int *h)
{
	if (w) *w = image ? image->w : 0;
	if (h) *h = image ? image->h : 0;
	return image != NULL;
}

void zy_image_draw(zy_image *image, int x, int y, int w, int h, unsigned flags)
{
	const struct zy_pose *p;
	SDL_FRect to;
	zy_app *app;
	float x0, y0, a;

	if (!image || w <= 0 || h <= 0) return;
	app = image->app;
	p = &app->pose;
	a = 255.0f * p->alpha;
	if (a <= 0) return;
	/* Its edges on whole pixels, as a box's are */
	x0 = (float)zy_px(app, x);
	y0 = (float)zy_px(app, y);
	to.x = x0 * p->k + p->ox;
	to.y = y0 * p->k + p->oy;
	to.w = ((float)zy_px(app, x + w) - x0) * p->k;
	to.h = ((float)zy_px(app, y + h) - y0) * p->k;
	SDL_SetTextureScaleMode(image->tex, flags & ZY_IMAGE_NEAREST ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
	SDL_SetTextureBlendMode(image->tex, image->opaque && a >= 255 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
	SDL_SetTextureAlphaMod(image->tex, (Uint8)(a >= 255 ? 255 : a + 0.5f));
	SDL_RenderCopyF(app->renderer, image->tex, NULL, &to);
}

void zy_image_draw_round(zy_image *image, int x, int y, int w, int h, int radius, unsigned flags)
{
	const zy_color white = { 255, 255, 255, 255 };
	zy_app *app;
	float x0, y0;

	if (!image || w <= 0 || h <= 0) return;
	if (radius <= 0) {
		zy_image_draw(image, x, y, w, h, flags);
		return;
	}
	app = image->app;
	if (app->pose.alpha <= 0) return;
	x0 = (float)zy_px(app, x);
	y0 = (float)zy_px(app, y);
	SDL_SetTextureScaleMode(image->tex, flags & ZY_IMAGE_NEAREST ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
	/* Its round corners are drawn over what is under them */
	SDL_SetTextureBlendMode(image->tex, SDL_BLENDMODE_BLEND);
	SDL_SetTextureAlphaMod(image->tex, 255);
	zy__round_tex(app, image->tex, x0, y0, (float)zy_px(app, x + w) - x0, (float)zy_px(app, y + h) - y0,
	              zy__pxf(app, (float)radius), white);
}

void zy_image_close(zy_image *image)
{
	zy_image **at;

	if (!image) return;
	for (at = &image->app->images; *at; at = &(*at)->next) {
		if (*at != image) continue;
		*at = image->next;
		break;
	}
	SDL_DestroyTexture(image->tex);
	free(image);
}

void zy__images_close(zy_app *app)
{
	later_close(app);
	while (app->images) zy_image_close(app->images);
}

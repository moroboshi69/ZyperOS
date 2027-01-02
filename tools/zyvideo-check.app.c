/* SPDX-License-Identifier: GPL-3.0-only */
/* libzyvideo as an app has it, with no window (tools/zyvideo-check.sh): what
 * a handheld says it plays, how many are open, and each picture as a texture
 * of the app's renderer, drawn and read back.
 *
 *   zyvideo-check-app STREAMS FACTS
 *
 * STREAMS is tools/zyvideo; FACTS a handheld's facts with video lines of
 * the check's own, h264 160 120 30 and h264 160 120 60 low-delay. No
 * sanitizer here: SDL is in this program (tools/zyvideo-check.c has them). */
#include <zyper/video.h>

#include <SDL.h>

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fails;

static void row(bool good, const char *what)
{
	printf("  %s %s\n", good ? "ok  " : "FAIL", what);
	if (!good) g_fails++;
}

/* SDL's own, with a renderer that has no room for one more video texture
 * while g_no_room says so */
static bool g_no_room;

SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, Uint32 format, int access, int w, int h)
{
	SDL_Texture *(*real)(SDL_Renderer *, Uint32, int, int, int);

	if (g_no_room && format == SDL_PIXELFORMAT_IYUV) {
		SDL_SetError("no room");
		return NULL;
	}
	*(void **)&real = dlsym(RTLD_NEXT, "SDL_CreateTexture");
	return real(r, format, access, w, h);
}

static uint8_t g_data[1 << 16];
static size_t  g_at[32];
static int     g_n;

static void load(const char *dir, const char *name)
{
	const bool hevc = strstr(name, "hevc") != NULL;
	char path[600];
	size_t bytes, i;
	FILE *in;

	snprintf(path, sizeof path, "%s/%s", dir, name);
	if (!(in = fopen(path, "rb"))) {
		fprintf(stderr, "zyvideo-check-app: %s cannot be read\n", path);
		exit(2);
	}
	bytes = fread(g_data, 1, sizeof g_data, in);
	fclose(in);
	for (i = g_n = 0; i + 4 < bytes && g_n < 31; i++) {
		const uint8_t *p = g_data + i;

		if (p[0] == 0 && p[1] == 0 && p[2] == 1 && (hevc ? ((p[3] >> 1) & 0x3f) == 35 : (p[3] & 0x1f) == 9))
			g_at[g_n++] = i && !p[-1] ? i - 1 : i;
	}
	g_at[g_n] = bytes;
}

static bool put(zy_video *v, int i)
{
	return zy_video_put(v, g_data + g_at[i], g_at[i + 1] - g_at[i], i);
}

/* A gray of the picture `n`, black at 16 and white at 235, as the screen
 * has it */
static bool drawn(zy_app *app, const zy_picture *p, int n)
{
	const int want = (40 + 6 * n - 16) * 255 / 219;
	SDL_Renderer *r = zy_renderer(app);
	const SDL_Rect at = { 0, 0, 160, 120 }, one = { 6, 6, 1, 1 };
	uint8_t rgb[4] = { 0 };

	SDL_SetRenderDrawColor(r, 200, 0, 0, 255);
	SDL_RenderClear(r);
	if (SDL_RenderCopy(r, p->texture, NULL, &at) != 0 || SDL_RenderReadPixels(r, &one, SDL_PIXELFORMAT_RGB24, rgb, 4) != 0)
		return false;
	return abs(rgb[0] - want) <= 4 && abs(rgb[1] - want) <= 4 && abs(rgb[2] - want) <= 4;
}

static void pictures(zy_app *app, const char *dir, const char *name, zy_codec codec)
{
	zy_video *v = zy_video_open(app, codec, 160, 120, ZY_VIDEO_LOW_DELAY);
	const zy_picture *first = NULL;
	struct SDL_Texture *texture = NULL;
	char say[160];
	int i, good = 0;

	load(dir, name);
	for (i = 0; v && i < g_n; i++) {
		const zy_picture *p = put(v, i) ? zy_video_take(v) : NULL;

		if (!i && p) first = p, texture = p->texture;
		if (p && p == first && p->texture == texture && p->w == 160 && p->h == 120 && p->pts == i && drawn(app, p, i) &&
		    !zy_video_take(v) && drawn(app, first, i))
			good++;
	}
	snprintf(say, sizeof say, "%s: each of %d pictures is the app's texture, drawn in its own gray, and stays until the next (%d)", name,
	         g_n, good);
	row(v && g_n == 24 && good == g_n, say);
	zy_video_close(v);
}

/* A stream that changes its size: the picture the app has stays its own,
 * drawn as before, where the new size's texture cannot be made */
static void sizes(zy_app *app, const char *dir)
{
	zy_video *v = zy_video_open(app, ZY_CODEC_H264, 320, 240, ZY_VIDEO_LOW_DELAY);
	const zy_picture *held, *next;
	bool kept, went;

	load(dir, "low.h264");
	held = v && put(v, 0) ? zy_video_take(v) : NULL;
	load(dir, "large.h264");
	g_no_room = true;
	next = held && put(v, 0) ? zy_video_take(v) : held;
	g_no_room = false;
	kept = held && !next && strstr(zy_video_error(), "no room") && held->w == 160 && drawn(app, held, 0);
	next = held && put(v, 1) ? zy_video_take(v) : NULL;
	went = next && next->w == 320 && next->h == 240 && drawn(app, next, 1);
	row(kept, "a picture of a new size with no room for its texture: refused, and the one before it is still there to draw");
	row(went, "...and the next one comes in its own size");
	zy_video_close(v);
}

/* ZY_FACTS has no `video` line, and ZY_CACHE_DIR is the caller's: `first`
 * measures with ZY_VIDEO_FILM, `again` has no film and the cache of `first` */
static int measures(const char *which)
{
	const zy_config config = { .api = 1, .title = "Video check" };
	const bool again = !strcmp(which, "again"), none = !strcmp(which, "none");
	Uint32 begun;
	zy_app *app;
	zy_video *v;
	bool can;

	if (!(app = zy_open(&config))) return 2;
	begun = SDL_GetTicks();
	can = zy_video_can(app, ZY_CODEC_H264, 640, 480, 30, ZY_VIDEO_LOW_DELAY);
	if (none) row(!can, "a handheld with no `video` line and no film to measure itself with says no");
	else row(can, again ? "...and the next start has the answer with no film" : "a handheld with no `video` line measures itself, and says yes");
	if (again) row(SDL_GetTicks() - begun < 500, "...at once");
	row(!zy_video_can(app, ZY_CODEC_H264, 1280, 720, 30, ZY_VIDEO_LOW_DELAY) && !zy_video_can(app, ZY_CODEC_HEVC, 640, 480, 30, ZY_VIDEO_LOW_DELAY),
	    "...and no to what it did not measure");
	v = zy_video_open(app, ZY_CODEC_H264, 640, 480, ZY_VIDEO_LOW_DELAY);
	row((v != NULL) == can, can ? "...and the video opens" : "...and no video opens");
	zy_video_close(v);
	zy_close(app);
	return g_fails != 0;
}

int main(int argc, char **argv)
{
	const zy_config config = { .api = 1, .title = "Video check" };
	zy_video *one, *two, *three;
	zy_app *app;

	if (argc == 3 && !strcmp(argv[1], "measure")) return measures(argv[2]);
	if (argc < 3) return 2;
	unsetenv("ZY_FACTS");
	if (!(app = zy_open(&config))) {
		fprintf(stderr, "zyvideo-check-app: no app: %s\n", zy_error());
		return 2;
	}
	row(zy_video_can(app, ZY_CODEC_H264, 1920, 1080, 60, 0) && zy_video_can(app, ZY_CODEC_HEVC, 640, 480, 60, ZY_VIDEO_LOW_DELAY),
	    "a computer that is no handheld says yes");
	row(!zy_video_can(NULL, ZY_CODEC_H264, 160, 120, 30, 0) && !zy_video_can(app, ZY_CODECS, 160, 120, 30, 0) &&
	        !zy_video_can(app, (zy_codec)-1, 160, 120, 30, 0) && !zy_video_can(app, ZY_CODEC_H264, 0, 120, 30, 0) &&
	        !zy_video_can(app, ZY_CODEC_H264, 160, 5000, 30, 0) && !zy_video_can(app, ZY_CODEC_H264, 160, 120, 0, 0),
	    "no app, no codec, no size or no rate is a no");
	pictures(app, argv[1], "low.h264", ZY_CODEC_H264);
	pictures(app, argv[1], "low.hevc", ZY_CODEC_HEVC);
	pictures(app, argv[1], "ten.hevc", ZY_CODEC_HEVC);

	sizes(app, argv[1]);

	one = zy_video_open(app, ZY_CODEC_H264, 160, 120, 0);
	two = zy_video_open(app, ZY_CODEC_HEVC, 160, 120, 0);
	three = zy_video_open(app, ZY_CODEC_H264, 160, 120, 0);
	row(one && two && !three && strstr(zy_video_error(), "2 videos"), "two are open at once and a third is refused in words");
	zy_video_close(two);
	two = zy_video_open(app, ZY_CODEC_H264, 160, 120, 0);
	row(two != NULL, "...and one more opens once one is closed");
	zy_video_close(one);
	zy_video_close(two);
	zy_video_close(NULL);
	row(!zy_video_open(NULL, ZY_CODEC_H264, 160, 120, 0) && *zy_video_error() && !zy_video_put(NULL, g_data, 4, 0) &&
	        !zy_video_take(NULL),
	    "no app and no video are refused, never a crash");

	/* A handheld: what its facts say and nothing else */
	setenv("ZY_FACTS", argv[2], 1);
	row(zy_video_can(app, ZY_CODEC_H264, 160, 120, 30, 0) && !zy_video_can(app, ZY_CODEC_H264, 160, 120, 60, 0) &&
	        zy_video_can(app, ZY_CODEC_H264, 160, 120, 60, ZY_VIDEO_LOW_DELAY) &&
	        !zy_video_can(app, ZY_CODEC_H264, 320, 240, 30, 0) && !zy_video_can(app, ZY_CODEC_HEVC, 160, 120, 30, 0),
	    "a handheld says yes to what its facts have measured, for each way to open it, and to nothing more");
	one = zy_video_open(app, ZY_CODEC_HEVC, 160, 120, 0);
	row(!one && strstr(zy_video_error(), "zy_video_can"), "...and opens no codec they do not name");
	one = zy_video_open(app, ZY_CODEC_H264, 160, 120, 0);
	row(one != NULL, "...and one they do");
	zy_video_close(one);
	zy_close(app);
	return g_fails != 0;
}

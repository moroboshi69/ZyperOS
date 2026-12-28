/* SPDX-License-Identifier: MIT */
/* Video: one short clip with zyper/video.h, played round and round.
 *
 *   A   plays, or pauses
 *   X   Details: Start Over
 *
 * What it shows:
 *
 * - Ask before you open. zy_video_can says whether this handheld plays a
 *   size at a rate, measured on it and never guessed. This clip has one
 *   size, so a no is said in words; an app that can choose asks for a
 *   smaller one.
 * - One picture a unit. A unit is all of one picture, and with
 *   ZY_VIDEO_LOW_DELAY its picture is out as soon as it is in. A file has
 *   no need of that, and a game that comes over the network has: the calls
 *   are the same, so this example makes them the way that app does.
 * - The clip's own clock. A picture is put when its time has come, by
 *   zy_time, and the last one stays on the screen between two of them, so
 *   it plays at its rate whatever the panel's is.
 *
 * A clip this small decodes in a part of a frame, on the app's own thread.
 * A larger one belongs on a thread of its own (docs/video.md): zy_video_put
 * there, and everything else here. */
#include <zyper/tokens.h>
#include <zyper/video.h>
#include <zyper/zyper.h>

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>

/* The clip, as make-clip.py makes it */
#define CLIP_W   320
#define CLIP_H   240
#define CLIP_FPS 30
#define UNITS    160
/* The most the clip's clock moves in one frame. More is a stop of the
 * whole app (the system's menu), which the clip does not run through. */
#define STEP_MS  100

/* Whether it can play, and what the screen says where it cannot */
enum { PLAYS, NOT_HERE, NOT_READ };

struct player {
	unsigned char    *data;
	size_t            at[UNITS + 1];   /* where each unit begins, and the end */
	int               units;
	zy_video         *video;
	const zy_picture *shown;           /* the newest picture: the library's own */
	unsigned          ms;              /* how far the clip has played */
	unsigned          put;             /* how many units it was given */
	bool              paused;
	int               cannot;          /* PLAYS, or why not */
};

/* The clip out of the app's pack, cut into its units: each begins with a
 * delimiter, a start code (00 00 01) and the byte 09 */
static bool clip_read(zy_app *app, struct player *p)
{
	char path[1024];
	size_t i, bytes = 0;
	long size;
	FILE *f;

	snprintf(path, sizeof path, "%s/data/clip.h264", zy_dir(app, ZY_DIR_APP));
	if (!(f = fopen(path, "rb"))) return false;
	if (fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 && (p->data = malloc((size_t)size)))
		bytes = fread(p->data, 1, (size_t)size, f);
	fclose(f);
	for (i = 0; i + 3 < bytes && p->units < UNITS; i++) {
		const unsigned char *d = p->data + i;

		/* A start code may have one zero more in front, which is its own */
		if (d[0] == 0 && d[1] == 0 && d[2] == 1 && d[3] == 9) p->at[p->units++] = i && !d[-1] ? i - 1 : i;
	}
	p->at[p->units] = bytes;
	return p->units > 0;
}

static void start(zy_app *app, struct player *p)
{
	if (!clip_read(app, p)) p->cannot = NOT_READ;
	else if (!zy_video_can(app, ZY_CODEC_H264, CLIP_W, CLIP_H, CLIP_FPS, ZY_VIDEO_LOW_DELAY)) p->cannot = NOT_HERE;
	else if (!(p->video = zy_video_open(app, ZY_CODEC_H264, CLIP_W, CLIP_H, ZY_VIDEO_LOW_DELAY))) {
		fprintf(stderr, "video: %s\n", zy_video_error());
		p->cannot = NOT_READ;
	}
}

/* The clip `ms` further: every unit whose time has come goes in, and the
 * picture that comes out is the one to show. The clip begins with a key
 * picture, so it goes round, and starts over, with nothing else to do. */
static void play(struct player *p, unsigned ms)
{
	const zy_picture *got;

	p->ms += ms;
	while (p->put <= p->ms * CLIP_FPS / 1000) {
		const unsigned u = p->put++ % (unsigned)p->units;

		/* False: broken, or it needs a unit that is missing. An app on the
		 * network asks its sender for a key picture here; the clip has one
		 * on its way. */
		if (!zy_video_put(p->video, p->data + p->at[u], p->at[u + 1] - p->at[u], u))
			fprintf(stderr, "video: unit %u: %s\n", u, zy_video_error());
	}
	if ((got = zy_video_take(p->video))) p->shown = got;
}

/* The picture as large as the box lets it be, in its own shape. The box is
 * in units, as every place on the screen; SDL draws in pixels. */
static void picture(zy_app *app, const zy_picture *p, int x, int y, int w, int h)
{
	const float scale = zy_screen_of(app)->scale, pw = (float)p->w * p->pixel_w, ph = (float)p->h;
	const float fit = (float)w / pw < (float)h / ph ? (float)w / pw : (float)h / ph;
	const SDL_FRect to = {
		((float)x + ((float)w - pw * fit) / 2) * scale, ((float)y + ((float)h - ph * fit) / 2) * scale, pw * fit * scale, ph * fit * scale,
	};

	SDL_RenderCopyF(zy_renderer(app), p->texture, NULL, &to);
}

static void draw(zy_app *app, const struct player *p)
{
	const zy_theme *t = zy_theme_of(app);
	const int w = zy_screen_of(app)->units_w, room = w - 2 * ZY_MARGIN, top = ZY_SPACE_5 + ZY_LINE_TITLE + ZY_SECTION;
	const zy_hint keys[] = { { ZY_A, p->paused ? zy_tr(app, "play") : zy_tr(app, "pause") }, { ZY_X, zy_details_word(app) } };
	const char *title = p->paused ? zy_tr(app, "paused") : zy_tr(app, "title");
	int tw, foot;

	SDL_SetRenderDrawColor(zy_renderer(app), t->ground.r, t->ground.g, t->ground.b, 255);
	SDL_RenderClear(zy_renderer(app));
	zy_statusbar(app);
	zy_text_size(app, ZY_TEXT_TITLE, title, &tw, NULL);
	zy_text(app, ZY_TEXT_TITLE, (w - tw) / 2, ZY_SPACE_5, t->text, title);
	if (p->cannot) {
		const char *says = p->cannot == NOT_HERE ? zy_tr(app, "not.here") : zy_tr(app, "not.read");

		zy_text_box(app, ZY_TEXT_MENU, ZY_MARGIN, top, room, ZY_TEXT_LEFT, t->text, says);
		return;
	}
	foot = zy_legend(app, keys, 2) - ZY_FOOT_GAP;
	/* How far the clip is, under the picture */
	zy_fill_round(app, ZY_MARGIN, foot - ZY_BAR, room, ZY_BAR, ZY_BAR / 2, t->track);
	tw = (int)((p->put ? (p->put - 1) % (unsigned)p->units : 0) * (unsigned)(room - ZY_BAR) / (unsigned)p->units);
	zy_fill_round(app, ZY_MARGIN, foot - ZY_BAR, ZY_BAR + tw, ZY_BAR, ZY_BAR / 2, t->accent);
	if (p->shown) picture(app, p->shown, ZY_MARGIN, top, room, foot - ZY_BAR - ZY_SECTION - top);
}

static void details(zy_app *app, struct player *p)
{
	const char *const rows[] = { zy_tr(app, "again") };
	const zy_details_menu menu = { .heading = zy_tr(app, "title"), .rows = rows, .n = 1, .note = zy_tr(app, "about") };

	if (zy_details(app, &menu) != 0) return;
	p->ms = p->put = 0;
	p->paused = false;
}

int main(int argc, char **argv)
{
	const zy_config config = { .api = 1, .title = "Video" };
	zy_app *app = zy_open(&config);
	struct player p = { 0 };
	bool running = true, asked_details = false;
	unsigned last, now;
	zy_event ev;

	(void)argc;
	(void)argv;
	if (!app) return 1;
	start(app, &p);
	last = zy_time(app);

	while (running) {
		while (zy_poll(app, &ev)) {
			if (ev.type == ZY_EV_QUIT) running = false;
			if (ev.type != ZY_EV_DOWN || p.cannot) continue;
			if (ev.button == ZY_A) {
				p.paused = !p.paused;
				zy_sound(app, ZY_SOUND_ACCEPT);
			}
			if (ev.button == ZY_X) asked_details = true;
		}
		now = zy_time(app);
		if (!p.cannot && !p.paused) play(&p, now - last < STEP_MS ? now - last : STEP_MS);
		last = now;
		draw(app, &p);
		if (asked_details) {
			asked_details = false;
			details(app, &p);
			draw(app, &p);
		}
		zy_present(app);
	}
	/* The video before the app: its pictures are the app's renderer's */
	zy_video_close(p.video);
	free(p.data);
	zy_close(app);
	return 0;
}

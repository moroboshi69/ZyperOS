/* SPDX-License-Identifier: MIT */
/* @NAME@: a square you move with the d-pad, where you left it the last time.
 *
 * The whole shape of an app for ZyperOS: open, load, then a loop that reads
 * what happened, draws and shows the frame, and a save when the system
 * pauses the app and when it tells it to leave. It lays out in the canvas's
 * units (768 high on every handheld) and draws in pixels, so it is the same
 * picture on every screen. Everything here is yours to change.
 *
 * One rule stays as the app grows, on every screen of it: A does the thing
 * under the cursor, B goes back, and X is Details, the system's short menu for
 * the item under the cursor (zy_details), with Delete and Favorite inside it
 * where the app has them. Here A lights the square and nothing has a menu
 * yet; the SDK's examples/ show the rule kept by a list, by settings and by
 * a fetch. */
#include <SDL.h>
#include <zyper/zyper.h>

#include <stdio.h>

#define SAVE_NAME "place"

/* The square's side and how far it goes in a frame, in units */
#define SIDE  96
#define SPEED 8

static const zy_screen *scr;

/* Units to pixels */
static int px(int units)
{
	return (int)((float)units * scr->scale + 0.5f);
}

/* Keep the square inside the safe area */
static void keep_in(int *x, int *y)
{
	const int most_x = scr->units_w - scr->safe - SIDE, most_y = scr->units_h - scr->safe - SIDE;

	if (*x < scr->safe) *x = scr->safe;
	if (*y < scr->safe) *y = scr->safe;
	if (*x > most_x) *x = most_x;
	if (*y > most_y) *y = most_y;
}

/* Where the square was when the app last saved; the middle the first time */
static void load(zy_app *app, int *x, int *y)
{
	char text[32];
	size_t n;

	*x = (scr->units_w - SIDE) / 2;
	*y = (scr->units_h - SIDE) / 2;
	if (!zy_load(app, SAVE_NAME, text, sizeof text - 1, &n)) return;
	text[n] = '\0';
	if (sscanf(text, "place %d %d", x, y) != 2) {
		*x = (scr->units_w - SIDE) / 2;
		*y = (scr->units_h - SIDE) / 2;
	}
	keep_in(x, y);
}

/* Whole or not at all: a save cut short by the power leaves the one that
 * was there. zy_save has said why on stderr if it could not. */
static void save(zy_app *app, int x, int y)
{
	char text[32];
	const int n = snprintf(text, sizeof text, "place %d %d\n", x, y);

	zy_save(app, SAVE_NAME, text, (size_t)n);
}

static void draw(zy_app *app, int x, int y)
{
	SDL_Renderer *ren = zy_renderer(app);
	const SDL_Rect square = { px(x), px(y), px(SIDE), px(SIDE) };

	SDL_SetRenderDrawColor(ren, 18, 22, 38, 255);
	SDL_RenderClear(ren);
	/* Lit while A is held */
	if (zy_button(app, ZY_A)) SDL_SetRenderDrawColor(ren, 255, 198, 64, 255);
	else SDL_SetRenderDrawColor(ren, 214, 222, 240, 255);
	SDL_RenderFillRect(ren, &square);
}

int main(int argc, char **argv)
{
	const zy_config config = { .api = 1, .title = "@TITLE@" };
	zy_app *app = zy_open(&config);
	bool running = true;
	zy_event ev;
	int x, y;

	(void)argc;
	(void)argv;
	if (!app) return 1;
	scr = zy_screen_of(app);
	load(app, &x, &y);

	while (running) {
		while (zy_poll(app, &ev)) {
			switch (ev.type) {
			case ZY_EV_PAUSE:
				/* The system stops the app in a moment: save now */
				save(app, x, y);
				break;
			case ZY_EV_QUIT:
				save(app, x, y);
				running = false;
				break;
			default:
				break;
			}
		}
		if (zy_button(app, ZY_LEFT)) x -= SPEED;
		if (zy_button(app, ZY_RIGHT)) x += SPEED;
		if (zy_button(app, ZY_UP)) y -= SPEED;
		if (zy_button(app, ZY_DOWN)) y += SPEED;
		keep_in(&x, &y);
		draw(app, x, y);
		zy_present(app);
	}
	zy_close(app);
	return 0;
}

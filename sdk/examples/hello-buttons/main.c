/* SPDX-License-Identifier: MIT */
/* Hello Buttons: the smallest whole app for ZyperOS.
 *
 * Every button this handheld has, drawn as the handheld prints it and lit
 * while it is held; a dot on L3 and R3 that follows the sticks; a count of
 * presses, kept in the app's own folder (loaded at the start, saved when
 * the system pauses the app and when it tells it to leave); and X, which is
 * Details here as on every screen: the system's short menu, with Your Name,
 * which opens the system's keyboard, and Reset Count, which asks before it
 * sets the count back to 0, as the system asks. No button of its own takes
 * anything away. The system's status bar is at the top, the pack's own icon
 * in the middle as a picture with round corners on the system's lift, and A
 * buzzes the motor on a handheld that has one, for a player who allowed it.
 *
 * It lays out in the canvas's units (768 high on every handheld) with the
 * system's own sizes and colors (<zyper/tokens.h>, zy_theme_of), so it is
 * the same picture on a 4:3, a 16:9 and a 1:1 screen in either theme, its
 * words are the player's language's (i18n/), and it never asks which
 * handheld it is on. */
#include <SDL.h>
#include <zyper/zyper.h>
#include <zyper/tokens.h>

#include <stdio.h>
#include <string.h>

#define SAVE_NAME "presses"
#define NAME_FILE "name"
/* The picture's side, in units, where it has the room: the pack's icon,
 * pixel art of ICON_GRID cells a side */
#define PICTURE   96
#define ICON_GRID 16
/* The rows of Details, in their order */
enum { DETAILS_NAME, DETAILS_RESET };

/* A round key, a shoulder's pill and one arm's d-pad, in units, and the
 * room between two */
#define KEY   88
#define PILL  64
#define ARM   64
#define APART 16

/* A button's glyph with its box's middle at (cx, cy), lit while it is held:
 * nothing for a button this handheld does not have */
static void key(zy_app *app, zy_button_id b, int cx, int cy, int size)
{
	int w, h;

	if (!zy_glyph_size(app, b, size, &w, &h)) return;
	zy_glyph(app, b, cx - w / 2, cy - h / 2, size, zy_button(app, b));
}

/* Where a stick is, as a dot on its cap, under the cap's word */
static void stick_dot(zy_app *app, zy_stick_id which, int cx, int cy)
{
	const int dot = 12, rest = KEY / 4 + 2, reach = KEY / 8;
	float x, y;

	if (!zy_stick(app, which, &x, &y)) return;
	zy_fill_round(app, cx + (int)(x * (float)reach) - dot / 2, cy + rest + (int)(y * (float)reach) - dot / 2,
	              dot, dot, dot / 2, zy_theme_of(app)->accent_ink);
}

/* The picture's side in the middle of the row of keys, in units: as near
 * PICTURE as its cells allow, each a whole number of pixels so that every
 * pixel of the art is as large as the next, and no wider than the room
 * between the d-pad's right arm and the nearest round key less `APART` at
 * each side. The room is asked of the glyphs, never counted on: a square
 * screen has less of it than a wide one. */
static int picture_side(zy_app *app, int cx, int arm_right, int key_left)
{
	const int near = cx - arm_right < key_left - cx ? cx - arm_right : key_left - cx;
	const int room = zy_px(app, 2 * (near - APART));
	int cell = (zy_px(app, PICTURE) + ICON_GRID / 2) / ICON_GRID;

	while (cell > 1 && cell * ICON_GRID > room) cell--;
	return zy_units(app, cell * ICON_GRID);
}

static void draw(zy_app *app, long presses, const char *name, zy_image *picture)
{
	const zy_screen *scr = zy_screen_of(app);
	const zy_theme *t = zy_theme_of(app);
	const int w = scr->units_w;
	/* The d-pad's middle and the four buttons' middle, a quarter of the
	 * width in from each side */
	const int left = w / 4, right = w - w / 4, mid = 380, low = 596;
	const int key_step = KEY + APART, arm_step = ARM + 2 * APART;
	const zy_hint hints[] = {
		{ ZY_A, zy_tr(app, "count") },
		{ ZY_X, zy_details_word(app) },
	};
	char line[128];
	int tw, gw, side;

	SDL_SetRenderDrawColor(zy_renderer(app), t->ground.r, t->ground.g, t->ground.b, 255);
	SDL_RenderClear(zy_renderer(app));

	snprintf(line, sizeof line, "%s %ld", zy_tr(app, "presses"), presses);
	zy_text_size(app, ZY_TEXT_TITLE, line, &tw, NULL);
	zy_text(app, ZY_TEXT_TITLE, (w - tw) / 2, ZY_SPACE_6, t->text, line);
	/* The clock and the battery, where the system has them */
	zy_statusbar(app);
	if (*name) {
		/* A name longer than the screen is cut, never drawn off it */
		snprintf(line, sizeof line, "%s, %s", zy_tr(app, "hello"), name);
		zy_text_size(app, ZY_TEXT_META, line, &tw, NULL);
		if (tw > w - 2 * ZY_MARGIN) tw = w - 2 * ZY_MARGIN;
		zy_text_fit(app, ZY_TEXT_META, (w - tw) / 2, 112, tw, t->text_soft, line, ZY_FIT_ELLIPSIS);
	}
	/* The pack's icon as the system shows a thumbnail: on its lift (a soft
	 * shadow in the light theme, light in the dark one), its corners a
	 * card's. Pixel art keeps its pixels sharp at any size */
	if (picture) {
		/* Between the right arm's box and Y's, whose sizes the handheld
		 * says: the same call that draws them measures them */
		int arm_right = left + arm_step, key_left = right - key_step, radius;

		if (zy_glyph_size(app, ZY_RIGHT, ARM, &gw, NULL)) arm_right += gw / 2;
		if (zy_glyph_size(app, ZY_Y, KEY, &gw, NULL)) key_left -= gw / 2;
		side = picture_side(app, w / 2, arm_right, key_left);
		radius = ZY_RADIUS_CARD * side / PICTURE;
		zy_lift(app, (w - side) / 2, mid - side / 2, side, side, radius, ZY_LIFT_FOCUS_SMALL);
		zy_image_draw_round(picture, (w - side) / 2, mid - side / 2, side, side, radius, ZY_IMAGE_NEAREST);
	}

	/* The shoulders, outermost first, in from the sides */
	key(app, ZY_L2, ZY_MARGIN + 40, 176, PILL);
	key(app, ZY_L1, ZY_MARGIN + 144, 176, PILL);
	key(app, ZY_R1, w - ZY_MARGIN - 144, 176, PILL);
	key(app, ZY_R2, w - ZY_MARGIN - 40, 176, PILL);

	key(app, ZY_UP, left, mid - arm_step, ARM);
	key(app, ZY_DOWN, left, mid + arm_step, ARM);
	key(app, ZY_LEFT, left - arm_step, mid, ARM);
	key(app, ZY_RIGHT, left + arm_step, mid, ARM);

	/* A on the right and B at the bottom, as the handhelds print them */
	key(app, ZY_X, right, mid - key_step, KEY);
	key(app, ZY_B, right, mid + key_step, KEY);
	key(app, ZY_Y, right - key_step, mid, KEY);
	key(app, ZY_A, right + key_step, mid, KEY);

	/* SELECT's and START's glyphs are as wide as what is printed on them:
	 * each ends, or starts, a little off the screen's middle */
	if (zy_glyph_size(app, ZY_SELECT, PILL, &tw, NULL))
		key(app, ZY_SELECT, w / 2 - APART / 2 - tw / 2, low, PILL);
	if (zy_glyph_size(app, ZY_START, PILL, &tw, NULL))
		key(app, ZY_START, w / 2 + APART / 2 + tw / 2, low, PILL);

	/* Only on a handheld with sticks: zy_has, never a handheld's name */
	if (zy_has(app, ZY_HAS_L3)) {
		key(app, ZY_L3, ZY_MARGIN + KEY / 2, low, KEY);
		stick_dot(app, ZY_STICK_LEFT, ZY_MARGIN + KEY / 2, low);
	}
	if (zy_has(app, ZY_HAS_R3)) {
		key(app, ZY_R3, w - ZY_MARGIN - KEY / 2, low, KEY);
		stick_dot(app, ZY_STICK_RIGHT, w - ZY_MARGIN - KEY / 2, low);
	}

	zy_legend(app, hints, sizeof hints / sizeof hints[0]);
}

static long load(zy_app *app)
{
	char text[32];
	long presses = 0;
	size_t n;

	if (!zy_load(app, SAVE_NAME, text, sizeof text - 1, &n)) return 0;
	text[n] = '\0';
	if (sscanf(text, "presses %ld", &presses) != 1 || presses < 0) return 0;
	return presses;
}

static void save(zy_app *app, long presses)
{
	char text[32];
	const int n = snprintf(text, sizeof text, "presses %ld\n", presses);

	/* Whole or not at all: a save cut short by the power leaves the count
	 * that was there. zy_save has said why on stderr if it could not. */
	zy_save(app, SAVE_NAME, text, (size_t)n);
}

int main(int argc, char **argv)
{
	const zy_config config = { .api = 1, .title = "Hello Buttons" };
	zy_app *app = zy_open(&config);
	bool running = true, details = false;
	char name[48] = "";
	zy_image *picture;
	long presses;
	zy_event ev;
	size_t n;

	(void)argc;
	(void)argv;
	if (!app) return 1;
	presses = load(app);
	if (zy_load(app, NAME_FILE, name, sizeof name - 1, &n)) name[n] = '\0';
	else name[0] = '\0';
	/* The pack's own icon, as large as it is; NULL where it is not there,
	 * and then no picture is drawn */
	picture = zy_image_open_file(app, "icon.png", 0);

	while (running) {
		while (zy_poll(app, &ev)) {
			switch (ev.type) {
			case ZY_EV_DOWN:
				/* X is Details, as on every screen: it counts nothing */
				if (ev.button == ZY_X) details = true;
				else presses++;
				/* Nothing where the player did not allow it, or on a
				 * handheld with no motor */
				if (ev.button == ZY_A) zy_rumble(app, 0.6f, 120);
				break;
			case ZY_EV_PAUSE:
				/* The system stops the app in a moment: save now */
				save(app, presses);
				break;
			case ZY_EV_QUIT:
				save(app, presses);
				running = false;
				break;
			default:
				break;
			}
		}
		draw(app, presses, name, picture);
		if (details) {
			/* Over the frame just drawn, in the place of its zy_present:
			 * the system's menu for what is on this screen. Taking a row
			 * closes it and does nothing else; what a row does is here. A
			 * pause or a quit that comes while it is open cuts it short,
			 * which is no choice (ZY_DETAILS_CUT), and is the loop's next
			 * event. */
			const char *const rows[] = { zy_tr(app, "name.heading"), zy_tr(app, "reset.heading") };
			const zy_details_menu menu = { .heading = config.title, .rows = rows, .n = 2 };

			details = false;
			switch (zy_details(app, &menu)) {
			case DETAILS_NAME: {
				/* The text is in `name` only when the player is done
				 * with it */
				const zy_typing ask = {
					.heading = zy_tr(app, "name.heading"),
					.text = name,
					.room = sizeof name,
					.start = name,
					.flags = ZY_TYPE_NAME,
					.most = 24,
				};

				if (zy_type(app, &ask) && zy_save(app, NAME_FILE, name, strlen(name))) zy_popup(app, zy_tr(app, "saved"));
				break;
			}
			case DETAILS_RESET: {
				/* What cannot be undone is asked first, the cursor on the
				 * answer that changes nothing. Cut short is no answer
				 * either (ZY_ANSWER_CUT). */
				const zy_question reset = {
					.heading = zy_tr(app, "reset.heading"),
					.words = zy_tr(app, "reset.words"),
					.safe = zy_tr(app, "cancel"),
					.other = zy_tr(app, "reset"),
					.loses = true,
				};

				if (zy_ask(app, &reset) == ZY_ANSWER_OTHER) {
					presses = 0;
					save(app, presses);
				}
				break;
			}
			default:
				break;
			}
		}
		zy_present(app);
	}
	zy_image_close(picture);
	zy_close(app);
	return 0;
}

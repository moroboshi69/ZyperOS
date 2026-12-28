/* SPDX-License-Identifier: GPL-3.0-only */
/* Each handheld as the app SDK reads it: one text file a handheld,
 * sdk/facts/<id>.txt, written from its profile (src/device/profile.h), so a
 * fact is stated once.
 *
 *   sdkfacts DIR     writes DIR/<id>.txt for every handheld in the tree
 *
 * The SDK (sdk/) is under the MIT license, so that an app can have any open
 * license, and links nothing of the launcher: what it knows of a handheld
 * is this file, which the system gives an app as it starts (the env
 * ZY_FACTS). This program is the launcher's side of that line: it links the
 * profiles and writes data. sdk/src/facts.c says what each key is.
 *
 * make sdk-facts writes them into sdk/facts/, where they are kept in git,
 * and make check-sdk writes them again and compares. */
#include <stdio.h>
#include <string.h>

#include "../src/device/profile.h"
#include "../src/sidelights.h"

#define ZY_PROFILE(id) &device_profile_##id,
static const device_profile *const PROFILES[] = { ZY_HANDHELDS(ZY_PROFILE) };

/* The buttons an app is given, by the SDK's words for them (docs/apps.md's
 * `control` buttons), in the SDK's order. MENU, the volume keys, brightness,
 * POWER and HOME are the system's and are in no app's file. */
static const struct { const char *word; in_button b; } BUTTONS[] = {
	{ "a", IN_ACCEPT }, { "b", IN_BACK }, { "x", IN_X }, { "y", IN_Y },
	{ "l1", IN_L1 }, { "r1", IN_R1 }, { "l2", IN_L2 }, { "r2", IN_R2 },
	{ "l3", IN_L3 }, { "r3", IN_R3 },
	{ "start", IN_START }, { "select", IN_SELECT },
	{ "up", IN_UP }, { "down", IN_DOWN }, { "left", IN_LEFT }, { "right", IN_RIGHT },
};

/* MENU > Side Lights' parts (src/sidelights.h), by a word each */
static const struct { int part; const char *word; } PARTS[] = {
	{ LP_BAR, "bar" }, { LP_LOW, "low" }, { LP_LEVEL, "level" },
	{ LP_DONE, "done" }, { LP_CHEER, "cheer" }, { LP_BATTERY, "battery" },
};
_Static_assert(sizeof PARTS / sizeof PARTS[0] == LP_COUNT, "a word for every part of the side lights");

/* A cap's shape and the mark on it (src/device/profile.h's dev_cap and
 * dev_icon), by a word each: what libzyper draws a button's glyph from
 * (DESIGN.md 11.9) */
static const char *const CAPS[] = {
	[DEV_CAP_ROUND] = "round", [DEV_CAP_PILL] = "pill", [DEV_CAP_ROCKER] = "rocker",
	[DEV_CAP_DPAD] = "dpad", [DEV_CAP_SHOULDER] = "shoulder", [DEV_CAP_STICK] = "stick",
	[DEV_CAP_CRESCENT] = "crescent",
};
static const char *const ICONS[] = {
	[DEV_ICON_NONE] = "none", [DEV_ICON_SQUARE] = "square", [DEV_ICON_PLAY] = "play",
	[DEV_ICON_DOTS] = "dots", [DEV_ICON_STICK] = "stick",
};
_Static_assert(sizeof CAPS / sizeof CAPS[0] == DEV_CAP_CRESCENT + 1, "a word for every cap");
_Static_assert(sizeof ICONS / sizeof ICONS[0] == DEV_ICON_STICK + 1, "a word for every mark");

static const dev_button *printed(const device_profile *p, in_button b)
{
	int i;

	for (i = 0; i < p->n_buttons; i++)
		if (p->buttons[i].id == b) return &p->buttons[i];
	return NULL;
}

static int write_facts(const char *dir, const device_profile *p)
{
	/* The picture as an app draws it: landscape, a panel mounted turned
	 * already turned (the system's SDL2 turns a port's, sd/zyperos/launch.sh) */
	const int turned = p->screen.turn == 90 || p->screen.turn == 270;
	const int w = turned ? p->screen.panel_h : p->screen.panel_w;
	const int h = turned ? p->screen.panel_w : p->screen.panel_h;
	const dev_light_zone *z;
	const dev_video *v;
	char path[512];
	size_t i;
	FILE *f;
	int s;

	snprintf(path, sizeof path, "%s/%s.txt", dir, p->id);
	if (!(f = fopen(path, "w"))) { perror(path); return 1; }
	fprintf(f, "zyper-facts 1\n"
	           "# %s as an app is told it: written by tools/sdkfacts.c from\n"
	           "# src/device/%s_profile.c (make sdk-facts). Do not edit; change the\n"
	           "# profile and write it again.\n",
	        p->name, p->id);
	fprintf(f, "id %s\nname %s\n", p->id, p->name);
	/* An app's canvas is 768 units high everywhere (docs/apps.md), and as
	 * many whole units wide as the panel has at that scale */
	fprintf(f, "screen %d %d\nunits %d 768\nscale %.4f\naspect %d %d\n",
	        w, h, (int)((long)w * 768 / h), (double)h / 768.0, p->screen.aspect_w, p->screen.aspect_h);
	if (p->sdl_pad.name) fprintf(f, "pad %s\n", p->sdl_pad.name);
	for (i = 0; i < sizeof BUTTONS / sizeof BUTTONS[0]; i++) {
		const int code = dev_code_of(&p->input, BUTTONS[i].b);
		const dev_button *cap = printed(p, BUTTONS[i].b);

		/* A button it sends and prints; one of the two alone is a table
		 * that tools/inmodel-check.c already fails */
		if (code < 0 || !cap) continue;
		fprintf(f, "button %s key %d %s\n", BUTTONS[i].word, code, cap->label);
		/* Its cap, on a line of its own after it, so the label stays the
		 * rest of the button's line: the shape, the mark on it, and the
		 * cap's own color where the profile says one (`body` for a cap
		 * in the body's dark) */
		fprintf(f, "cap %s %s %s ", BUTTONS[i].word, CAPS[cap->cap], ICONS[cap->icon]);
		if (cap->cap_rgb) fprintf(f, "%06x\n", (unsigned)cap->cap_rgb & 0xffffffu);
		else fprintf(f, "body\n");
	}
	for (s = 0; s < DEV_STICKS; s++) {
		const dev_stick *st = &p->input.stick[s];

		if (!st->present) continue;
		fprintf(f, "stick %s %d %d %d\n", s == DEV_STICK_L ? "left" : "right",
		        st->axis_x, st->axis_y, st->dead);
	}
	/* The lit area in millimeters, landscape as the profile has it: text of
	 * a size the eye reads is the same on a small panel and a large one
	 * (zy_mm). No line where the profile has none measured */
	if (p->screen.active_w_mm > 0 && p->screen.active_h_mm > 0)
		fprintf(f, "screen-mm %.2f %.2f\n", (double)p->screen.active_w_mm, (double)p->screen.active_h_mm);
	fprintf(f, "rumble %s\n", p->rumble ? "yes" : "no");
	fprintf(f, "lights");
	if (!p->side_lights) fprintf(f, " none");
	for (i = 0; i < sizeof PARTS / sizeof PARTS[0]; i++)
		if (p->side_lights & (1u << PARTS[i].part)) fprintf(f, " %s", PARTS[i].word);
	fprintf(f, "\n");
	/* RGB LEDs with a colour of their own, or one LED of two colours; no
	 * line for lights that are neither */
	if (p->side_lights && (p->rgb_lights || p->one_light))
		fprintf(f, "light-kind %s\n", p->rgb_lights ? "rgb" : "one");
	for (z = p->light_zones; z && z->word; z++) fprintf(f, "light-zone %s\n", z->word);
	/* What it was measured to play (libzyvideo's); no line plays nothing */
	for (v = p->video; v && v->codec; v++)
		fprintf(f, "video %s %d %d %d%s\n", v->codec, v->w, v->h, v->fps, v->low_delay ? " low-delay" : "");
	return fclose(f) != 0;
}

int main(int argc, char **argv)
{
	size_t i;
	int bad = 0;

	if (argc != 2) {
		fprintf(stderr, "usage: sdkfacts DIR\n");
		return 2;
	}
	for (i = 0; i < sizeof PROFILES / sizeof PROFILES[0]; i++) bad += write_facts(argv[1], PROFILES[i]);
	return bad ? 1 : 0;
}

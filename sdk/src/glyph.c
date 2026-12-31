/* SPDX-License-Identifier: MIT */
/* A button drawn as this handheld prints it, and the key legend.
 *
 * What a button's glyph is comes from the facts alone (facts.c): its cap's
 * shape, the mark on it and what is printed on it. No handheld is named
 * here, and a new one draws right with a new facts file.
 *
 *   a round key with one or two letters   a disc with them (A; a handheld
 *                                         that prints SE and ST)
 *   a round key with a mark               a disc with the mark: three dots,
 *                                         a square, a play triangle
 *   a round key with a word, a pill,      a pill with its word
 *   a shoulder, any other cap
 *   a stick's cap                         a disc with its top's ring, the
 *                                         word over it
 *   the d-pad                             the cross, the arm that is meant
 *                                         a step darker with its arrow
 *
 * The measures are the system's (its design's section on button glyphs): a
 * round key is drawn for 96 units, raised, with a ring of 4 in edge and its
 * letter at the title's size; a pill for 64, its word at half the title and
 * 30 units of room at each end. Smaller, each part keeps its share. Two
 * letters on a round key are 5/8 of one. The d-pad is a cross 120 across,
 * its arms 40 wide, and a quarter larger than a round key beside it, since
 * a cross has less ink than a disc. Pressed, a key is 92% of its size in a
 * ring and a glow of the accent, and a d-pad's arm fills with the accent. */
#include "internal.h"

#include <zyper/tokens.h>

#include <string.h>

/* The sizes the measures above are for, in units */
#define FACE_AT   96.0f
#define PILL_AT   64.0f
#define PILL_ROOM 30.0f
/* A small pill's room at each end is 0.35 of its height, up to this
 * height; from there it grows to the full pill's */
#define KEY_AT    44.0f
#define DPAD_AT   120.0f
#define DPAD_MORE 1.25f
#define PRESSED   0.92f
#define GLOW      16.0f

enum { KIND_NONE, KIND_FACE, KIND_PILL, KIND_STICK, KIND_DPAD };
enum { ARM_UP = 1, ARM_DOWN = 2, ARM_LEFT = 4, ARM_RIGHT = 8, ARMS = 15 };

struct glyph {
	int         kind;
	int         mark;    /* ZY_ICON_*, for a face */
	const char *text;
	int         arms;    /* for the d-pad: the arms that are meant */
};

static int chars(const char *s)
{
	int n = 0;

	for (; *s; s++)
		if (((unsigned char)*s & 0xC0) != 0x80) n++;
	return n;
}

static struct glyph glyph_of(zy_app *app, int button)
{
	static const int ARM[ZY_BUTTONS] = {
		[ZY_UP] = ARM_UP, [ZY_DOWN] = ARM_DOWN, [ZY_LEFT] = ARM_LEFT, [ZY_RIGHT] = ARM_RIGHT,
	};
	struct glyph g = { KIND_NONE, ZY_ICON_NONE, "", 0 };
	const struct zy_fact_button *b;

	if (button == ZY_GLYPH_DPAD || button == ZY_GLYPH_LEFT_RIGHT || button == ZY_GLYPH_UP_DOWN) {
		const zy_button_id need = button == ZY_GLYPH_UP_DOWN ? ZY_UP : ZY_LEFT;

		if (app->facts.button[need].how == ZY_HOW_NONE) return g;
		g.kind = KIND_DPAD;
		g.arms = button == ZY_GLYPH_DPAD ? ARMS : button == ZY_GLYPH_UP_DOWN ? ARM_UP | ARM_DOWN : ARM_LEFT | ARM_RIGHT;
		return g;
	}
	if (button < 0 || button >= ZY_BUTTONS) return g;
	b = &app->facts.button[button];
	if (b->how == ZY_HOW_NONE) return g;
	g.text = b->label;
	if (b->cap == ZY_CAP_DPAD && ARM[button]) {
		g.kind = KIND_DPAD;
		g.arms = ARM[button];
	} else if (b->cap == ZY_CAP_STICK || b->icon == ZY_ICON_STICK) {
		g.kind = KIND_STICK;
	} else if (b->cap != ZY_CAP_ROUND) {
		g.kind = KIND_PILL;
	} else if (b->icon == ZY_ICON_DOTS || b->icon == ZY_ICON_SQUARE || b->icon == ZY_ICON_PLAY) {
		g.kind = KIND_FACE;
		g.mark = b->icon;
	} else {
		g.kind = chars(b->label) <= 2 ? KIND_FACE : KIND_PILL;
	}
	return g;
}

static int whole(float v)
{
	return (int)(v + 0.5f);
}

/* A face's letter in pixels an em, for a face `size` pixels tall */
static int face_px(float size)
{
	const int px = whole(size * (float)ZY_TYPE_TITLE / FACE_AT);

	return px < 1 ? 1 : px;
}

/* A pill's word: half the title for a pill of 64 units, in SemiBold while
 * the pill is nearer a key's height than a full pill's */
static int pill_px(zy_app *app, float size, bool *semibold)
{
	const int px = whole(size * (float)ZY_TYPE_TITLE / (PILL_AT * 2));

	*semibold = size <= zy__pxf(app, (KEY_AT + PILL_AT) / 2);
	return px < 1 ? 1 : px;
}

static float pill_room(zy_app *app, float size)
{
	const float units = size / app->screen.scale, small = KEY_AT * 0.35f;
	float room;

	if (units <= KEY_AT) room = units * 0.35f;
	else if (units >= PILL_AT) room = units * PILL_ROOM / PILL_AT;
	else room = small + (PILL_ROOM - small) * (units - KEY_AT) / (PILL_AT - KEY_AT);
	return zy__pxf(app, room);
}

static float ring_of(float size, float at)
{
	const float ring = (float)(int)(size * (float)ZY_RING / at + (at == FACE_AT ? 0.5f : 0.0f));

	return ring < 1 ? 1 : ring;
}

bool zy__glyph_box(zy_app *app, int button, float size, float *w, float *h)
{
	const struct glyph g = glyph_of(app, button);
	bool semibold;
	int word, px;

	*w = *h = 0;
	switch (g.kind) {
	case KIND_FACE:
	case KIND_STICK:
		*w = *h = size;
		return true;
	case KIND_DPAD:
		*w = *h = (float)whole(size * DPAD_MORE);
		return true;
	case KIND_PILL:
		px = pill_px(app, size, &semibold);
		word = zy__line_width(app, px, semibold, true, g.text, NULL);
		*h = size;
		*w = (float)whole((float)(word > 0 ? word : 0) + 2 * pill_room(app, size));
		if (*w < size) *w = size;
		return true;
	default:
		return false;
	}
}

/* The colors a key is drawn in: at rest, pressed, or on the accent's fill */
struct ink {
	zy_color ring, body, mark;
};

static struct ink ink_of(zy_app *app, bool lit, bool on_accent)
{
	const zy_theme *t = &app->look.theme;
	struct ink k = { t->edge, t->raised, t->text };

	if (on_accent) {
		k.ring = t->on_accent;
		k.body = t->accent;
		k.mark = t->on_accent;
	} else if (lit) {
		k.ring = t->accent;
	}
	return k;
}

/* `text` with its capitals' middle at (cx, cy) */
static void letters(zy_app *app, const char *text, int px, bool semibold, float cx, float cy, zy_color c)
{
	const struct zy_line *line = zy__line(app, px, semibold, true, text);

	if (line) zy__line_put_mid(app, line, cx - (float)(line->w / 2), cy, c);
}

static void disc(zy_app *app, float cx, float cy, float r, zy_color c)
{
	zy__round(app, cx - r, cy - r, 2 * r, 2 * r, r, 0, c);
}

static void face(zy_app *app, const struct glyph *g, float cx, float cy, float size, const struct ink *k)
{
	const float ring = ring_of(size, FACE_AT);
	int px = face_px(size), cap = 0;

	disc(app, cx, cy, size / 2, k->ring);
	disc(app, cx, cy, size / 2 - ring, k->body);
	zy__line_width(app, px, true, true, "H", &cap);
	if (g->kind == KIND_STICK) {
		/* The stick's top, a ring 0.7 of the cap across, under its word */
		zy__arc(app, cx, cy, size * 0.35f, ring, 0, 360, k->ring);
		letters(app, g->text, (px * 5 + 4) / 8, true, cx, cy, k->mark);
	} else if (g->mark == ZY_ICON_DOTS) {
		/* Three dots down the key, each 0.15 of a capital in radius and
		 * half a capital apart */
		const float r = (float)cap * 0.15f < 0.75f ? 0.75f : (float)cap * 0.15f;
		int i;

		for (i = -1; i <= 1; i++) disc(app, cx, cy + (float)i * (float)cap / 2, r, k->mark);
	} else if (g->mark == ZY_ICON_SQUARE) {
		/* 0.72 of a capital across: a solid square carries more ink than
		 * a letter's strokes */
		const float side = (float)whole((float)cap * 0.72f);

		zy__round(app, cx - side / 2, cy - side / 2, side, side, 0, 0, k->mark);
	} else if (g->mark == ZY_ICON_PLAY) {
		/* A capital tall, a little right of the middle, where it looks
		 * centered */
		const float tall = (float)cap, wide = tall * 0.866f, x = cx - wide / 2 + tall * 0.07f;
		const float tri[6] = { x, cy - tall / 2, x + wide, cy, x, cy + tall / 2 };

		zy__poly(app, tri, 3, k->mark);
	} else {
		/* Two letters at 5/8 of one */
		letters(app, g->text, chars(g->text) > 1 ? (px * 5 + 4) / 8 : px, true, cx, cy, k->mark);
	}
}

static void pill(zy_app *app, const struct glyph *g, float x, float cy, float w, float size, const struct ink *k)
{
	const float ring = ring_of(size, PILL_AT);
	bool semibold;
	const int px = pill_px(app, size, &semibold);

	zy__round(app, x, cy - size / 2, w, size, size / 2, 0, k->ring);
	zy__round(app, x + ring, cy - size / 2 + ring, w - 2 * ring, size - 2 * ring, size / 2 - ring, 0, k->body);
	letters(app, g->text, px, semibold, x + w / 2, cy, k->mark);
}

/* The d-pad in a box `box` pixels across, round (cx, cy) */
static void dpad(zy_app *app, const struct glyph *g, float cx, float cy, float box, bool lit)
{
	static const struct { int arm; float dx, dy; } ARM[4] = {
		{ ARM_UP, 0, -1 }, { ARM_DOWN, 0, 1 }, { ARM_LEFT, -1, 0 }, { ARM_RIGHT, 1, 0 },
	};
	const zy_theme *t = &app->look.theme;
	const float s = box / DPAD_AT, half = box / 2, arm = (float)whole(40 * s) / 2;
	const float in = 4 * s < 1 ? 1 : 4 * s;
	int i;

	/* The ring's cross, and the face's inside it */
	zy__round(app, cx - half, cy - arm, box, 2 * arm, 10 * s, 0, t->edge);
	zy__round(app, cx - arm, cy - half, 2 * arm, box, 10 * s, 0, t->edge);
	zy__round(app, cx - half + in, cy - arm + in, box - 2 * in, 2 * arm - 2 * in, 7 * s, 0, t->raised);
	zy__round(app, cx - arm + in, cy - half + in, 2 * arm - 2 * in, box - 2 * in, 7 * s, 0, t->raised);
	for (i = 0; i < 4; i++) {
		const float dx = ARM[i].dx, dy = ARM[i].dy;
		/* The arm past the middle square, inside the ring, and its arrow */
		const float ax = cx + dx * (arm + half - in) / 2, ay = cy + dy * (arm + half - in) / 2;
		const float along = (half - in - arm) / 2, across = arm - in;
		const float tip = half * 0.72f, back = half * 0.5f, wing = arm * 0.42f;
		const float tri[6] = {
			cx + dx * tip, cy + dy * tip,
			cx + dx * back - dy * wing, cy + dy * back + dx * wing,
			cx + dx * back + dy * wing, cy + dy * back - dx * wing,
		};
		zy_color mark = t->text;

		if (!(g->arms & ARM[i].arm)) continue;
		if (lit || g->arms != ARMS) {
			const float w = dx != 0 ? along : across, h = dx != 0 ? across : along;

			zy__round(app, ax - w, ay - h, 2 * w, 2 * h, 7 * s, 0, lit ? t->accent : t->edge);
			if (lit) mark = t->on_accent;
		}
		zy__poly(app, tri, 3, mark);
	}
	if (!lit || g->arms != ARMS) disc(app, cx, cy, 6 * s < 1 ? 1 : 6 * s, t->edge);
}

void zy__glyph_put(zy_app *app, int button, float x, float mid, float size, bool lit, bool on_accent)
{
	const struct glyph g = glyph_of(app, button);
	const struct ink k = ink_of(app, lit, on_accent);
	struct zy_pose was = app->pose;
	float w, h;

	if (!zy__glyph_box(app, button, size, &w, &h)) return;
	if (g.kind == KIND_DPAD) {
		dpad(app, &g, x + w / 2, mid, w, lit);
		return;
	}
	if (lit) {
		/* Pressed in: smaller about its middle, in a glow of the accent */
		zy_color glow = app->look.theme.accent;
		const float soft = size * GLOW / FACE_AT;

		was = zy__pose_push(app, x + w / 2, mid, PRESSED, 1);
		glow.a = 96;
		zy__round(app, x, mid - h / 2, w, h, h / 2, soft, glow);
	}
	if (g.kind == KIND_PILL) pill(app, &g, x, mid, w, size, &k);
	else face(app, &g, x + w / 2, mid, size, &k);
	if (lit) zy__pose_pop(app, was);
}

/* ---- What an app calls ---- */

static int units_up(zy_app *app, float px)
{
	return (int)(px / app->screen.scale + 0.999f);
}

bool zy_glyph_size(zy_app *app, int button, int size, int *w, int *h)
{
	float pw, ph;

	if (w) *w = 0;
	if (h) *h = 0;
	if (!app || size <= 0 || !zy__glyph_box(app, button, (float)zy_px(app, size), &pw, &ph)) return false;
	if (w) *w = units_up(app, pw);
	if (h) *h = units_up(app, ph);
	return true;
}

int zy_glyph(zy_app *app, int button, int x, int y, int size, bool lit)
{
	float w, h;

	if (!zy__can_draw(app, "zy_glyph") || size <= 0) return 0;
	if (!zy__glyph_box(app, button, (float)zy_px(app, size), &w, &h)) return 0;
	zy__glyph_put(app, button, (float)zy_px(app, x), (float)zy_px(app, y) + h / 2, (float)zy_px(app, size), lit, false);
	return units_up(app, w);
}

int zy_glyph_on_accent(zy_app *app, int button, int x, int y, int size)
{
	float w, h;

	if (!zy__can_draw(app, "zy_glyph_on_accent") || size <= 0) return 0;
	if (!zy__glyph_box(app, button, (float)zy_px(app, size), &w, &h)) return 0;
	zy__glyph_put(app, button, (float)zy_px(app, x), (float)zy_px(app, y) + h / 2, (float)zy_px(app, size), false, true);
	return units_up(app, w);
}

/* ---- The key legend ---- */

#define HINTS 8

/* The legend laid out, and drawn where `draw` says: the top of what it
 * takes, in units */
static int legend(zy_app *app, const zy_hint *hints, int n, bool draw)
{
	const zy_color ink = app->look.theme.text_soft;
	float glyph_w[HINTS], word_w[HINTS], width[HINTS], x0, room, gap, least, size, mid;
	const zy_hint *hint[HINTS];
	int start[HINTS + 1], rows = 0, count = 0, row, i, px;
	bool semibold;

	if (!hints || n <= 0) return app->screen.units_h;
	size = (float)zy_px(app, ZY_HINT_GLYPH);
	gap = (float)zy_px(app, ZY_HINT_GAP);
	least = (float)zy_px(app, ZY_HINTS_GAP_SPREAD);
	x0 = (float)zy_px(app, ZY_MARGIN);
	room = (float)zy_px(app, app->screen.units_w - ZY_MARGIN) - x0;
	px = zy__role_px(app, ZY_TEXT_CHROME, &semibold);
	for (i = 0; i < n && count < HINTS; i++) {
		float h;
		int w;

		if (!zy__glyph_box(app, hints[i].button, size, &glyph_w[count], &h)) continue;
		w = zy__line_width(app, px, semibold, false, hints[i].word ? hints[i].word : "", NULL);
		word_w[count] = (float)(w > 0 ? w : 0);
		width[count] = glyph_w[count] + (word_w[count] > 0 ? gap + word_w[count] : 0);
		hint[count++] = &hints[i];
	}
	if (!count) return app->screen.units_h;
	/* As many in a row as fit with the least room between them */
	start[0] = 0;
	for (i = 0; i < count;) {
		float used = width[i];
		int j = i + 1;

		while (j < count && used + least + width[j] <= room) used += least + width[j++];
		start[++rows] = i = j;
	}
	for (row = 0; draw && row < rows; row++) {
		const int a = start[row], b = start[row + 1];
		float total = 0, between = 0, x = x0;

		/* The last row's middle is the foot's; a row before it stands over it */
		mid = (float)zy_px(app, app->screen.units_h - ZY_FOOT_INSET - ZY_HINT_GLYPH / 2 - (rows - 1 - row) * ZY_HINTS_ROW);
		for (i = a; i < b; i++) total += width[i];
		if (b - a > 1) between = (room - total) / (float)(b - a - 1);
		for (i = a; i < b; i++) {
			const struct zy_line *line;

			zy__glyph_put(app, hint[i]->button, (float)(int)(x + 0.5f), mid, size, false, false);
			if (word_w[i] > 0 && (line = zy__line(app, px, semibold, false, hint[i]->word)))
				zy__line_put_mid(app, line, (float)(int)(x + glyph_w[i] + gap + 0.5f), mid, ink);
			x += width[i] + between;
		}
	}
	return app->screen.units_h - ZY_FOOT_INSET - ZY_HINT_GLYPH / 2 - (rows - 1) * ZY_HINTS_ROW - ZY_HINTS_ROW / 2;
}

int zy_legend(zy_app *app, const zy_hint *hints, int n)
{
	if (!zy__can_draw(app, "zy_legend")) return app ? app->screen.units_h : 0;
	return legend(app, hints, n, true);
}

int zy_legend_measure(zy_app *app, const zy_hint *hints, int n)
{
	return app ? legend(app, hints, n, false) : 0;
}

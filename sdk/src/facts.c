/* SPDX-License-Identifier: MIT */
/* What the handheld is, from the facts file the system gives the app.
 *
 * The file (sdk/facts/<id>.txt in the repository, /usr/share/zyperos/sdk/
 * facts/ on a handheld) is text, one `key value` a line, its first line
 * `zyper-facts 1`. A line that starts with # is a comment. A key this
 * reader does not know is read past, so a later level adds keys and an
 * older library still reads the file.
 *
 *   screen W H               pixels, landscape
 *   aspect W H               the panel's shape
 *   pad NAME                 the pad's name as the kernel has it
 *   button B key CODE LABEL  button B (a, l1, up ...) is the EV_KEY code
 *                            CODE, and LABEL is printed on it
 *   button B axis CODE SIGN LABEL
 *                            or it is the EV_ABS axis CODE pushed SIGN's
 *                            way (-1 or 1): a d-pad that is a hat
 *   cap B SHAPE MARK COLOR   button B's cap, for its glyph: SHAPE is round,
 *                            pill, rocker, dpad, shoulder, stick or
 *                            crescent; MARK what is on it where that is no
 *                            word, none, square, play, dots or stick; COLOR
 *                            the cap's own as RRGGBB, or `body` for a cap
 *                            in the body's dark. After B's button line.
 *   stick left|right X Y DEAD
 *                            a stick's two EV_ABS axes and its dead middle
 *                            in the pad's units
 *   rumble yes|no
 *   lights PART...           or `lights none`
 *   screen-mm W H            the panel's lit area in millimeters, as wide
 *                            and as high as the picture
 *   battery NAME             the battery's folder under
 *                            /sys/class/power_supply, where the handheld's
 *                            profile names it; with no line the library
 *                            finds the first battery there
 *   video CODEC W H FPS [low-delay]
 *                            what the handheld was measured to play;
 *                            libzyvideo's (sdk/video/facts.c), read past here
 *
 * A button with no line is one the handheld does not have. */
#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const WORDS[ZY_BUTTONS] = {
	[ZY_A] = "a", [ZY_B] = "b", [ZY_X] = "x", [ZY_Y] = "y",
	[ZY_L1] = "l1", [ZY_R1] = "r1", [ZY_L2] = "l2", [ZY_R2] = "r2",
	[ZY_L3] = "l3", [ZY_R3] = "r3",
	[ZY_START] = "start", [ZY_SELECT] = "select",
	[ZY_UP] = "up", [ZY_DOWN] = "down", [ZY_LEFT] = "left", [ZY_RIGHT] = "right",
};

/* What each is called where nothing says how it is printed */
static const char *const PLAIN[ZY_BUTTONS] = {
	[ZY_A] = "A", [ZY_B] = "B", [ZY_X] = "X", [ZY_Y] = "Y",
	[ZY_L1] = "L1", [ZY_R1] = "R1", [ZY_L2] = "L2", [ZY_R2] = "R2",
	[ZY_L3] = "L3", [ZY_R3] = "R3",
	[ZY_START] = "START", [ZY_SELECT] = "SELECT",
	[ZY_UP] = "UP", [ZY_DOWN] = "DOWN", [ZY_LEFT] = "LEFT", [ZY_RIGHT] = "RIGHT",
};

/* A button's cap where nothing says it (a computer, a facts file from
 * before the cap lines): the four as round keys, the shoulders, the sticks,
 * the d-pad, and a round key for the rest, which draws as its word */
static const int CAP[ZY_BUTTONS] = {
	[ZY_A] = ZY_CAP_ROUND, [ZY_B] = ZY_CAP_ROUND, [ZY_X] = ZY_CAP_ROUND, [ZY_Y] = ZY_CAP_ROUND,
	[ZY_L1] = ZY_CAP_SHOULDER, [ZY_R1] = ZY_CAP_SHOULDER, [ZY_L2] = ZY_CAP_SHOULDER, [ZY_R2] = ZY_CAP_SHOULDER,
	[ZY_L3] = ZY_CAP_STICK, [ZY_R3] = ZY_CAP_STICK,
	[ZY_START] = ZY_CAP_ROUND, [ZY_SELECT] = ZY_CAP_ROUND,
	[ZY_UP] = ZY_CAP_DPAD, [ZY_DOWN] = ZY_CAP_DPAD, [ZY_LEFT] = ZY_CAP_DPAD, [ZY_RIGHT] = ZY_CAP_DPAD,
};

static const char *const CAP_WORDS[ZY_CAPS] = {
	[ZY_CAP_ROUND] = "round", [ZY_CAP_PILL] = "pill", [ZY_CAP_ROCKER] = "rocker", [ZY_CAP_DPAD] = "dpad",
	[ZY_CAP_SHOULDER] = "shoulder", [ZY_CAP_STICK] = "stick", [ZY_CAP_CRESCENT] = "crescent",
};
static const char *const ICON_WORDS[ZY_ICONS] = {
	[ZY_ICON_NONE] = "none", [ZY_ICON_SQUARE] = "square", [ZY_ICON_PLAY] = "play",
	[ZY_ICON_DOTS] = "dots", [ZY_ICON_STICK] = "stick",
};

const char *zy__button_word(zy_button_id b)
{
	return b >= 0 && b < ZY_BUTTONS ? WORDS[b] : NULL;
}

static void label_set(char *to, size_t room, const char *from)
{
	size_t n = strlen(from);

	if (n >= room) n = room - 1;
	memcpy(to, from, n);
	to[n] = '\0';
}

void zy__facts_plain(struct zy_facts *f)
{
	int b;

	memset(f, 0, sizeof *f);
	f->screen_w = 1024;
	f->screen_h = 768;
	f->aspect_w = 4;
	f->aspect_h = 3;
	/* Every button, so the keyboard can be each of them; none has a code,
	 * since there is no pad */
	for (b = 0; b < ZY_BUTTONS; b++) {
		f->button[b].how = ZY_HOW_KEY;
		f->button[b].code = -1;
		f->button[b].cap = CAP[b];
		label_set(f->button[b].label, sizeof f->button[b].label, PLAIN[b]);
	}
}

/* The next word of *at, cut out of the line; NULL at its end */
static char *word(char **at)
{
	char *s = *at, *w;

	while (*s == ' ') s++;
	if (!*s) return NULL;
	w = s;
	while (*s && *s != ' ') s++;
	if (*s) *s++ = '\0';
	*at = s;
	return w;
}

static bool number(const char *s, int *out)
{
	char *end;
	long v;

	if (!s || !*s) return false;
	v = strtol(s, &end, 10);
	if (*end || v < -1000000 || v > 1000000) return false;
	*out = (int)v;
	return true;
}

/* A length in millimeters: more than nothing and under ten meters */
static bool length(const char *s, float *out)
{
	char *end;
	double v;

	if (!s || !*s) return false;
	v = strtod(s, &end);
	if (*end || !(v > 0) || v > 10000) return false;
	*out = (float)v;
	return true;
}

static void line_button(struct zy_facts *f, char *rest)
{
	const char *name = word(&rest), *how = word(&rest);
	struct zy_fact_button nb;
	int b;

	if (!name || !how) return;
	for (b = 0; b < ZY_BUTTONS; b++)
		if (strcmp(name, WORDS[b]) == 0) break;
	if (b == ZY_BUTTONS) return;
	memset(&nb, 0, sizeof nb);
	if (strcmp(how, "key") == 0) {
		nb.how = ZY_HOW_KEY;
		if (!number(word(&rest), &nb.code)) return;
	} else if (strcmp(how, "axis") == 0) {
		nb.how = ZY_HOW_AXIS;
		if (!number(word(&rest), &nb.code) || !number(word(&rest), &nb.sign)) return;
		if (nb.sign != 1 && nb.sign != -1) return;
	} else {
		return;
	}
	while (*rest == ' ') rest++;
	label_set(nb.label, sizeof nb.label, *rest ? rest : PLAIN[b]);
	nb.cap = CAP[b];
	f->button[b] = nb;
}

static int word_in(const char *w, const char *const *words, int n)
{
	int i;

	for (i = 0; w && i < n; i++)
		if (strcmp(w, words[i]) == 0) return i;
	return -1;
}

/* A cap's line. A shape or a mark this reader does not know (a later
 * level's) leaves the button the cap it has. */
static void line_cap(struct zy_facts *f, char *rest)
{
	const char *name = word(&rest), *shape = word(&rest), *mark = word(&rest), *color = word(&rest);
	const int cap = word_in(shape, CAP_WORDS, ZY_CAPS), icon = word_in(mark, ICON_WORDS, ZY_ICONS);
	char *end;
	int b;

	if (!name || cap < 0 || icon < 0) return;
	for (b = 0; b < ZY_BUTTONS; b++)
		if (strcmp(name, WORDS[b]) == 0) break;
	if (b == ZY_BUTTONS || f->button[b].how == ZY_HOW_NONE) return;
	f->button[b].cap = cap;
	f->button[b].icon = icon;
	if (color && strlen(color) == 6) {
		const unsigned long rgb = strtoul(color, &end, 16);

		if (!*end) {
			f->button[b].cap_colored = true;
			f->button[b].cap_rgb = (unsigned)rgb;
		}
	}
}

static void line_stick(struct zy_facts *f, char *rest)
{
	const char *which = word(&rest);
	struct zy_fact_stick s = { true, 0, 0, 0 };
	int i;

	if (!which) return;
	if (strcmp(which, "left") == 0) i = ZY_STICK_LEFT;
	else if (strcmp(which, "right") == 0) i = ZY_STICK_RIGHT;
	else return;
	if (!number(word(&rest), &s.axis_x) || !number(word(&rest), &s.axis_y) ||
	    !number(word(&rest), &s.dead) || s.dead < 0)
		return;
	f->stick[i] = s;
}

bool zy__facts_read(struct zy_facts *f, const char *path)
{
	char line[256];
	bool first = true;
	FILE *in = fopen(path, "r");
	int b;

	if (!in) {
		zy__fail("the handheld's facts are not at %s", path);
		return false;
	}
	while (fgets(line, sizeof line, in)) {
		char *rest = line, *key;
		size_t n = strlen(line);

		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
		if (!n || line[0] == '#') continue;
		if (first) {
			if (strcmp(line, "zyper-facts 1") != 0) break;
			first = false;
			/* The file says which buttons there are: none until it does */
			for (b = 0; b < ZY_BUTTONS; b++) f->button[b].how = ZY_HOW_NONE;
			continue;
		}
		key = word(&rest);
		if (!key) continue;
		if (strcmp(key, "screen") == 0) {
			int w, h;

			if (number(word(&rest), &w) && number(word(&rest), &h) && w > 0 && h > 0) {
				f->screen_w = w;
				f->screen_h = h;
			}
		} else if (strcmp(key, "aspect") == 0) {
			int w, h;

			if (number(word(&rest), &w) && number(word(&rest), &h) && w > 0 && h > 0) {
				f->aspect_w = w;
				f->aspect_h = h;
			}
		} else if (strcmp(key, "pad") == 0) {
			while (*rest == ' ') rest++;
			label_set(f->pad, sizeof f->pad, rest);
		} else if (strcmp(key, "button") == 0) {
			line_button(f, rest);
		} else if (strcmp(key, "cap") == 0) {
			line_cap(f, rest);
		} else if (strcmp(key, "stick") == 0) {
			line_stick(f, rest);
		} else if (strcmp(key, "rumble") == 0) {
			const char *v = word(&rest);

			f->rumble = v && strcmp(v, "yes") == 0;
		} else if (strcmp(key, "lights") == 0) {
			const char *v = word(&rest);

			f->lights = v && strcmp(v, "none") != 0;
			/* The signs an app may give: the words the line has of them */
			f->light_signs = 0;
			for (; f->lights && v; v = word(&rest)) {
				if (strcmp(v, "done") == 0) f->light_signs |= 1u << ZY_LIGHT_DONE;
				else if (strcmp(v, "cheer") == 0) f->light_signs |= 1u << ZY_LIGHT_CHEER;
			}
		} else if (strcmp(key, "screen-mm") == 0) {
			float w, h;

			if (length(word(&rest), &w) && length(word(&rest), &h)) {
				f->mm_w = w;
				f->mm_h = h;
			}
		} else if (strcmp(key, "battery") == 0) {
			const char *v = word(&rest);

			/* A folder's name, never a path */
			if (v && !strchr(v, '/') && v[0] != '.') label_set(f->battery, sizeof f->battery, v);
		}
	}
	fclose(in);
	if (first) {
		zy__fail("%s is not a facts file (its first line is not \"zyper-facts 1\")", path);
		return false;
	}
	return true;
}

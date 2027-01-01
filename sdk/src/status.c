/* SPDX-License-Identifier: MIT */
/* The battery, the clock, and the status bar that shows both.
 *
 * The battery is the kernel's: a folder under /sys/class/power_supply with
 * `capacity` (percent) and `status` in it, which an app's box has read only.
 * The handheld's facts name the folder where its profile does (facts.c's
 * `battery`); with no name it is the first folder, by name, whose `type` is
 * Battery and that is the handheld's own (a `scope` of Device is a
 * controller's or a headset's cell). A charger is in when the battery says
 * Charging or Full, or when any other supply there says it is `online`: a
 * handheld whose port feeds a charger chip of its own shows the cable there
 * and nowhere else. A computer has no such folder, and no battery here.
 *
 * The clock is the system's, in the zone the system set, written as the
 * player chose in MENU > Clock, which the system says in the env ZY_CLOCK
 * (12 or 24; not set, 24). A clock that was never set reads a year before
 * 2026 and is not written at all.
 *
 * The status bar is the system's own header (its design's section on the
 * header and the status corner): the clock in the top bar's clock size,
 * 35 units, from ZY_MARGIN at the left, its digits each as wide as the
 * widest so the time does not shift as it changes; and at the right, ending
 * ZY_MARGIN from the edge, the battery, a row 30 units high centered 64
 * under the top. The battery is a body of 50 x 30 with an outline 4 thick
 * and a tip of 4 x 10, with its charge in it as the system draws it on a new
 * card: the number in SemiBold at 22 units, over a fill of up to 40 x 20
 * that is the level, the digits cut out of the fill and in the outline's ink
 * past its end, the body wider for "100". On a charger the fill is the
 * accent's ink and a bolt stands beside the tip; at 10 percent and under off
 * the charger all of it is the warning's color, and at 5 and under the fill
 * blinks, a second on and a second off. The env ZY_BATTERY_ICON says the
 * player's choice where the system gives it: `bars` (and `time`, since an
 * app is not told the time left) draws the battery with no number, its fill
 * up to 35 x 20 and the bolt over the body.
 *
 * For a picture on a computer, two stand-ins: ZY_BATTERY=82 (or 82+ on a
 * charger) is the battery, and ZY_TIME=10:08 the time of day. */
#include "internal.h"

#include <zyper/tokens.h>

#include <SDL.h>

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SUPPLIES   "/sys/class/power_supply"
/* How long a reading of the battery is good for */
#define READ_MS    1000

#define ROW_MID    64
#define CLOCK_SIZE 35
#define CELL_SIZE  22
#define BODY_W     50
#define BODY_H     30
#define OUTLINE    4
#define TIP_W      4
#define TIP_H      10
#define NUM_AIR    12      /* the body is its digits and this much, at the least BODY_W */
#define BESIDE     21      /* the bolt's room right of the tip, on a charger */
#define BOLT_W     16.5f
#define BOLT_H     23.0f
#define LOW        10
#define CRITICAL   5

/* ---- The battery ---- */

/* A small file of a supply's folder as one line; false where it is not there */
static bool supply_text(const char *root, const char *supply, const char *file, char *out, size_t room)
{
	char path[700];
	size_t n;
	FILE *f;

	out[0] = '\0';
	if (snprintf(path, sizeof path, "%s/%s/%s", root, supply, file) >= (int)sizeof path) return false;
	if (!(f = fopen(path, "r"))) return false;
	n = fread(out, 1, room - 1, f);
	fclose(f);
	out[n] = '\0';
	out[strcspn(out, "\r\n")] = '\0';
	return true;
}

/* The handheld's own battery: it says so, and it has a charge to read */
static bool is_battery(const char *root, const char *supply)
{
	char text[32];

	if (!supply_text(root, supply, "type", text, sizeof text) || strcmp(text, "Battery") != 0) return false;
	if (supply_text(root, supply, "scope", text, sizeof text) && strcmp(text, "Device") == 0) return false;
	return supply_text(root, supply, "capacity", text, sizeof text) && text[0] >= '0' && text[0] <= '9';
}

bool zy__battery_read(const char *root, const char *name, int *percent, bool *charging)
{
	const bool named = name && *name && !strchr(name, '/') && is_battery(root, name);
	char battery[256] = "", text[32];
	struct dirent *e;
	bool on = false;
	DIR *d;
	int v;

	*percent = 0;
	*charging = false;
	if (named) snprintf(battery, sizeof battery, "%s", name);
	if (!(d = opendir(root))) return false;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof battery) continue;
		if (supply_text(root, e->d_name, "type", text, sizeof text) && strcmp(text, "Battery") != 0) {
			/* A charger, a port: whether it gives power now */
			if (supply_text(root, e->d_name, "online", text, sizeof text) && strcmp(text, "1") == 0) on = true;
		} else if (!named && is_battery(root, e->d_name) && (!battery[0] || strcmp(e->d_name, battery) < 0)) {
			/* The first by name, whatever order the folder is read in */
			snprintf(battery, sizeof battery, "%s", e->d_name);
		}
	}
	closedir(d);
	if (!battery[0] || !supply_text(root, battery, "capacity", text, sizeof text)) return false;
	v = atoi(text);
	*percent = v < 0 ? 0 : v > 100 ? 100 : v;
	if (supply_text(root, battery, "status", text, sizeof text) &&
	    (strcmp(text, "Charging") == 0 || strcmp(text, "Full") == 0))
		on = true;
	*charging = on;
	return true;
}

/* The stand-in for a picture on a computer: "82", or "82+" on a charger */
static bool battery_said(int *percent, bool *charging)
{
	const char *env = getenv("ZY_BATTERY");
	char *end;
	long v;

	if (!env || !*env) return false;
	v = strtol(env, &end, 10);
	if (end == env || v < 0 || v > 100 || (*end && strcmp(end, "+") != 0)) return false;
	*percent = (int)v;
	*charging = *end == '+';
	return true;
}

bool zy_battery(zy_app *app, int *percent, bool *charging)
{
	if (percent) *percent = 0;
	if (charging) *charging = false;
	if (!app) return false;
	if (!app->batt_read || zy__ms(app) - app->batt_ms >= READ_MS) {
		app->batt_there = battery_said(&app->batt_percent, &app->batt_charging) ||
		                  zy__battery_read(SUPPLIES, app->facts.battery, &app->batt_percent, &app->batt_charging);
		app->batt_ms = zy__ms(app);
		app->batt_read = true;
	}
	if (!app->batt_there) return false;
	if (percent) *percent = app->batt_percent;
	if (charging) *charging = app->batt_charging;
	return true;
}

/* ---- The clock ---- */

void zy__clock_text(int hour, int minute, bool twelve, char *out, size_t n)
{
	hour = (hour % 24 + 24) % 24;
	minute = (minute % 60 + 60) % 60;
	/* A 12-hour clock has no AM or PM, and no 0 before its hour */
	if (twelve) snprintf(out, n, "%d:%02d", hour % 12 ? hour % 12 : 12, minute);
	else snprintf(out, n, "%02d:%02d", hour, minute);
}

bool zy_clock(zy_app *app, char *out, size_t n)
{
	const char *form = getenv("ZY_CLOCK"), *said = getenv("ZY_TIME");
	int hour, minute;

	if (!out || !n) return false;
	out[0] = '\0';
	if (!app) return false;
	if (said && sscanf(said, "%2d:%2d", &hour, &minute) == 2 && hour >= 0 && hour < 24 && minute >= 0 && minute < 60) {
		/* The stand-in for a picture */
	} else {
		const time_t now = time(NULL);
		struct tm tm;

		if (!localtime_r(&now, &tm) || tm.tm_year + 1900 < 2026) return false;
		hour = tm.tm_hour;
		minute = tm.tm_min;
	}
	zy__clock_text(hour, minute, form && strcmp(form, "12") == 0, out, n);
	return true;
}

/* ---- The status bar ---- */

static float px(zy_app *app, float units)
{
	const float v = zy__pxf(app, units);

	return (float)(int)(v < 0 ? v - 0.5f : v + 0.5f);
}

/* The clock, each digit in the middle of a place as wide as the widest */
static void clock_draw(zy_app *app, const char *text)
{
	const int size = (int)(zy__pxf(app, CLOCK_SIZE) + 0.5f);
	const float mid = px(app, ROW_MID);
	float x = px(app, ZY_MARGIN);
	char one[2] = "0";
	int place = 0, w, i;

	for (i = 0; i < 10; i++) {
		one[0] = (char)('0' + i);
		w = zy__line_width(app, size, false, true, one, NULL);
		if (w > place) place = w;
	}
	for (; *text; text++) {
		const struct zy_line *line;
		const bool digit = *text >= '0' && *text <= '9';

		one[0] = *text;
		if (!(line = zy__line(app, size, false, true, one))) continue;
		zy__line_put_mid(app, line, x + (float)(digit ? (place - line->w) / 2 : 0), mid, app->look.theme.text);
		x += (float)(digit ? place : line->w);
	}
}

/* A bolt in the box at (x, y), in pixels: two triangles, one from its top
 * down to its waist and one from its waist down to its foot, `more` pixels
 * larger all round */
static void bolt(zy_app *app, float x, float y, float w, float h, float more, zy_color c)
{
	static const float UPPER[6] = { 0.62f, 0.0f, 0.0f, 0.58f, 0.60f, 0.58f };
	static const float LOWER[6] = { 0.38f, 1.0f, 1.0f, 0.42f, 0.40f, 0.42f };
	const float kx = (w + 2 * more) / w, ky = (h + 2 * more) / h;
	float a[6], b[6];
	int i;

	for (i = 0; i < 3; i++) {
		a[2 * i] = x + w / 2 + (UPPER[2 * i] - 0.5f) * w * kx;
		a[2 * i + 1] = y + h / 2 + (UPPER[2 * i + 1] - 0.5f) * h * ky;
		b[2 * i] = x + w / 2 + (LOWER[2 * i] - 0.5f) * w * kx;
		b[2 * i + 1] = y + h / 2 + (LOWER[2 * i + 1] - 0.5f) * h * ky;
	}
	zy__poly(app, a, 3, c);
	zy__poly(app, b, 3, c);
}

/* The body's outline: the body whole in its ink, and the ground inside it.
 * The bar is drawn on the theme's ground, which is also what shows through
 * the digits where they cross the fill. */
static void outline(zy_app *app, float x, float y, float w, float h, zy_color c)
{
	const float t = px(app, OUTLINE) < 1 ? 1 : px(app, OUTLINE), r = zy__pxf(app, ZY_RADIUS_CHIP);

	zy__round(app, x, y, w, h, r, 0, c);
	zy__round(app, x + t, y + t, w - 2 * t, h - 2 * t, r - t > 0 ? r - t : 0, 0, app->look.theme.ground);
}

static void battery_draw(zy_app *app, int percent, bool charging)
{
	const zy_theme *t = &app->look.theme;
	const char *icon = getenv("ZY_BATTERY_ICON");
	const bool bars = icon && (strcmp(icon, "bars") == 0 || strcmp(icon, "time") == 0);
	const bool low = !charging && percent <= LOW;
	const zy_color ink = low ? t->warning : t->text_soft;
	const zy_color level = low ? t->warning : charging ? t->accent_ink : t->text_soft;
	const int size = (int)(zy__pxf(app, CELL_SIZE) + 0.5f);
	const float mid = px(app, ROW_MID), edge = px(app, OUTLINE) < 1 ? 1 : px(app, OUTLINE);
	const float air = px(app, 1) < 1 ? 1 : px(app, 1);
	const bool clipped = SDL_RenderIsClipEnabled(app->renderer) == SDL_TRUE;
	float right = px(app, (float)(app->screen.units_w - ZY_MARGIN)), body_w = px(app, BODY_W), body_h = px(app, BODY_H);
	float x, y, fx, fy, fw, fh, most, shown;
	const struct zy_line *digits = NULL;
	char number[8];
	SDL_Rect clip, part;

	snprintf(number, sizeof number, "%d", percent);
	if (!bars && (digits = zy__line(app, size, true, true, number)) &&
	    (float)digits->w + px(app, NUM_AIR) > body_w)
		body_w = (float)digits->w + px(app, NUM_AIR);
	/* On a charger the bolt has the right end, and the battery its left */
	if (charging && !bars) {
		const float bw = zy__pxf(app, BOLT_W), bh = zy__pxf(app, BOLT_H);

		bolt(app, right - bw, mid - bh / 2, bw, bh, 0, t->accent_ink);
		right -= px(app, BESIDE);
	}
	x = right - px(app, TIP_W) - body_w;
	y = mid - body_h / 2;
	outline(app, x, y, body_w, body_h, ink);
	zy__round(app, right - px(app, TIP_W), mid - px(app, TIP_H) / 2, px(app, TIP_W), px(app, TIP_H), zy__pxf(app, 1.5f), 0, ink);

	/* The level: inside the outline with a little air, as wide as the
	 * charge, and never so thin it is not seen while there is any */
	fh = body_h - 2 * (edge + air);
	most = bars ? px(app, 35) : body_w - 2 * (edge + air);
	fx = bars ? x + (body_w - most) / 2 : x + edge + air;
	fy = y + edge + air;
	fw = (float)(int)(most * (float)percent / 100 + 0.5f);
	if (percent > 0 && fw < px(app, 5)) fw = px(app, 5);
	shown = low && percent <= CRITICAL && (zy__ms(app) / 1000) % 2 ? 0 : fw;
	if (shown > 0) zy__round(app, fx, fy, shown, fh, zy__pxf(app, bars ? 3 : 5) < shown / 2 ? zy__pxf(app, bars ? 3 : 5) : shown / 2, 0, level);

	if (digits) {
		/* The number in the body's middle: the ground's color where the
		 * fill is under it, the outline's ink past the fill's end */
		const float dx = (float)(int)(x + (body_w - (float)digits->w) / 2 + 0.5f);

		SDL_RenderGetClipRect(app->renderer, &clip);
		part.y = 0;
		part.h = app->screen.h;
		part.x = 0;
		part.w = (int)(fx + shown);
		SDL_RenderSetClipRect(app->renderer, &part);
		zy__line_put_mid(app, digits, dx, mid, t->ground);
		part.x = (int)(fx + shown);
		part.w = app->screen.w - part.x;
		SDL_RenderSetClipRect(app->renderer, &part);
		zy__line_put_mid(app, digits, dx, mid, ink);
		SDL_RenderSetClipRect(app->renderer, clipped ? &clip : NULL);
	} else if (charging) {
		/* The battery alone: the bolt over the body, cut out of what is
		 * behind it by half its stroke */
		const float bw = zy__pxf(app, BOLT_W / 0.8f), bh = zy__pxf(app, BOLT_H / 0.8f);

		bolt(app, x + (body_w - bw) / 2, mid - bh / 2, bw, bh, zy__pxf(app, 2), t->ground);
		bolt(app, x + (body_w - bw) / 2, mid - bh / 2, bw, bh, 0, t->accent_ink);
	}
}

void zy_statusbar(zy_app *app)
{
	char text[16];
	bool charging;
	int percent;

	if (!zy__can_draw(app, "zy_statusbar")) return;
	if (zy_clock(app, text, sizeof text)) clock_draw(app, text);
	if (zy_battery(app, &percent, &charging)) battery_draw(app, percent, charging);
}

/* SPDX-License-Identifier: MIT */
/* The pop-up line: a few words that come and go by themselves, as the
 * system's one-line message does (its design's sections on the notice and
 * the one-line message).
 *
 * A slab of the surface's color, 85% solid, inside a line of edge, at the
 * top of the screen under where the header is (no panel stands higher than
 * 96 units). One line makes it a pill; two lines, a box with a panel's
 * corners. Its words are in meta, in the text's color, centered. It comes
 * in ZY_MS_QUICK, stands for ZY_MS_HOLD_SHORT (two lines, ZY_MS_HOLD_LONG)
 * and goes in ZY_MS_FADE_OUT.
 *
 * zy_present draws it over the frame, so it stands over a question and the
 * keyboard too, and an app only says the words. */
#include "internal.h"

#include <zyper/tokens.h>

#include <SDL.h>

#include <stdio.h>
#include <string.h>

#define TOP    96
#define SOLID  217     /* 85% of 255 */
#define LINES  2

void zy_popup(zy_app *app, const char *utf8)
{
	if (!app) return;
	snprintf(app->popup, sizeof app->popup, "%s", utf8 ? utf8 : "");
	app->popup_ms = zy__ms(app);
}

void zy__popup_draw(zy_app *app)
{
	const zy_theme *t = &app->look.theme;
	const int pad_x = ZY_SPACE_5, pad_y = ZY_SPACE_2, most = app->screen.units_w - 2 * ZY_MARGIN - 2 * pad_x;
	const char *at[LINES];
	int len[LINES], n, i, px, widest = 0, w, h, x, hold;
	zy_color slab = t->surface, edge = t->edge;
	struct zy_pose was;
	bool semibold;
	Uint32 since;
	float alpha;

	if (!app->popup[0] || !app->renderer) return;
	px = zy__role_px(app, ZY_TEXT_META, &semibold);
	n = zy__wrap(app, px, semibold, app->popup, zy_px(app, most), at, len, LINES);
	if (n < 1) {
		/* No typeface to write it in */
		app->popup[0] = '\0';
		return;
	}
	if (n > LINES) n = LINES;
	hold = n > 1 ? ZY_MS_HOLD_LONG : ZY_MS_HOLD_SHORT;
	since = zy__ms(app) - app->popup_ms;
	if (since >= (Uint32)(ZY_MS_QUICK + hold + ZY_MS_FADE_OUT)) {
		app->popup[0] = '\0';
		return;
	}
	if (since < ZY_MS_QUICK) alpha = zy_ease(ZY_MS_QUICK_CURVE, (float)since / ZY_MS_QUICK);
	else if (since < (Uint32)(ZY_MS_QUICK + hold)) alpha = 1;
	else alpha = 1 - zy_ease(ZY_MS_FADE_OUT_CURVE, (float)(since - ZY_MS_QUICK - (Uint32)hold) / ZY_MS_FADE_OUT);

	for (i = 0; i < n; i++) {
		char line[sizeof app->popup];

		snprintf(line, sizeof line, "%.*s", len[i], at[i]);
		w = zy__line_width(app, px, semibold, false, line, NULL);
		if (w > widest) widest = w;
	}
	w = zy_units(app, widest) + 1 + 2 * pad_x;
	h = n * ZY_LINE_META + 2 * pad_y;
	x = (app->screen.units_w - w) / 2;
	slab.a = edge.a = SOLID;
	/* Whatever the app set for its own drawing is not this line's */
	was = app->pose;
	app->pose.k = 1;
	app->pose.ox = app->pose.oy = 0;
	app->pose.alpha = alpha;
	{
		const bool clipped = SDL_RenderIsClipEnabled(app->renderer) == SDL_TRUE;
		const float x0 = (float)zy_px(app, x), y0 = (float)zy_px(app, TOP), x1 = (float)zy_px(app, x + w), y1 = (float)zy_px(app, TOP + h);
		const float r = n > 1 ? zy__pxf(app, ZY_RADIUS_PANEL) : (y1 - y0) / 2, line_w = (float)(zy_px(app, ZY_RULE) < 1 ? 1 : zy_px(app, ZY_RULE));
		SDL_Rect clip;

		SDL_RenderGetClipRect(app->renderer, &clip);
		SDL_RenderSetClipRect(app->renderer, NULL);
		zy__round(app, x0, y0, x1 - x0, y1 - y0, r, 0, edge);
		zy__round(app, x0 + line_w, y0 + line_w, x1 - x0 - 2 * line_w, y1 - y0 - 2 * line_w, r - line_w, 0, slab);
		for (i = 0; i < n; i++) {
			const struct zy_line *line;
			char text[sizeof app->popup];

			snprintf(text, sizeof text, "%.*s", len[i], at[i]);
			if (!(line = zy__line(app, px, semibold, false, text))) continue;
			zy__line_put_mid(app, line, (float)(int)((x0 + x1 - (float)line->w) / 2),
			                 (float)(zy_px(app, TOP + pad_y + i * ZY_LINE_META) + zy_px(app, TOP + pad_y + (i + 1) * ZY_LINE_META)) / 2,
			                 t->text);
		}
		if (clipped) SDL_RenderSetClipRect(app->renderer, &clip);
	}
	app->pose = was;
}

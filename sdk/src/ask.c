/* SPDX-License-Identifier: MIT */
/* The question with two answers, as the system asks it, and the notice
 * with one.
 *
 * One panel over the screen, on the scrim: the action as its heading over a
 * rule, the question wrapped under it, and the two answers side by side,
 * each a raised slab. The safe answer is on the left with the cursor on it
 * and B's glyph before its word, since B gives it. The answer under the
 * cursor is the accent's fill, which glides between the two. An answer that
 * loses what no press brings back has its words in the warning's color
 * while the cursor is not on it.
 *
 * The measures are the system's: a panel of ZY_PANEL_W with ZY_MENU_PAD of
 * padding, the heading in label over ZY_MENU_PAD, the question in menu with
 * its lines a third of the padding apart, and in meta where that does not
 * fit over the answers; the slabs ZY_CONFIRM_INSET from the panel's edges
 * and ZY_CONFIRM_GAP apart, a row tall. Answers too long for their halves
 * are set in meta, and stand one over the other where that is still too
 * long, on as many lines as they need. Nothing is cut: a heading too long
 * for one line is broken onto more, and a question too long for the screen
 * even in meta moves through its room by itself.
 *
 * A notice is the same panel with one answer (zy_question's `other` left
 * out): one slab as wide as the two, under the cursor from the start, with
 * A's glyph before its word, since A and B both give it.
 *
 * A question whose two answers both do something has `back` set: B gives
 * neither, since B never starts work. The panel leaves with no answer
 * pressed in (ZY_ANSWER_BACK), and the safe answer's word has no glyph,
 * as B is not its button there.
 *
 * It ends three ways: with the safe answer, with the other, or cut short,
 * where the system took the app's turn before the player answered (a pause,
 * a quit, the second card gone out). Cut is no answer: ZY_ANSWER_CUT, and
 * the event that cut it is the app's next. An answer is the player's from
 * the press that took it: what the system says while the answer presses in
 * and the panel leaves ends those motions at once, is the app's next event
 * all the same, and the answer stands.
 *
 * It opens in ZY_MS_MOVE from 96% of its size; the answer taken presses in
 * ZY_MS_PRESS to ZY_CONFIRM_PRESS percent, then the panel leaves in
 * ZY_MS_EXIT. A press during that ends it at once: no motion makes anyone
 * wait. */
#include "internal.h"

#include <zyper/tokens.h>

#include <SDL.h>

#include <stdio.h>
#include <string.h>

/* A panel is never higher than this, clear of where a screen's header is */
#define TOP       96
#define OPEN_FROM 0.96f
#define LINES     24
/* A heading's lines, and an answer's where it stands alone on its row */
#define FEW       4
/* A question that moves through its room: how long it rests at each end,
 * and how fast it goes, in units a second */
#define REST_MS   1500
#define PACE      48

struct lay {
	int x, y, w, h;                  /* the panel */
	const char *head_at[FEW];
	int head_len[FEW], head_n, head_h;
	zy_text_role q_role;
	const char *q_at[LINES];
	int q_len[LINES], q_n, q_step, q_y, q_h;
	bool scroll;
	zy_text_role a_role;
	bool side;                       /* the answers side by side */
	bool one;                        /* a notice: the safe answer alone */
	int  key;                        /* the button whose glyph the safe answer carries */
	bool glyph;                      /* ...where this handheld has it */
	const char *a_at[2][FEW];        /* each answer's lines: one, side by side */
	int a_len[2][FEW], a_n[2];
	int slab[2][4];                  /* x, y, w, h */
};

static const char *str(const char *s)
{
	return s ? s : "";
}

static int text_w(zy_app *app, zy_text_role role, const char *s)
{
	int w = 0;

	zy_text_size(app, role, s, &w, NULL);
	return w;
}

static int size_of(zy_text_role role)
{
	return role == ZY_TEXT_LABEL ? ZY_TYPE_LABEL : role == ZY_TEXT_MENU ? ZY_TYPE_MENU : ZY_TYPE_META;
}

static int line_of(zy_text_role role)
{
	return role == ZY_TEXT_MENU ? ZY_LINE_MENU : ZY_LINE_META;
}

static int wrap(zy_app *app, zy_text_role role, const char *s, int w, const char **at, int *len, int most)
{
	bool semibold;
	const int px = zy__role_px(app, role, &semibold);

	return zy__wrap(app, px, semibold, s, zy_px(app, w), at, len, most);
}

/* What an answer needs of its slab: its word, the room at its ends, and B's
 * glyph before the safe one */
static int need(zy_app *app, const struct lay *l, zy_text_role role, const char *word, bool safe)
{
	return text_w(app, role, word) + 2 * ZY_CONFIRM_WORD_PAD +
	       (safe && l->glyph ? ZY_CONFIRM_GLYPH + ZY_CONFIRM_GLYPH_GAP : 0);
}

static void layout(zy_app *app, const zy_question *q, struct lay *l)
{
	const zy_screen *s = &app->screen;
	const int pad = ZY_MENU_PAD, wide = s->units_w - 2 * ZY_INSET;
	const int avail = s->units_h - TOP - ZY_INSET;
	const char *word[2];
	int full, half, answers, fixed, room, n, i, tall[2];
	float gw, gh;

	memset(l, 0, sizeof *l);
	l->w = ZY_PANEL_W < wide ? ZY_PANEL_W : wide;
	full = l->w - 2 * ZY_CONFIRM_INSET;
	half = (full - ZY_CONFIRM_GAP) / 2;

	/* The heading: one line, or more for an action too long for one */
	n = wrap(app, ZY_TEXT_LABEL, str(q->heading), l->w - 2 * pad, l->head_at, l->head_len, FEW);
	l->head_n = n > FEW ? FEW : n > 1 ? n : 1;
	if (!n) {
		l->head_at[0] = "";
		l->head_len[0] = 0;
	}
	l->head_h = ZY_TYPE_LABEL * l->head_n + pad;

	l->one = !q->other || !*q->other;
	l->key = l->one ? ZY_A : ZY_B;
	/* With `back`, B is not the safe answer's button: no glyph on its word */
	l->glyph = (l->one || !q->back) && zy__glyph_box(app, l->key, zy__pxf(app, ZY_CONFIRM_GLYPH), &gw, &gh);
	l->a_role = ZY_TEXT_MENU;
	l->side = !l->one;
	if (l->one) {
		/* One answer has the whole row */
		if (need(app, l, ZY_TEXT_MENU, str(q->safe), true) > full) l->a_role = ZY_TEXT_META;
	} else if (need(app, l, ZY_TEXT_MENU, str(q->safe), true) > half || need(app, l, ZY_TEXT_MENU, str(q->other), false) > half) {
		l->a_role = ZY_TEXT_META;
		if (need(app, l, ZY_TEXT_META, str(q->safe), true) > half || need(app, l, ZY_TEXT_META, str(q->other), false) > half) {
			l->side = false;
			if (need(app, l, ZY_TEXT_MENU, str(q->safe), true) <= full && need(app, l, ZY_TEXT_MENU, str(q->other), false) <= full)
				l->a_role = ZY_TEXT_MENU;
		}
	}
	/* Side by side an answer is one line. Alone on its row it is as many
	 * as its words need, and its slab grows with them. */
	word[0] = str(q->safe);
	word[1] = str(q->other);
	for (i = 0; i < 2; i++) {
		const int room_w = full - 2 * ZY_CONFIRM_WORD_PAD - (i == 0 && l->glyph ? ZY_CONFIRM_GLYPH + ZY_CONFIRM_GLYPH_GAP : 0);

		l->a_at[i][0] = word[i];
		l->a_len[i][0] = (int)strlen(word[i]);
		l->a_n[i] = 1;
		tall[i] = ZY_MENU_ROW;
		if (i == 1 && l->one) {
			l->a_n[i] = 0;
			tall[i] = 0;
			continue;
		}
		if (l->side || need(app, l, l->a_role, word[i], i == 0) <= full) continue;
		n = wrap(app, l->a_role, word[i], room_w, l->a_at[i], l->a_len[i], FEW);
		l->a_n[i] = n > FEW ? FEW : n > 1 ? n : 1;
		if (l->a_n[i] * line_of(l->a_role) + 2 * ZY_SPACE_2 > tall[i]) tall[i] = l->a_n[i] * line_of(l->a_role) + 2 * ZY_SPACE_2;
	}
	answers = l->side ? ZY_MENU_ROW : l->one ? tall[0] : tall[0] + ZY_RELATED + tall[1];

	/* Top to foot: the heading's band, its rule, half a padding, the
	 * question, half a padding, a rule, the answers an inset under it and
	 * an inset over the panel's foot */
	fixed = l->head_h + ZY_RULE + pad / 2 + pad / 2 + ZY_RULE + ZY_CONFIRM_INSET + answers + ZY_CONFIRM_INSET;
	room = avail - fixed;
	l->q_role = ZY_TEXT_MENU;
	l->q_step = ZY_TYPE_MENU + pad / 3;
	n = wrap(app, l->q_role, str(q->words), full, l->q_at, l->q_len, LINES);
	if (n * l->q_step > room) {
		l->q_role = ZY_TEXT_META;
		l->q_step = ZY_TYPE_META + pad / 3;
		n = wrap(app, l->q_role, str(q->words), full, l->q_at, l->q_len, LINES);
	}
	l->q_n = n > LINES ? LINES : n;
	l->q_h = l->q_n * l->q_step;
	if (l->q_h > room) {
		l->scroll = true;
		l->q_h = room / l->q_step * l->q_step;
		if (l->q_h < l->q_step) l->q_h = l->q_step;
	}
	l->h = fixed + l->q_h;
	l->x = (s->units_w - l->w) / 2;
	l->y = (s->units_h - l->h) / 2;
	if (l->y < TOP) l->y = TOP;
	l->q_y = l->y + l->head_h + ZY_RULE + pad / 2;
	for (i = 0; i < 2; i++) {
		const int top = l->q_y + l->q_h + pad / 2 + ZY_RULE + ZY_CONFIRM_INSET;

		l->slab[i][0] = l->x + ZY_CONFIRM_INSET + (l->side ? i * (half + ZY_CONFIRM_GAP) : 0);
		l->slab[i][1] = top + (l->side ? 0 : i * (tall[0] + ZY_RELATED));
		l->slab[i][2] = l->side ? half : full;
		l->slab[i][3] = tall[i];
	}
}

/* A box given in units, its edges on whole pixels */
static void box(zy_app *app, int x, int y, int w, int h, int radius, zy_color c)
{
	const float x0 = (float)zy_px(app, x), y0 = (float)zy_px(app, y);

	zy__round(app, x0, y0, (float)zy_px(app, x + w) - x0, (float)zy_px(app, y + h) - y0,
	          zy__pxf(app, (float)radius), 0, c);
}

/* `len` bytes at `s` as one line of `role`, its middle at `cx` units and
 * its capitals' middle at `mid` pixels */
static void line_at(zy_app *app, zy_text_role role, const char *s, int len, int cx, float mid, zy_color c)
{
	const struct zy_line *line;
	char buf[512];
	bool semibold;
	int px;

	if (len <= 0 || len >= (int)sizeof buf) return;
	memcpy(buf, s, (size_t)len);
	buf[len] = '\0';
	px = zy__role_px(app, role, &semibold);
	if ((line = zy__line(app, px, semibold, false, buf)))
		zy__line_put_mid(app, line, (float)(zy_px(app, cx) - line->w / 2), mid, c);
}

/* The middle of a line's capitals, for a line of `role` whose top is at
 * `top` units: two fifths of its size down */
static float cap_mid(zy_app *app, zy_text_role role, int top)
{
	return (float)zy_px(app, top) + (float)(zy__role_px(app, role, NULL) * 2 / 5);
}

struct state {
	int   sel;        /* the answer under the cursor */
	float fill;       /* where the fill is: 0 on the safe answer to 1 on the other */
	int   pressed;    /* the answer taken, pressing in; -1 for none */
	float press;      /* how far in, 0 to 1 */
	Uint32 ms;        /* since it opened */
};

static void answer(zy_app *app, const zy_question *q, const struct lay *l, const struct state *st, int i)
{
	const zy_theme *t = &app->look.theme;
	const int *r = l->slab[i];
	const bool on = st->sel == i, with_glyph = i == 0 && l->glyph;
	const float mid = (float)(zy_px(app, r[1]) + zy_px(app, r[1] + r[3])) / 2;
	const float glyph = with_glyph ? (float)zy_px(app, ZY_CONFIRM_GLYPH) : 0;
	const float gap = with_glyph ? (float)zy_px(app, ZY_CONFIRM_GLYPH_GAP) : 0;
	const float step = (float)zy_px(app, line_of(l->a_role));
	const zy_color ink = on ? t->on_accent : i == 1 && q->loses ? t->warning : t->text_soft;
	struct zy_pose was = app->pose;
	float gw = 0, gh, wide = 0, x;
	char line[FEW][256];
	bool semibold;
	int px, k, w;

	if (st->pressed == i)
		was = zy__pose_push(app, (float)zy_px(app, r[0] + r[2] / 2), mid,
		                    1 - (1 - (float)ZY_CONFIRM_PRESS / 100) * st->press, 1);
	box(app, r[0], r[1], r[2], r[3], ZY_RADIUS_ROW, t->raised);
	if (on) {
		/* The fill, at rest on this answer or on its way to it from the
		 * other: drawn with the answer the cursor is on, over both slabs */
		const int *a = l->slab[0], *b = l->slab[1];
		const float fx = (float)zy_px(app, a[0]) + ((float)zy_px(app, b[0]) - (float)zy_px(app, a[0])) * st->fill;
		const float fy = (float)zy_px(app, a[1]) + ((float)zy_px(app, b[1]) - (float)zy_px(app, a[1])) * st->fill;

		zy__round(app, fx, fy, (float)(zy_px(app, r[0] + r[2]) - zy_px(app, r[0])),
		          (float)(zy_px(app, r[1] + r[3]) - zy_px(app, r[1])), zy__pxf(app, ZY_RADIUS_ROW), 0, t->accent);
	}
	px = zy__role_px(app, l->a_role, &semibold);
	for (k = 0; k < l->a_n[i]; k++) {
		snprintf(line[k], sizeof line[k], "%.*s", l->a_len[i][k], l->a_at[i][k]);
		w = zy__line_width(app, px, semibold, false, line[k], NULL);
		if ((float)w > wide) wide = (float)w;
	}
	if (with_glyph) zy__glyph_box(app, l->key, glyph, &gw, &gh);
	/* The glyph, its gap and the words as one, in the slab's middle; the
	 * words' lines in the middle of their own width */
	x = (float)(int)((float)zy_px(app, r[0] + r[2] / 2) - (gw + gap + wide) / 2 + 0.5f);
	if (with_glyph) zy__glyph_put(app, l->key, x, mid, glyph, false, on);
	for (k = 0; k < l->a_n[i]; k++) {
		const struct zy_line *text = zy__line(app, px, semibold, false, line[k]);

		if (text)
			zy__line_put_mid(app, text, x + gw + gap + (float)(int)((wide - (float)text->w) / 2),
			                 mid + ((float)k - (float)(l->a_n[i] - 1) / 2) * step, ink);
	}
	zy__pose_pop(app, was);
}

static void panel(zy_app *app, const zy_question *q, const struct lay *l, const struct state *st)
{
	const zy_theme *t = &app->look.theme;
	const int pad = ZY_MENU_PAD, cx = l->x + l->w / 2;
	int i, off = 0;

	box(app, l->x, l->y, l->w, l->h, ZY_RADIUS_PANEL, t->edge);
	box(app, l->x + ZY_FRAME, l->y + ZY_FRAME, l->w - 2 * ZY_FRAME, l->h - 2 * ZY_FRAME,
	    ZY_RADIUS_PANEL - ZY_FRAME, t->surface);

	/* The heading in the middle of its band, over its rule */
	for (i = 0; i < l->head_n; i++)
		line_at(app, ZY_TEXT_LABEL, l->head_at[i], l->head_len[i], cx,
		        cap_mid(app, ZY_TEXT_LABEL, l->y + pad / 2 + i * ZY_TYPE_LABEL), t->text_soft);
	box(app, l->x + pad, l->y + l->head_h, l->w - 2 * pad, ZY_RULE, 0, t->edge);

	if (l->scroll) {
		/* More lines than its room: it rests, goes to its end, rests
		 * and comes back, inside the room alone */
		const int far = l->q_n * l->q_step - l->q_h, go = far * 1000 / PACE, turn = 2 * (REST_MS + go);
		const int at = (int)(st->ms % (Uint32)turn);
		const struct zy_pose *p = &app->pose;
		SDL_Rect room;

		if (at < REST_MS) off = 0;
		else if (at < REST_MS + go) off = (at - REST_MS) * PACE / 1000;
		else if (at < 2 * REST_MS + go) off = far;
		else off = far - (at - 2 * REST_MS - go) * PACE / 1000;
		room.x = (int)((float)zy_px(app, l->x) * p->k + p->ox);
		room.y = (int)((float)zy_px(app, l->q_y) * p->k + p->oy);
		room.w = (int)((float)zy_px(app, l->w) * p->k);
		room.h = (int)((float)zy_px(app, l->q_h) * p->k);
		SDL_RenderSetClipRect(app->renderer, &room);
	}
	for (i = 0; i < l->q_n; i++)
		line_at(app, l->q_role, l->q_at[i], l->q_len[i], cx,
		        cap_mid(app, l->q_role, l->q_y + i * l->q_step + (l->q_step - size_of(l->q_role)) / 2 - off),
		        t->text_dim);
	if (l->scroll) SDL_RenderSetClipRect(app->renderer, NULL);
	box(app, l->x + pad, l->q_y + l->q_h + pad / 2, l->w - 2 * pad, ZY_RULE, 0, t->edge);

	/* The answer the cursor is not on first, so the fill is over both */
	if (!l->one) answer(app, q, l, st, 1 - st->sel);
	answer(app, q, l, st, st->sel);
}

/* The picture the renderer holds, as a texture; NULL where it cannot be read */
static SDL_Texture *picture(zy_app *app)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, app->screen.w, app->screen.h, 32, SDL_PIXELFORMAT_ARGB8888);
	SDL_Texture *t = NULL;

	if (s && SDL_RenderReadPixels(app->renderer, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0)
		t = SDL_CreateTextureFromSurface(app->renderer, s);
	if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
	if (s) SDL_FreeSurface(s);
	return t;
}

/* The app's frame again, as it was when it asked */
static void under(zy_app *app, SDL_Texture *frame)
{
	const zy_color g = app->look.theme.ground;

	if (frame) {
		SDL_RenderCopy(app->renderer, frame, NULL, NULL);
	} else {
		SDL_SetRenderDrawColor(app->renderer, g.r, g.g, g.b, 255);
		SDL_RenderClear(app->renderer);
	}
}

bool zy__ask_safe_glyph(zy_app *app, const zy_question *question)
{
	struct lay l;

	if (!app || !question) return false;
	layout(app, question, &l);
	return l.glyph;
}

int zy_ask(zy_app *app, const zy_question *question)
{
	struct state st = { ZY_ANSWER_SAFE, 0, -1, 0, 0 };
	zy_event_type kept[ZY_LIFE];
	const bool clipped = app && app->renderer && SDL_RenderIsClipEnabled(app->renderer);
	int nkept = 0, taken = -1, i;
	Uint32 t0, fill_t0 = 0, press_t0 = 0;
	float fill_from = 0;
	bool cut = false, done = false;
	struct zy_modal modal;
	SDL_Texture *frame;
	SDL_Rect clip;
	Uint8 r, g, b, a;
	struct lay l;

	/* Not asked is not answered */
	if (!zy__can_draw(app, "zy_ask") || !question) return ZY_ANSWER_CUT;
	layout(app, question, &l);
	zy__modal_open(app, &modal);
	/* What the app set for its own drawing is put back as it was */
	SDL_GetRenderDrawColor(app->renderer, &r, &g, &b, &a);
	SDL_RenderGetClipRect(app->renderer, &clip);
	SDL_RenderSetClipRect(app->renderer, NULL);
	frame = picture(app);
	t0 = zy__ms(app);

	while (!done && !cut) {
		const Uint32 now = zy__ms(app);
		float open, close = 0, sx, sy;
		struct zy_pose was;
		zy_event ev;

		while (!cut && zy_poll(app, &ev)) {
			const bool move = !l.one && (ev.button == ZY_LEFT || ev.button == ZY_RIGHT ||
			                             (!l.side && (ev.button == ZY_UP || ev.button == ZY_DOWN)));

			if (zy__modal_cut(app, ev.type)) {
				/* The app's to answer, and at once: the question is over */
				if (nkept < ZY_LIFE) kept[nkept++] = ev.type;
				cut = true;
			} else if (ev.type == ZY_EV_RESUME || ev.type == ZY_EV_CARD) {
				/* Not the question's: the app's, after it */
				if (nkept < ZY_LIFE) kept[nkept++] = ev.type;
			} else if (ev.type != ZY_EV_DOWN) {
				continue;
			} else if (taken >= 0) {
				done = true;
			} else if (ev.button == ZY_B && !l.one && question->back) {
				/* B is neither answer here: out, with nothing started */
				taken = ZY_ANSWER_BACK;
			} else if (move || (ev.button == ZY_B && st.sel != ZY_ANSWER_SAFE)) {
				/* Left and Right go round the two; B goes to its own */
				fill_from = st.fill;
				fill_t0 = now;
				st.sel = ev.button == ZY_B ? ZY_ANSWER_SAFE : 1 - st.sel;
				if (ev.button == ZY_B) taken = ZY_ANSWER_SAFE;
			} else if (ev.button == ZY_A || ev.button == ZY_B) {
				taken = ev.button == ZY_B ? ZY_ANSWER_SAFE : st.sel;
			}
			if (taken >= 0 && st.pressed < 0) {
				st.pressed = taken;
				/* No answer presses in on the way back: the panel leaves at once */
				press_t0 = taken == ZY_ANSWER_BACK ? now - ZY_MS_PRESS : now;
			}
		}
		if (cut || done) break;

		st.ms = now - t0;
		open = zy_ease(ZY_MS_MOVE_CURVE, (float)st.ms / ZY_MS_MOVE);
		st.fill = fill_from + ((float)st.sel - fill_from) * zy_ease(ZY_MS_QUICK_CURVE, fill_t0 ? (float)(now - fill_t0) / ZY_MS_QUICK : 1);
		if (st.pressed >= 0) {
			const Uint32 since = now - press_t0;

			st.press = zy_ease(ZY_MS_PRESS_CURVE, (float)since / ZY_MS_PRESS);
			if (since >= ZY_MS_PRESS) close = zy_ease(ZY_MS_EXIT_CURVE, (float)(since - ZY_MS_PRESS) / ZY_MS_EXIT);
			if (since >= ZY_MS_PRESS + ZY_MS_EXIT) break;
		}

		under(app, frame);
		was = zy__pose_push(app, 0, 0, 1, open * (1 - close));
		zy__round(app, 0, 0, (float)app->screen.w, (float)app->screen.h, 0, 0, app->look.theme.scrim);
		zy__pose_pop(app, was);
		sx = (float)zy_px(app, l.x + l.w / 2);
		sy = (float)zy_px(app, l.y + l.h / 2);
		was = zy__pose_push(app, sx, sy, OPEN_FROM + (1 - OPEN_FROM) * open * (1 - close), open * (1 - close));
		panel(app, question, &l, &st);
		zy__pose_pop(app, was);
		zy_present(app);
	}

	/* The renderer holds the app's frame again, for the zy_present that
	 * follows the question in the app's own loop */
	under(app, frame);
	if (frame) SDL_DestroyTexture(frame);
	SDL_SetRenderDrawColor(app->renderer, r, g, b, a);
	if (clipped) SDL_RenderSetClipRect(app->renderer, &clip);
	/* The presses made in it go with it, and what the system said
	 * meanwhile is the app's next events, in the order it said them */
	zy__modal_close(app, &modal);
	for (i = nkept - 1; i >= 0; i--) zy__life_unpoll(app, kept[i]);
	/* An answer taken stands, whatever cut its leaving short */
	return taken >= 0 ? taken : cut ? ZY_ANSWER_CUT : ZY_ANSWER_SAFE;
}

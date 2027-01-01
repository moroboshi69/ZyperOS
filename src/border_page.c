/* SPDX-License-Identifier: GPL-3.0-only */
/* Borders on File Transfer's page, from the shelves. See src/border_page.h. */
#include "border_page.h"

#include "border_pic.h"
#include "border_share.h"
#include "db.h"
#include "dmodefit.h"
#include "dmodepreview.h"
#include "hare.h"
#include "home.h"
#include "panel.h"
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The picture on its way in, made the surface's size by `draws`: `placed`
 * keeps it as the made file of the picture that is on the card then */
static app *g_app;
static SDL_Surface *g_got;

static void got_free(void)
{
	if (g_got) SDL_FreeSurface(g_got);
	g_got = NULL;
}

/* The page's picture is one this handheld can draw. Decoded here, once, while
 * the page waits for its answer: a file with a PNG's head and end and no
 * picture between is refused before the card is written, and a large one is
 * never decoded again (src/border_own.h's made file). */
static bool draws(const char *png)
{
	int w, h;

	got_free();
	dmode_surface(&w, &h);
	g_got = border_own_surface(png, w, h);
	return g_got != NULL;
}

/* On the frame's own thread, as every answer of the page is (hare_poll) */
static void placed(const char *tag)
{
	char key[CFG_STR + 16];

	border_key(tag, key, sizeof key);
	db_set_str(db_dev(), key, border_id(BORDER_OWN));
	for (int i = 0; g_app && g_got && i < g_app->sys.count; i++) {
		const system_cfg *s = &g_app->sys.systems[i];
		char file[CFG_STR * 3], made[CFG_STR * 3], of[CFG_STR * 4];

		if (strcmp(s->tag, tag) || !border_own_path(s, file, sizeof file)) continue;
		border_own_made_path(s, made, sizeof made);
		border_own_key(file, g_got->w, g_got->h, of, sizeof of);
		border_own_made_put(g_got, made, of);
		break;
	}
	got_free();
}

/* Where the system's games stand, inside the screen; w 0 for one never played */
static void game_at(const app *a, int sys, int w, int h, border_sys *b)
{
	const char *tag = a->sys.systems[sys].tag;
	int sw, sh;
	bool known;
	double aspect;
	dmode_rect r;

	if (!dmode_source_of(tag, &sw, &sh)) return;
	aspect = dmode_shape_of(tag, &known);
	r = dmode_fit(DMODES[a->view[sys].dmode].name, sw, sh, known ? aspect : 0.0, w, h);
	b->x = r.x > 0 ? r.x : 0;
	b->y = r.y > 0 ? r.y : 0;
	b->w = (r.x + r.w < w ? r.x + r.w : w) - b->x;
	b->h = (r.y + r.h < h ? r.y + r.h : h) - b->y;
}

void border_page_card(app *a, bool on)
{
	static const hare_borders PAGE = { border_share_list, border_share_open, border_share_place, border_share_remove };
	const int kept = on ? sys_kept(a) : 0;
	border_sys *sys;
	int w, h, n = 0;

	hare_set_borders(NULL);
	border_share_end();
	got_free();
	g_app = on ? a : NULL;
	if (!on || !(sys = calloc((size_t)(kept > 0 ? kept : 1), sizeof *sys))) return;
	dmode_surface(&w, &h);
	for (int i = 0; i < kept; i++) {
		const system_cfg *s = &a->sys.systems[i];
		border_sys *b = &sys[n];

		/* The shelves that have Border's row (border_row_value) */
		if (!s->core[0] || is_mp4(s) || is_port(s) || a->view[i].owner || a->view[i].list.count <= 0) continue;
		snprintf(b->name, sizeof b->name, "%s", s->name);
		snprintf(b->folder, sizeof b->folder, "%s", s->folder);
		snprintf(b->tag, sizeof b->tag, "%s", s->tag);
		snprintf(b->icon, sizeof b->icon, "%s", home_art_key(s->tag));
		b->room = border_room_kept(a, i);
		game_at(a, i, w, h, b);
		n++;
	}
	border_share_begin(P_CARD, w, h, sys, n, draws, placed);
	free(sys);
	hare_set_borders(&PAGE);
}

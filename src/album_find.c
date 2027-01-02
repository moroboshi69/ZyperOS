/* SPDX-License-Identifier: GPL-3.0-only */
/* See album_find.h */
#include "album_find.h"

#include "../diatom/src/clipfile.h"
#include "album_screen.h"
#include "ds/layout.h"
#include "home.h"
#include "i18n.h"
#include "mpage.h"
#include "panel.h"
#include "private.h"
#include "search.h"
#include "ui.h"
#include "uisound.h"
#include "vidstill.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IN_SIGHT 4                 /* rows with a picture each, on a 4:3 canvas */

/* ---- the names clips were given, read while the words are typed ---------------------- */

typedef struct {
	const alb_item *it;            /* the page's, which holds still under the keyboard */
	int n;
	char (*own)[128];              /* "" for a clip with no name of its own */
	SDL_Thread *t;
	atomic_bool stop;
} names;

static int names_run(void *ctx)
{
	names *c = ctx;

	for (int i = 0; i < c->n && !atomic_load(&c->stop); i++) {
		char path[1536], meta[CLIP_META_MOST];
		FILE *f;

		if (c->it[i].lost) continue;
		album_path(&c->it[i], path, sizeof path);
		if (c->it[i].kind == ALB_CLIP) {
			if (clip_meta(path, meta, sizeof meta)) (void)clip_said(meta, "name", c->own[i], sizeof c->own[i]);
		} else if (c->it[i].kind == ALB_VIDEO && (f = fopen(path, "rb"))) {
			(void)vidstill_name(f, c->own[i], sizeof c->own[i]);
			fclose(f);
		}
	}
	return 0;
}

static void names_begin(names *c, const album_state *st)
{
	memset(c, 0, sizeof *c);
	c->it = st->it;
	c->n = st->n;
	if (!(c->own = calloc((size_t)st->n + 1, sizeof *c->own))) { c->n = 0; return; }
	if (!(c->t = SDL_CreateThread(names_run, "zyperos-names", c))) names_run(c);
}

static void names_wait(names *c)
{
	if (c->t) SDL_WaitThread(c->t, NULL);
	c->t = NULL;
}

static void names_end(names *c)
{
	atomic_store(&c->stop, true);
	names_wait(c);
	free(c->own);
}

/* ---- what was found ------------------------------------------------------------------- */

typedef struct { char *name, *words, *end; const alb_item *it; bool album; } hit;

static struct {
	album_state *st;
	hit *h;
	int n;
	ds_bottom_row *row;
	SDL_Texture **pic;
	bool *asked;
	int search;                    /* which one the workers' pictures are of: in what is asked of them, over the row */
	int waits;                     /* asked of them and not here */
} F;

#define ROWS (1 << 20)             /* more than a card has pictures */
#define ASK_MAX 8                  /* asked at once: the workers' queue drops its oldest (texload.c), and the page's are in it too */

static void found_free(void)
{
	for (int i = 0; i < F.n; i++) {
		free(F.h[i].name);
		free(F.h[i].words);
		free(F.h[i].end);
		if (F.pic && F.pic[i]) SDL_DestroyTexture(F.pic[i]);
	}
	free(F.h);
	free(F.row);
	free(F.pic);
	free(F.asked);
	F.h = NULL, F.row = NULL, F.pic = NULL, F.asked = NULL, F.n = 0;
	texload_unwant(ALBUM_FIND_SYS);
	F.search = (F.search + 1) % 1024;
	F.waits = 0;
}

static void add(hit *h, int *n, const alb_item *it, bool album, const char *name, const char *words, const char *end)
{
	hit x = { strdup(name), strdup(words), strdup(end), it, album };

	if (x.name && x.words && x.end) { h[(*n)++] = x; return; }
	free(x.name);
	free(x.words);
	free(x.end);
}

/* Everything `query` finds, best first */
static void find(album_state *st, const names *c, const char *query)
{
	const size_t most = (size_t)st->nal + (size_t)st->n + 1;
	hit *all = calloc(most, sizeof *all);
	sr_item *item = calloc(most, sizeof *item), *got = calloc(most, sizeof *got);
	bool *has = calloc(most, sizeof *has);
	int n = 0;

	found_free();
	if (all && item && got && has) {
		char words[512], end[96];
		int k;

		for (int i = 0; i < st->nal; i++) {
			const alb_album *al = &st->al[i];

			if ((al->kind != ALB_A_GAME && al->kind != ALB_A_FOLDER) || al->first < 0) continue;
			snprintf(words, sizeof words, "%s %s", st->al_name[i], al->game);
			snprintf(end, sizeof end, TN(S_ALBUM_COUNT, al->count), al->count);
			add(all, &n, &st->it[al->first], true, st->al_name[i], words, end);
		}
		for (int i = 0; i < st->n; i++) {
			const alb_item *it = &st->it[i];
			const char *base = alb_base(it), *dot = strrchr(base, '.');

			album_when_words(it->when, end, sizeof end);
			if (it->kind == ALB_PIC) {
				snprintf(words, sizeof words, "%.*s", (int)(dot ? dot - base : (long)strlen(base)), base);
				add(all, &n, it, false, words, words, end);
			} else if (i < c->n && c->own[i][0]) {
				add(all, &n, it, false, c->own[i], c->own[i], end);
			}
		}
		for (int i = 0; i < n; i++) item[i] = (sr_item){ all[i].name, all[i].words, 0, i };
		k = sr_search(query, item, n, got, n);
		F.h = calloc((size_t)k + 1, sizeof *F.h);
		F.row = calloc((size_t)k + 1, sizeof *F.row);
		F.pic = calloc((size_t)k + 1, sizeof *F.pic);
		F.asked = calloc((size_t)k + 1, sizeof *F.asked);
		for (int i = 0; F.h && F.row && F.pic && F.asked && i < k; i++) {
			F.h[F.n] = all[got[i].game];
			F.row[F.n] = (ds_bottom_row){ .word = F.h[F.n].name, .value = F.h[F.n].end };
			F.n++;
			has[got[i].game] = true;
		}
	}
	for (int i = 0; i < n; i++) {
		if (has[i]) continue;
		free(all[i].name);
		free(all[i].words);
		free(all[i].end);
	}
	free(has);
	free(got);
	free(item);
	free(all);
}

/* ---- the list --------------------------------------------------------------------------- */

void album_find_got(SDL_Renderer *r, texload_got *g)
{
	const int i = g->idx % ROWS;
	const bool ours = g->idx / ROWS == F.search;

	if (ours && F.waits > 0) F.waits--;
	if (ours && g->surf && F.pic && i < F.n && !F.pic[i]) F.pic[i] = SDL_CreateTextureFromSurface(r, g->surf);
	if (!g->surf) return;
	if (g->card) ui_card_free(g->surf);
	else SDL_FreeSurface(g->surf);
}

/* Each pass: the rows in sight, and the ones beside them, have their pictures */
static void rows_now(bottom_run *b)
{
	static key_hint key[2];
	const int top = ds_bottom_menu_top(&b->m);

	key[0] = (key_hint){ "A", T(F.h[b->m.sel].album ? S_GAMES_OPEN : S_GAMES_VIEW) };
	key[1] = (key_hint){ "B", T(S_GAMES_BACK) };
	b->m.key = key;
	b->m.nkeys = 2;
	for (int i = SDL_max(0, top - 2); i < F.n && i < top + IN_SIGHT + 2; i++) {
		char path[1536];
		int w, h;

		if (!F.asked[i] && !F.h[i].it->lost) {
			album_path(F.h[i].it, path, sizeof path);
			if (!texload_running()) F.pic[i] = album_load_now(F.st->a->r, path, 256, &w, &h), F.asked[i] = true;
			else if (F.waits < ASK_MAX && texload_want_fit(ALBUM_FIND_SYS, F.search * ROWS + i, path, 256)) F.asked[i] = true, F.waits++;
		}
		F.row[i].pic = F.pic[i];
	}
}

static int results(album_state *st, void (*under)(app *a, void *ctx), const char *query)
{
	char title[160];
	bottom_run b = { .under = under, .under_ctx = st, .live = true, .rows = rows_now };

	snprintf(title, sizeof title, "%s: %s", T(S_MP4_SEARCH), private_name(query));
	b.m = (ds_bottom_menu){ .title = title, .row = F.row, .nrows = F.n, .most = IN_SIGHT, .pics = true };
	return bottom_menu_run(st->a, &b, true);
}

album_found album_find(album_state *st, void (*under)(app *a, void *ctx), char *path, size_t n)
{
	static char query[64];
	app *a = st->a;
	album_found out = ALBUM_FIND_NONE;
	names c;

	F.st = st;
	names_begin(&c, st);
	while (a->running && !want_quit) {
		const kb_result kr = keyboard_search(a, T(S_MP4_SEARCH), query, (int)sizeof query);
		int k;

		if (kr == KB_POWER) { power_off(a); out = ALBUM_FIND_GONE; break; }
		if (kr != KB_ACCEPT || !query[0]) break;
		names_wait(&c);
		find(st, &c, query);
		if (!F.n) {
			char msg[192];

			uisound_play(DS_SOUND_DENY);
			snprintf(msg, sizeof msg, T(S_MP4_ALL_SEARCH_NONE), private_name(query));
			result_message(a, T(S_MP4_SEARCH), msg);
			continue;
		}
		k = results(st, under, query);
		if (k == BOTTOM_GONE) { out = ALBUM_FIND_GONE; break; }
		if (k < 0) continue;               /* B: the words again */
		snprintf(path, n, "%s", F.h[k].it->path);
		out = F.h[k].album ? ALBUM_FIND_ALBUM : ALBUM_FIND_ONE;
		break;
	}
	found_free();
	names_end(&c);
	return a->running ? out : ALBUM_FIND_GONE;
}

void album_find_shot(album_state *st, void (*under)(app *a, void *ctx), const char *query)
{
	names c;

	F.st = st;
	names_begin(&c, st);
	names_wait(&c);
	find(st, &c, query);
	if (F.n) results(st, under, query);
	names_end(&c);
}

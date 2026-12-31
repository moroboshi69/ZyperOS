/* SPDX-License-Identifier: GPL-3.0-only */
/* MP4's Search. See src/found_screen.h. */
#include "found_screen.h"

#include "../diatom/src/clipfile.h"
#include "album_read.h"
#include "album_screen.h"
#include "ds/pixel.h"
#include "keyboard.h"
#include "mp4_screen.h"
#include "mp4browse.h"
#include "mp4idx.h"
#include "mp4thumb.h"
#include "mpage.h"
#include "music_screen.h"
#include "nowplaying_screen.h"
#include "panel.h"
#include "private.h"
#include "search.h"
#include "theme.h"
#include "uisound.h"
#include "video_screen.h"
#include "vidstill.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- the card's pictures, read while the words are typed ------------------------------ */

typedef struct {
	SDL_Thread *t;
	atomic_bool stop, done;
	SDL_mutex *mu;         /* over rd, which is gone once it was taken */
	album_reader *rd;
	alb_item *it, *del;
	int n, ndel;
	char (*own)[128];      /* a clip's name of its own, "" none */
} pics;

static int pics_run(void *ctx)
{
	pics *c = ctx;

	(void)album_read_done(c->rd, SDL_MUTEX_MAXWAIT);
	SDL_LockMutex(c->mu);
	if (!album_read_take(c->rd, &c->it, &c->n, &c->del, &c->ndel)) c->n = 0;
	c->rd = NULL;
	SDL_UnlockMutex(c->mu);
	c->own = calloc((size_t)c->n + 1, sizeof *c->own);
	for (int i = 0; c->own && i < c->n && !atomic_load(&c->stop); i++) {
		char path[LIB_PATH], meta[CLIP_META_MOST];
		FILE *f;

		if (c->it[i].lost) continue;
		snprintf(path, sizeof path, "%s/%s", P_CARD, c->it[i].path);
		if (c->it[i].kind == ALB_CLIP) {
			if (clip_meta(path, meta, sizeof meta)) (void)clip_said(meta, "name", c->own[i], sizeof c->own[i]);
		} else if (c->it[i].kind == ALB_VIDEO && (f = fopen(path, "rb"))) {
			(void)vidstill_name(f, c->own[i], sizeof c->own[i]);
			fclose(f);
		}
	}
	atomic_store(&c->done, true);
	return 0;
}

static void pics_begin(app *a, pics *c)
{
	memset(c, 0, sizeof *c);
	c->mu = SDL_CreateMutex();
	if (!(c->rd = album_read_start(a))) { atomic_store(&c->done, true); return; }
	if (!(c->t = SDL_CreateThread(pics_run, "zyperos-found", c))) pics_run(c);
}

static void pics_wait(pics *c)
{
	if (c->t) SDL_WaitThread(c->t, NULL);
	c->t = NULL;
}

static void pics_end(pics *c)
{
	atomic_store(&c->stop, true);
	SDL_LockMutex(c->mu);
	if (c->rd) album_read_stop(c->rd);
	SDL_UnlockMutex(c->mu);
	pics_wait(c);
	free(c->it);
	free(c->del);
	free(c->own);
	if (c->mu) SDL_DestroyMutex(c->mu);
	memset(c, 0, sizeof *c);
}

/* ---- what was found -------------------------------------------------------------------- */

typedef enum { FK_SONG, FK_VIDEO, FK_BOOK, FK_GAME, FK_CLIP, FK_FOLDER, FK_PHOTO } found_kind;

typedef struct {
	found_kind kind;
	int a, b;              /* a song's track; a video's album and episode; a book's album */
	char *name, *words;    /* what it is called, and what it is found by */
	char *end;
	char path[256];        /* a capture's or a photo's; of a game's and a folder's, its newest */
	bool immich;
} found_row;

typedef struct {
	const char *query;
	pics *pics;
	alb_album *al;         /* room for the albums, while a list is made */
	found_row *row;        /* best first */
	int n;
	int *in[FOUND_TABS], count[FOUND_TABS];   /* each tab's, by their places in row */
	bool reading;          /* the pictures are read again */
} found;

/* Favorites, the games or the folders, and Recently Deleted, at most */
#define FOUND_ALBUMS 1024

typedef struct { found *f; found_tab tab; } found_page;

static found_tab tab_of(found_kind k)
{
	return k == FK_SONG ? FOUND_MUSIC : k == FK_VIDEO ? FOUND_VIDEOS : k == FK_GAME || k == FK_CLIP ? FOUND_CAPTURES
	     : k == FK_FOLDER || k == FK_PHOTO ? FOUND_PHOTOS : FOUND_ALL;
}

static void rows_free(found *f)
{
	for (int i = 0; i < f->n; i++) {
		free(f->row[i].name);
		free(f->row[i].words);
		free(f->row[i].end);
	}
	free(f->row);
	f->row = NULL;
	f->n = 0;
	for (int t = 0; t < FOUND_TABS; t++) {
		free(f->in[t]);
		f->in[t] = NULL;
		f->count[t] = 0;
	}
}

static void add(found_row *row, int *n, found_row x, const char *name, const char *words, const char *end)
{
	x.name = strdup(name);
	x.words = strdup(words);
	x.end = strdup(end);
	if (x.name && x.words && x.end) { row[(*n)++] = x; return; }
	free(x.name);
	free(x.words);
	free(x.end);
}

static void add_songs(found_row *row, int *n)
{
	const ms_lib *m = mp4_songs();

	for (int i = 0; m && i < m->nsongs; i++) {
		const ms_song *g = &m->songs[m->az[i]];
		char words[400], end[240], len[24] = "";

		snprintf(words, sizeof words, "%s %s %s", g->artist, g_mp4.albums[g->album].name, g->title);
		if (g->ms > 0) mmss(len, sizeof len, g->ms / 1000.0);
		snprintf(end, sizeof end, "%s%s%s", g->artist, g->artist[0] && len[0] ? " \xc2\xb7 " : "", len);
		add(row, n, (found_row){ .kind = FK_SONG, .a = g->track }, g->title, words, end);
	}
}

static void add_videos(const char *query, found_row *row, int *n)
{
	video_hit *hit = calloc((size_t)g_mp4.nalbums + (size_t)g_mp4.ntracks + 1, sizeof *hit);
	const int k = hit ? video_found(query, hit) : 0;

	for (int i = 0; i < k; i++) {
		char name[200], end[240];

		video_hit_words(hit[i], name, sizeof name, end, sizeof end);
		/* Found by its show or its artist too: what was typed is in its words */
		add(row, n, (found_row){ .kind = FK_VIDEO, .a = hit[i].al, .b = hit[i].ep }, name, query, end);
	}
	free(hit);
}

static void add_books(found_row *row, int *n)
{
	for (int al = 0; al < g_mp4.nalbums; al++) {
		const char *author;
		char words[400];

		if (!g_mp4.albums[al].book) continue;
		author = g_mp4.artists[mp4_artist_of(al)].name;
		snprintf(words, sizeof words, "%s %s", author, g_mp4.albums[al].name);
		add(row, n, (found_row){ .kind = FK_BOOK, .a = al }, g_mp4.albums[al].name, words, author);
	}
}

static void add_pics(app *a, found *f, found_row *row, int *n)
{
	const pics *c = f->pics;
	char name[192], words[400], end[200], when[80];

	for (int s = ALB_CAPTURES; s <= ALB_PHOTOS && f->al; s++) {
		const int k = alb_albums((alb_section)s, c->it, c->n, NULL, 0, f->al, FOUND_ALBUMS);

		for (int i = 0; i < k; i++) {
			const alb_album *al = &f->al[i];
			found_row x = { .kind = s == ALB_CAPTURES ? FK_GAME : FK_FOLDER };
			char many[64];

			if ((al->kind != ALB_A_GAME && al->kind != ALB_A_FOLDER) || al->first < 0) continue;
			snprintf(x.path, sizeof x.path, "%s", c->it[al->first].path);
			x.immich = alb_from_immich(&c->it[al->first]);
			if (al->kind == ALB_A_GAME) album_game_name(a, &c->it[al->first], name, sizeof name);
			else snprintf(name, sizeof name, "%s", al->game);
			snprintf(words, sizeof words, "%s %s", name, al->game);
			snprintf(many, sizeof many, al->kind == ALB_A_GAME ? TN(S_MP4_N_CAPTURES, al->count) : TN(S_IMMICH_PHOTOS, al->count), al->count);
			snprintf(end, sizeof end, "%s \xc2\xb7 %s", T(al->kind == ALB_A_GAME ? S_GAMEMENU_TAB_GAME : S_ALBUM_NAME), many);
			add(row, n, x, name, words, end);
		}
	}
	for (int i = 0; i < c->n; i++) {
		const alb_item *it = &c->it[i];
		found_row x = { .kind = it->kind == ALB_PIC ? FK_PHOTO : FK_CLIP };

		if (it->kind == ALB_SHOT) continue;
		snprintf(x.path, sizeof x.path, "%s", it->path);
		x.immich = alb_from_immich(it);
		album_when_words(it->when, when, sizeof when);
		if (it->kind == ALB_PIC) {
			const char *base = alb_base(it), *dot = strrchr(base, '.');

			snprintf(name, sizeof name, "%.*s", (int)(dot ? dot - base : (long)strlen(base)), base);
			add(row, n, x, name, name, when);
			continue;
		}
		album_game_name(a, it, name, sizeof name);
		snprintf(words, sizeof words, "%s %s", c->own ? c->own[i] : "", name);
		snprintf(end, sizeof end, "%s \xc2\xb7 %s", T(S_MP4_HINT_CLIP), when);
		add(row, n, x, c->own && c->own[i][0] ? c->own[i] : name, words, end);
	}
}

/* Everything `f->query` finds, best first */
static void find(app *a, found *f)
{
	const ms_lib *m = mp4_songs();
	const size_t most = (size_t)(m ? m->nsongs : 0) + (size_t)g_mp4.nalbums * 2 + (size_t)g_mp4.ntracks +
	                    2 * (size_t)f->pics->n + 1;
	found_row *all = calloc(most, sizeof *all);
	sr_item *item = calloc(most, sizeof *item), *hit = calloc(most, sizeof *hit);
	bool *has = calloc(most, sizeof *has);
	int n = 0, k = 0;

	rows_free(f);
	f->al = calloc(FOUND_ALBUMS, sizeof *f->al);
	if (all && item && hit && has) {
		add_songs(all, &n);
		add_videos(f->query, all, &n);
		add_books(all, &n);
		add_pics(a, f, all, &n);
		for (int i = 0; i < n; i++) item[i] = (sr_item){ all[i].name, all[i].words, 0, i };
		k = sr_search(f->query, item, n, hit, n);
		if ((f->row = calloc((size_t)k + 1, sizeof *f->row)))
			for (int i = 0; i < k; i++) {
				f->row[f->n++] = all[hit[i].game];
				has[hit[i].game] = true;
			}
	}
	for (int i = 0; i < n; i++) {
		if (has[i]) continue;
		free(all[i].name);
		free(all[i].words);
		free(all[i].end);
	}
	for (int t = 0; t < FOUND_TABS; t++) {
		if (!(f->in[t] = calloc((size_t)f->n + 1, sizeof **f->in))) continue;
		for (int i = 0; i < f->n; i++)
			if (t == FOUND_ALL || (int)tab_of(f->row[i].kind) == t) f->in[t][f->count[t]++] = i;
	}
	free(f->al);
	f->al = NULL;
	free(has);
	free(hit);
	free(item);
	free(all);
}

/* ---- the page ---------------------------------------------------------------------------- */

static const found_row *row_at(const found_page *p, int i) { return &p->f->row[p->f->in[p->tab][i]]; }

static int page_count(mpage *p)
{
	found_page *c = p->ctx;
	found *f = c->f;

	/* A capture was opened, and may be gone or have another name */
	if (f->reading && atomic_load(&f->pics->done)) {
		f->reading = false;
		pics_wait(f->pics);
		find(p->a, f);
		if (p->cursor >= f->count[c->tab]) p->cursor = f->count[c->tab] ? f->count[c->tab] - 1 : 0;
	}
	return f->count[c->tab];
}

static const char *page_name(void *ctx, int i) { return row_at(ctx, i)->name; }
static const char *page_end(void *ctx, int i) { return row_at(ctx, i)->end; }

static void page_lead(void *ctx, SDL_Renderer *r, int i, SDL_Rect box, bool focus, SDL_Color ink)
{
	static const ds_pixel MARK[] = {
		[FK_SONG] = DS_PIXEL_MP4_SONGS, [FK_VIDEO] = DS_PIXEL_MP4_FILMS, [FK_BOOK] = DS_PIXEL_MP4_CHAPTERS,
		[FK_GAME] = DS_PIXEL_SHUTTER, [FK_CLIP] = DS_PIXEL_SHUTTER, [FK_FOLDER] = DS_PIXEL_FOLDER, [FK_PHOTO] = DS_PIXEL_SHUTTER,
	};
	const found_row *x = row_at(ctx, i);
	const bool square = x->kind == FK_SONG || x->kind == FK_BOOK;
	const int w = square ? DS_ROWS_THUMB : DS_VIDEO_THUMB;
	const SDL_Rect pic = { box.x + (DS_VIDEO_THUMB - w) / 2, box.y + (box.h - DS_ROWS_THUMB) / 2, w, DS_ROWS_THUMB };
	SDL_Texture *t = NULL;

	(void)focus;
	(void)ink;
	if (square) {
		t = mp4thumb(g_mpage_app, x->kind == FK_BOOK ? x->a : ml_album_of(&g_mp4, g_mp4.tracks[x->a].path), MPAGE_THUMB_PX);
	} else if (x->kind == FK_VIDEO) {
		t = video_hit_picture(g_mpage_app, (video_hit){ x->a, x->b });
	} else {
		char path[LIB_PATH];

		if (x->immich) private_mark();
		snprintf(path, sizeof path, "%s/%s", P_CARD, x->path);
		t = mp4thumb_file(g_mpage_app, path, MPAGE_QUAD_PX);
	}
	if (t) { mb_image_in(r, t, pic, DS_RADIUS_CHIP, true); return; }
	ui_round_rect(r, &pic, DS_RADIUS_CHIP, ui_col(theme()->raised, 255));
	mb_glyph(r, MARK[x->kind], pic.x + pic.w / 2, pic.y + pic.h / 2, pic.h * 2 / 3);
}

static bool opens(const found_row *x)
{
	return x->kind == FK_GAME || x->kind == FK_FOLDER || (x->kind == FK_VIDEO && x->b < 0);
}

/* A game, a folder and a show open; they have no Details here */
static bool page_keys(const mpage *p)
{
	return !opens(row_at(p->ctx, p->cursor));
}

static int page_hints(mpage *p, key_hint *h)
{
	int n = 0;

	h[n++] = (key_hint){ "B", T(S_CONTROLS_BACK) };
	if (p->n) {
		const found_row *x = row_at(p->ctx, p->cursor);

		h[n++] = (key_hint){ "A", T(opens(x) ? S_GAMES_OPEN : x->kind == FK_PHOTO ? S_GAMES_VIEW : S_MP4_HINT_PLAY) };
		if (!opens(x)) h[n++] = (key_hint){ "X", T(S_GAMES_DETAILS) };
	}
	return n;
}

/* The pictures are read again behind the page, which has the old list till then */
static void read_again(app *a, found *f)
{
	pics_end(f->pics);
	pics_begin(a, f->pics);
	f->reading = true;
}

static bool page_accept(app *a, mpage *p, mp4_exit *how)
{
	found_page *c = p->ctx;
	found *f = c->f;
	const found_row *x = row_at(c, p->cursor);
	const alb_section s = tab_of(x->kind) == FOUND_PHOTOS ? ALB_PHOTOS : ALB_CAPTURES;
	mp4_exit got;

	if (x->kind == FK_SONG) {
		int *tracks = calloc((size_t)f->n + 1, sizeof *tracks), n = 0;
		bool leave;

		for (int i = 0; tracks && i < f->n; i++)
			if (f->row[i].kind == FK_SONG) tracks[n++] = f->row[i].a;
		leave = tracks && music_tracks_play(a, tracks, n, x->a, how);
		free(tracks);
		return leave;
	}
	if (x->kind == FK_VIDEO) return mpage_after(a, video_hit_open(a, (video_hit){ x->a, x->b }), how);
	if (x->kind == FK_BOOK) return mpage_after(a, mp4_home_book(a, x->a, false), how);
	got = opens(x) ? album_page_whole(a, s, x->path) : album_page_on(a, s, x->path, false);
	read_again(a, f);
	return mpage_after(a, got, how);
}

static bool page_x(app *a, mpage *p, mp4_exit *how)
{
	found_page *c = p->ctx;
	const found_row *x;
	mp4_exit got;

	if (!p->n) return false;
	x = row_at(c, p->cursor);
	if (x->kind == FK_SONG) return music_song_more(a, p, g_mp4.tracks[x->a].path, how);
	if (x->kind == FK_VIDEO) return video_item_more(a, p, x->a, x->b, NULL, 0, how);
	if (x->kind == FK_BOOK) return mpage_after(a, mp4_book_more(a, x->a, false, mpage_under, p), how);
	got = album_page_on(a, tab_of(x->kind) == FOUND_PHOTOS ? ALB_PHOTOS : ALB_CAPTURES, x->path, true);
	read_again(a, c->f);
	return mpage_after(a, got, how);
}

/* ---- its tabs ------------------------------------------------------------------------------ */

static ds_tabs   g_tabs;
static found_tab g_tab[FOUND_TABS];    /* which each of them is */

static const char *tab_name(int i)
{
	static const str_id NAME[FOUND_TABS] = {
		[FOUND_ALL] = S_ALBUM_ALL, [FOUND_MUSIC] = S_SYSMENU_MP4_MUSIC, [FOUND_VIDEOS] = S_SYSMENU_MP4_VIDEOS,
		[FOUND_CAPTURES] = S_ALBUM_CAPTURES, [FOUND_PHOTOS] = S_ALBUM_PHOTOS,
	};

	return T(NAME[g_tab[i]]);
}

/* A tab is a page of its own: this one is left for it */
static bool tab_turn(mpage *p, int dir)
{
	return p->turned = ds_tabs_turn(&g_tabs, dir, plat_now_ms());
}

static mp4_exit tab_page(app *a, found *f, found_tab tab, const video_tabs *tabs)
{
	found_page c = { f, tab };
	mpage p = {
		.ctx = &c, .a = a, .help = HELP_SEARCH, .count = page_count, .name_of = page_name, .end_of = page_end, .lead = page_lead,
		.layout = tabs ? mpage_wide_tabs : mpage_wide, .hints = page_hints, .accept = page_accept, .x_key = page_x, .keys_on = page_keys,
		.row_h = DS_LIST_ROW, .lead_w = DS_VIDEO_THUMB + DS_ROWS_LEAD_GAP, .empty = T(S_ALBUM_EMPTY),
	};

	if (tab == FOUND_VIDEOS) return video_found_page(a, f->query, tabs);
	if (tab == FOUND_MUSIC) {
		int *tracks = calloc((size_t)f->n + 1, sizeof *tracks);
		mp4_exit got = MP4_BACK;

		for (int i = 0; tracks && i < f->count[tab]; i++) tracks[i] = f->row[f->in[tab][i]].a;
		if (tracks) got = music_found_page(a, f->query, tracks, f->count[tab], tabs);
		free(tracks);
		return got;
	}
	snprintf(p.heading, sizeof p.heading, "MP4 / %s%s%s", T(S_MP4_SEARCH), tabs ? " / " : "", tabs ? tab_name(g_tabs.at) : "");
	if (tabs) {
		p.tabs = tabs->tabs;
		p.turn = tabs->turn;
	}
	p.title = private_name(f->query);
	if (g_mpage_shot >= 0) p.cursor = g_mpage_shot;
	g_mpage_app = a;
	return mpage_run(a, &p);
}

/* A tab for each kind that has something, and All before them; with one kind
 * alone, that */
static mp4_exit pages(app *a, found *f, found_tab from)
{
	const video_tabs vt = { &g_tabs, tab_turn };
	const unsigned gen = g_mp4_gen;
	mp4_exit got;
	int n = 1, at;

	g_tab[0] = FOUND_ALL;
	for (int t = FOUND_MUSIC; t < FOUND_TABS; t++)
		if (f->count[t]) g_tab[n++] = (found_tab)t;
	if (n == 2 && f->count[g_tab[1]] == f->n) return tab_page(a, f, g_tab[1], NULL);
	if (n == 1) return tab_page(a, f, FOUND_ALL, NULL);
	g_tabs = (ds_tabs){ .count = n, .name = tab_name, .ends = true };
	for (int i = 0; i < n; i++)
		if (g_tab[i] == from) g_tabs.at = g_tabs.from = i;
	do {
		at = g_tabs.at;
		got = tab_page(a, f, g_tab[at], &vt);
	} while (got == MP4_BACK && at != g_tabs.at && gen == g_mp4_gen);
	return got;
}

mp4_exit found_search(app *a, found_tab from)
{
	static char query[64];
	const unsigned gen = g_mp4_gen;
	pics c;
	found f = { .query = query, .pics = &c };
	mp4_exit got = MP4_BACK;

	pics_begin(a, &c);
	while (got == MP4_BACK && a->running && !want_quit && !g_mp4_gone) {
		const kb_result kr = keyboard_search(a, T(S_MP4_SEARCH), query, (int)sizeof query);
		char msg[192];

		if (kr == KB_POWER) { power_off(a); got = MP4_CLOSE; break; }
		if (kr != KB_ACCEPT || !query[0]) break;
		/* The library read again under the keyboard */
		if (g_mp4_gen != gen) { got = MP4_REBUILT; break; }
		pics_wait(&c);
		f.reading = false;
		find(a, &f);
		if (f.n) { got = pages(a, &f, from); continue; }
		uisound_play(DS_SOUND_DENY);
		snprintf(msg, sizeof msg, T(S_MP4_ALL_SEARCH_NONE), private_name(query));
		result_message(a, T(S_MP4_SEARCH), msg);
	}
	rows_free(&f);
	pics_end(&c);
	return got;
}

void found_shot(app *a, const char *query, found_tab tab)
{
	pics c;
	found f = { .query = query, .pics = &c };

	pics_begin(a, &c);
	pics_wait(&c);
	find(a, &f);
	pages(a, &f, tab);
	rows_free(&f);
	pics_end(&c);
}

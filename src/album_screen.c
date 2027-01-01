/* SPDX-License-Identifier: GPL-3.0-only */
/* Album's page. See src/album_screen.h. */
#include "../diatom/src/clipfile.h"
#include "album_screen.h"

#include "album_immich.h"
#include "album_state.h"
#include "album_show.h"
#include "album_view.h"
#include "albumfit.h"
#include "albumkeys_screen.h"
#include "albummend.h"
#include "card2img.h"
#include "artscrape.h"
#include "artshrink.h"
#include "artsrc.h"
#include "card2_shelf.h"
#include "coverkeep.h"
#include "mediafetch.h"
#include "snapshelf.h"
#include "aout_route.h"
#include "clock.h"
#include "confirmq.h"
#include "db.h"
#include "device/desk.h"
#include "ds/focus.h"
#include "ds/layout.h"
#include "hometoast.h"
#include "home.h"
#include "immich_screen.h"
#include "immichd.h"
#include "immichpics.h"
#include "meshd.h"
#include "i18n.h"
#include "biosfile.h"
#include "footline.h"
#include "keyhints_draw.h"
#include "mp4_screen.h"
#include "mpage.h"
#include "nowplaying_screen.h"
#include "sheetdoor.h"
#include "usbdrive_screen.h"
#include "levels.h"
#include "library.h"
#include "menumotion.h"
#include "panel.h"
#include "pixelart.h"
#include "private.h"
#include "shotname.h"
#include "stats.h"
#include "texload.h"
#include "clip_screen.h"
#include "vidstill_img.h"
#include "theme.h"
#include "ui.h"
#include "uisound.h"
#include "zyperdraw.h"
#include "shelfbuild.h"
#include "spritetex.h"

#include <SDL_image.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* How long the first frame waits for the card's pictures: a card of a few
 * hundred has them by then, and opens with them; a larger one opens at once
 * and has them when they are read */
#define READ_WAIT 100
/* ...and how long it is before the page says that it reads them */
#define READ_SAID 500
/* The pictures asked of the art workers and not yet back, at most: under
 * their queue of 24, so none asked is ever dropped unseen */
#define ASK_MAX 12
/* A tile's and an album's corners, and the size of the words on them */
#define TILE_RADIUS 6
#define CARD_RADIUS 10
/* A cell of the pixel art on an album with no picture to show, in units */
#define ART_CELL 8

/* Each section's own */
static const char *const SORT_KEY[2] = { "captures.sort", "photos.sort" }, *const ZOOM_KEY[2] = { "captures.zoom", "photos.zoom" };
/* How much lower the grid is under an open album's name, below the tabs */
#define OPEN_H (DS_LINE_META + DS_RELATED)
/* A tile too small for words on it */
#define SMALL_TILE 100

/* Where the grid begins, which is lower under an open album's name */
#define TOP(st) (DS_ALBUM_TOP + (st)->drop)

static int g_pending;

/* ---- the clock, as src/shotname.h keeps a time -------------------------- */

/* A time of a picture's name as the C library's */
static time_t when_time(long when, struct tm *tm)
{
	int y, mo, d, h, mi, s;

	shot_parts(when, &y, &mo, &d, &h, &mi, &s);
	memset(tm, 0, sizeof *tm);
	tm->tm_year = y - 1900;
	tm->tm_mon = mo - 1;
	tm->tm_mday = d;
	tm->tm_hour = h;
	tm->tm_min = mi;
	tm->tm_sec = s;
	tm->tm_isdst = -1;
	return mktime(tm);
}

/* The day a picture was taken, as the shelf said it: "today", "3d ago",
 * counted from album_now, which a shot sets */
static void day_words(long when, char *out, size_t n)
{
	struct tm tm, today;
	const time_t then = when_time(when, &tm), now = when_time(album_now(), &today);

	stats_ago((long)then, (long)now, out, n);
}

/* And when: "today 21:40", "3d ago"
 * (its time too for today and yesterday) */
void album_when_words(long when, char *out, size_t n)
{
	char ago[48], clock[16];
	struct tm tm;

	day_words(when, ago, sizeof ago);
	if (shot_days_before(when, album_now()) <= 1) {
		when_time(when, &tm);
		strftime(clock, sizeof clock, g_clock24 ? "%H:%M" : "%I:%M %p", &tm);
		snprintf(out, n, "%s %s", ago, clock[0] == '0' && !g_clock24 ? clock + 1 : clock);
	} else {
		snprintf(out, n, "%s", ago);
	}
}

/* ---- names -------------------------------------------------------------- */

void album_path(const alb_item *it, char *out, size_t n)
{
	if (it->days > 0) snprintf(out, n, "%s/%s/%s", P_CARD, ALB_DELETED_DIR, it->path);
	else snprintf(out, n, "%s/%s", P_CARD, it->path);
}

/* The folder of its shelf that a picture's path says, Screenshots/<folder>/,
 * as the shelf spells it (src/library.h, "The folders of one shelf"); NULL for
 * OpenBOR's own pictures and for a folder that is none of them */
static const char *folder_in(const system_cfg *s, const char *path)
{
	const size_t d = strlen(SHOT_DIR);
	const char *has;

	if (strncmp(path, SHOT_DIR "/", d + 1)) return NULL;
	for (int k = 0; (has = lib_shelf_folder(s->home, s->folder, k, NULL)); k++) {
		const size_t l = strlen(has);

		if (l && !strncmp(path + d + 1, has, l) && path[d + 1 + l] == '/') return has;
	}
	return NULL;
}

/* The game of shelf `owner` that the picture at `path` is of, by the part of
 * its name that is the game's: its place on the shelf, -1 for one that is not
 * on the card. Two folders of one shelf can have a game each by that name:
 * the picture is of the one in its own folder. */
static int game_at(app *a, int owner, const char *path, const char *part, size_t plen)
{
	const system_cfg *s = &a->sys.systems[owner];
	const game_list *gl = sys_games_c(&a->view[owner]);
	const char *in = folder_in(s, path);
	char key[256];
	int first = -1;

	for (int k = 0; k < gl->count; k++) {
		if (gl->items[k].folder) continue;
		shot_game_part(gl->items[k].name, key, sizeof key);
		if (strlen(key) != plen || memcmp(key, part, plen)) continue;
		if (!in || !strcmp(game_system_folder(s, &gl->items[k]), in)) return k;
		if (first < 0) first = k;
	}
	return first;
}

/* A game's name as its shelf shows it, from the part of a file's name that
 * is the game's (the hotkey's shot_game_part, OpenBOR's module): the game's
 * own title when it is on the card, else that part as a title */
static void game_title(app *a, int owner, const char *path, const char *part, size_t plen, char *out, size_t n)
{
	char name[256];
	const char *in;
	int k;

	if (owner < 0 || owner >= sys_kept(a)) {
		snprintf(out, n, "%.*s", (int)plen, part);
		return;
	}
	if ((k = game_at(a, owner, path, part, plen)) >= 0) {
		snprintf(out, n, "%s", sys_games_c(&a->view[owner])->items[k].title);
		return;
	}
	snprintf(name, sizeof name, "%.*s", (int)plen, part);
	in = folder_in(&a->sys.systems[owner], path);
	lib_display_title(db_lib(), in ? in : a->sys.systems[owner].folder, "", name, out, n);
}

void album_game_name(app *a, const alb_item *it, char *out, size_t n)
{
	game_title(a, it->owner, it->path, alb_base(it), it->glen, out, n);
}

/* The game of a cover of the player's own that is in Pictures (src/coverkeep.h) */
static bool kept_cover_of(album_state *st, const alb_item *it, int *shelf, int *game)
{
	app *a = st->a;
	char folder[256], name[256];

	if (!coverkeep_path(it->path, folder, sizeof folder, name, sizeof name)) return false;
	for (int i = 0; i < sys_kept(a); i++) {
		const game_list *gl = sys_games_c(&a->view[i]);

		/* A group's games are their systems', and MP4 has none (owner_of) */
		if (a->view[i].owner || is_mp4(&a->sys.systems[i])) continue;
		for (int k = 0; k < gl->count; k++) {
			if (gl->items[k].folder || !coverkeep_is(name, gl->items[k].name) ||
			    strcmp(game_folder(&a->sys.systems[i], &gl->items[k]), folder))
				continue;
			*shelf = i;
			*game = k;
			/* A game may have a name that ends as a second picture's does */
			if (!strcmp(name, gl->items[k].name)) return true;
			for (int j = k + 1; j < gl->count; j++)
				if (!gl->items[j].folder && !strcmp(name, gl->items[j].name) &&
				    !strcmp(game_folder(&a->sys.systems[i], &gl->items[j]), folder))
					*game = j;
			return true;
		}
	}
	return false;
}

bool album_game_of(album_state *st, const alb_item *it, int *shelf, int *game)
{
	int k;

	if (it->kind == ALB_PIC) return kept_cover_of(st, it, shelf, game);
	if (!alb_of_game(it) || it->owner < 0 || it->owner >= sys_kept(st->a)) return false;
	if ((k = game_at(st->a, it->owner, it->path, alb_base(it), it->glen)) < 0) return false;
	*shelf = it->owner;
	*game = k;
	return true;
}

void album_words(album_state *st, const alb_item *it, char *name, size_t nn, char *facts, size_t fn)
{
	app *a = st->a;
	const char *base = alb_base(it), *sys;
	char when[80], game[192];

	if (st->list_imm) {
		album_imm_words(st, it, name, nn, facts, fn);
		return;
	}
	if (it->kind == ALB_PIC) {
		const char *dot = strrchr(base, '.');

		snprintf(name, nn, "%.*s", (int)(dot ? dot - base : (long)strlen(base)), base);
		sys = ALB_PICTURES_DIR;
	} else {
		game_title(st->a, it->owner, it->path, base, it->glen, name, nn);
		sys = it->owner >= 0 && it->owner < sys_kept(a) ? a->sys.systems[it->owner].name : SHOT_LAUNCHER_DIR;
		/* A clip the player named: that, and its game under it */
		if (it->kind == ALB_CLIP || (it->kind == ALB_VIDEO && !it->lost)) {
			char p[1536], meta[CLIP_META_MOST], own[128] = "";
			FILE *f;

			album_path(it, p, sizeof p);
			if (it->kind == ALB_CLIP) {
				if (clip_meta(p, meta, sizeof meta)) (void)clip_said(meta, "name", own, sizeof own);
			} else if ((f = fopen(p, "rb"))) {
				(void)vidstill_name(f, own, sizeof own);
				fclose(f);
			}
			if (own[0]) {
				snprintf(game, sizeof game, "%s", name);
				snprintf(name, nn, "%s", own);
				sys = game;
			}
		}
	}
	if (it->days > 0) {
		snprintf(facts, fn, TN(S_ALBUM_GOES_IN, it->days), it->days);
	} else {
		album_when_words(it->when, when, sizeof when);
		snprintf(facts, fn, "%s \xc2\xb7 %s", sys, when);
	}
	if (it->ms) {
		const size_t have = strlen(facts);
		char len[24];

		vidstill_time(it->ms, len, sizeof len);
		snprintf(facts + have, fn - have, " \xc2\xb7 %s", len);
	}
}

/* ---- the model ---------------------------------------------------------- */

/* The system a deleted picture was of, by the folder its path kept */
static int owner_of(app *a, const char *path)
{
	const bool bor = !strncmp(path, SHOT_OPENBOR_DIR, strlen(SHOT_OPENBOR_DIR));

	for (int si = 0; si < sys_kept(a); si++) {
		const system_cfg *sc = &a->sys.systems[si];

		if (a->view[si].owner || is_mp4(sc)) continue;
		if (bor ? !strcmp(sc->tag, "OPENBOR") : folder_in(sc, path) != NULL) return si;
	}
	return -1;
}

static void model_free(album_state *st)
{
	free(st->it);
	free(st->del);
	st->it = st->del = NULL;
	st->n = st->ndel = st->nal = 0;
}

static void albums_build(album_state *st);
static void list_build(album_state *st, int cur, int top);

/* What the reader read, taken into the model */
static void model_take(album_state *st)
{
	model_free(st);
	album_read_take(st->rd, &st->it, &st->n, &st->del, &st->ndel);
	st->rd = NULL;
	fprintf(stderr, "album: read the card, %d pictures\n", st->n);
	alb_fav_load(db_lib(), P_CARD, st->it, st->n);
	for (int i = 0; i < st->ndel; i++)
		if (alb_of_game(&st->del[i])) st->del[i].owner = (short)owner_of(st->a, st->del[i].path);
	albums_build(st);
}

/* Recently Deleted read again: its list, a small file, and no folder */
static void deleted_read(album_state *st)
{
	free(st->del);
	st->del = NULL;
	st->ndel = alb_deleted(P_CARD, album_now() / 86400, &st->del);
	if (st->ndel < 0) st->ndel = 0;
	for (int i = 0; i < st->ndel; i++)
		if (alb_of_game(&st->del[i])) st->del[i].owner = (short)owner_of(st->a, st->del[i].path);
}

/* The albums and their names, from the pictures in memory */
static void albums_build(album_state *st)
{
	if (st->tab == ALBUM_TAB_IMMICH) {
		album_imm_albums(st);
		return;
	}
	st->nal = alb_albums(st->section, st->it, st->n, st->del, st->ndel, st->al, ALBUM_ALBUMS);
	for (int i = 0; i < st->nal; i++) {
		const alb_album *al = &st->al[i];

		switch (al->kind) {
		case ALB_A_FAV: snprintf(st->al_name[i], sizeof st->al_name[i], "%s", T(S_LIBRARY_FAVORITES)); break;
		case ALB_A_FOLDER: snprintf(st->al_name[i], sizeof st->al_name[i], "%s", al->game); break;
		case ALB_A_DELETED: snprintf(st->al_name[i], sizeof st->al_name[i], "%s", T(S_ALBUM_DELETED)); break;
		case ALB_A_GAME:
			if (al->owner < 0) snprintf(st->al_name[i], sizeof st->al_name[i], "%s", al->game);
			else game_title(st->a, al->owner, st->it[al->first].path, al->game, strlen(al->game), st->al_name[i], sizeof st->al_name[i]);
			break;
		case ALB_A_IMMICH: break;
		}
	}
}

/* ---- what is in sight --------------------------------------------------- */

static bool pictures(const album_state *st)
{
	return (st->tab != ALBUM_TAB_ALBUMS && st->tab != ALBUM_TAB_IMMICH) || st->open >= 0;
}

/* The section's tabs, in their order: how many */
static int tabs_of(const album_state *st, int out[ALBUM_TABS])
{
	int n = 0;

	out[n++] = ALBUM_TAB_LIBRARY;
	if (st->section == ALB_CAPTURES) {
		out[n++] = ALBUM_TAB_SHOTS;
		out[n++] = ALBUM_TAB_CLIPS;
	} else {
		out[n++] = ALBUM_TAB_PICS;
		out[n++] = ALBUM_TAB_ALBUMS;
		if (album_imm_on()) out[n++] = ALBUM_TAB_IMMICH;
	}
	return n;
}

static bool is_a_clip(const alb_item *it)
{
	return it->kind == ALB_VIDEO || it->kind == ALB_CLIP;
}

/* What the tab has. A video of a game is a clip, however it was saved. */
static bool in_tab(const album_state *st, const alb_item *it)
{
	switch (st->tab) {
	case ALBUM_TAB_SHOTS: return it->kind == ALB_SHOT;
	case ALBUM_TAB_CLIPS: return is_a_clip(it);
	case ALBUM_TAB_PICS: return it->kind == ALB_PIC;
	/* Photos' stream has the captures too, as a phone's has its screenshots */
	case ALBUM_TAB_LIBRARY: return st->section == ALB_PHOTOS || alb_in_section(st->section, it);
	default: return true;
	}
}

const char *album_section_name(const album_state *st)
{
	return T(st->section == ALB_CAPTURES ? S_ALBUM_CAPTURES : S_ALBUM_PHOTOS);
}

/* What the tab in sight can be sorted by, in the menu's order */
static int sorts_of(const album_state *st, alb_sort out[ALB_SORTS])
{
	int n = 0;

	out[n++] = ALB_S_NEWEST;
	out[n++] = ALB_S_OLDEST;
	if (st->tab == ALBUM_TAB_IMMICH) return n;
	if (st->section == ALB_CAPTURES) {
		out[n++] = ALB_S_GAME;
		out[n++] = ALB_S_SYSTEM;
	}
	out[n++] = ALB_S_LARGEST;
	if (st->tab == ALBUM_TAB_CLIPS) out[n++] = ALB_S_TYPE;
	return n;
}

alb_sort album_sort_now(const album_state *st)
{
	alb_sort s[ALB_SORTS];

	for (int i = sorts_of(st, s); i-- > 0;)
		if (s[i] == st->sort) return st->sort;
	return ALB_S_NEWEST;
}

bool album_oldest(const album_state *st) { return album_sort_now(st) == ALB_S_OLDEST; }

bool album_has_pics(const album_state *st)
{
	if (!pictures(st) || st->list_del) return false;
	if (st->list_imm) return st->nlist > 0;
	for (int i = 0; i < st->nlist; i++)
		if (!is_a_clip(album_at(st, i)) && !album_at(st, i)->lost) return true;
	return false;
}

/* ---- Select Several ------------------------------------------------------ */

static bool picked(const album_state *st, int i)
{
	return st->list_imm ? st->sel && st->sel[i] : album_at(st, i)->pick != 0;
}

/* One that waits to be made whole, or could not be, is not picked with others:
 * what can be done to it is its own (Details) */
static bool may_pick(const album_state *st, int i)
{
	return !album_at(st, i)->lost;
}

static void pick_set(album_state *st, int i, bool on)
{
	if (picked(st, i) == on || (on && !may_pick(st, i))) return;
	if (st->list_imm) st->sel[i] = on;
	else album_at(st, i)->pick = on;
	st->nsel += on ? 1 : -1;
}

static int pick_most(const album_state *st)
{
	int n = 0;

	for (int i = 0; i < st->nlist; i++) n += may_pick(st, i);
	return n;
}

static void pick_stop(album_state *st)
{
	for (int i = 0; i < st->n; i++) st->it[i].pick = 0;
	for (int i = 0; i < st->ndel; i++) st->del[i].pick = 0;
	free(st->sel);
	st->sel = NULL;
	st->nsel = 0;
	if (st->picking) st->pick_at = anim_now() | 1;
	st->picking = false;
}

static bool pick_start(album_state *st)
{
	pick_stop(st);
	if (st->list_imm && !(st->sel = calloc((size_t)st->nlist, sizeof *st->sel))) return false;
	st->picking = true;
	st->pick_at = anim_now() | 1;
	st->tog = -1;
	return true;
}

bool pictures_in_sight(const album_state *st)
{
	return pictures(st);
}

static void tex_free(album_state *st)
{
	for (int i = 0; i < st->ntex; i++)
		if (st->tex[i].t) SDL_DestroyTexture(st->tex[i].t);
	free(st->tex);
	st->tex = NULL;
	st->ntex = 0;
	st->win_first = 0;
	st->win_last = -1;
	st->said_read = false;
	for (int i = 0; i < 4; i++) {
		if (st->art[i]) SDL_DestroyTexture(st->art[i]);
		st->art[i] = NULL;
	}
	if (st->view.t) SDL_DestroyTexture(st->view.t);
	memset(&st->view, 0, sizeof st->view);
	st->view_for = -1;
	/* What was asked is for places that are no more */
	texload_bump();
	g_pending = 0;
}

static void ring_rest(album_state *st)
{
	if (st->cur >= 0 && st->cur < st->lay.n) {
		const alb_cell *c = &st->lay.cell[st->cur];

		st->ring_to[0] = (float)c->x;
		st->ring_to[1] = (float)c->y;
		st->ring_to[2] = (float)c->w;
		st->ring_to[3] = (float)c->h;
	}
	memcpy(st->ring_from, st->ring_to, sizeof st->ring_from);
	st->ring_at = 0;
}

/* The longer side a cell's picture is read at: no less than the cell is on
 * the panel, so none is drawn larger than it was read, and no more than
 * that needs. A tile is a screen's shape, and has the whole of its picture. */
static int tile_side(const album_state *st)
{
	float px = st->lay.n ? (float)st->lay.cell[0].w * ds_focus_k() : 0;

	return px <= 128 ? 128 : px <= 256 ? 256 : 512;
}

/* The server's photos so far, laid out: the list, and where each sits */
static void imm_lay(album_state *st, int n)
{
	long *key = n > 0 ? malloc((size_t)n * sizeof *key) : NULL;
	int *list = n > 0 ? realloc(st->list, (size_t)n * sizeof *list) : NULL;
	const int was = st->nlist;

	if (list) st->list = list;
	if (!key || !list) n = 0;
	for (int i = 0; i < n; i++) list[i] = i;
	if (n) album_imm_keys(st, key, album_now());
	st->nlist = n;
	alb_lay_free(&st->lay);
	alb_lay_photos(key, n, !album_imm_headed(st), alb_zoom_tile(st->zoom), ZYPEROS_SCREEN_W, ZYPEROS_SCREEN_H, &st->lay);
	free(key);
	if (st->picking) {
		bool *sel = realloc(st->sel, (size_t)(n ? n : 1) * sizeof *sel);

		if (!sel) { pick_stop(st); return; }
		for (int i = was; i < n; i++) sel[i] = false;
		st->sel = sel;
	}
}

/* More of them came: they go after the ones there are, whose places,
 * pictures and the focus stay as they are. Or the list is another now, and
 * can be shorter, or empty: the focus stays on its photo where that is still
 * there, and else on the last place before it. */
static void imm_grow(album_state *st)
{
	bool other = album_imm_another(st);
	int was = st->ntex, n = album_imm_begin(st), to = st->cur < n ? st->cur : n - 1;
	album_tex *tex;

	if (!other && was && n == was) return;
	if (other || !was || n < was) {
		for (int i = 0; i < n && st->focus_id[0]; i++)
			if (!strcmp(album_imm_item(st, i)->path, st->focus_id)) { to = i; break; }
		st->list_no++;
		pick_stop(st);          /* its places are other photos' now */
		list_build(st, to, st->top_to);
		return;
	}
	imm_lay(st, n);
	if (!(tex = realloc(st->tex, (size_t)st->lay.n * sizeof *tex))) { list_build(st, st->cur, st->top_to); return; }
	memset(tex + was, 0, (size_t)(st->lay.n - was) * sizeof *tex);
	st->tex = tex;
	st->ntex = st->lay.n;
}

/* The heading a picture is under when the sort goes by a name */
static const char *sort_word(const album_state *st, alb_sort by, const alb_item *it)
{
	const app *a = st->a;

	switch (by) {
	case ALB_S_GAME:
		for (int i = 0; i < st->nal; i++)
			if (st->al[i].kind == ALB_A_GAME && alb_in_album(&st->al[i], it)) return st->al_name[i];
		return "";
	case ALB_S_SYSTEM: return it->owner >= 0 && it->owner < sys_kept(a) ? a->sys.systems[it->owner].name : SHOT_LAUNCHER_DIR;
	case ALB_S_TYPE: return T(it->kind == ALB_CLIP ? S_ALBUM_TYPE_LAST : S_ALBUM_TYPE_RECORDED);
	default: return NULL;
	}
}

/* How large its file is, read once */
static long long item_bytes(alb_item *it)
{
	char p[1536];
	struct stat sb;

	if (!it->bytes) {
		album_path(it, p, sizeof p);
		if (stat(p, &sb) == 0) it->bytes = (long long)sb.st_size;
	}
	return it->bytes;
}

/* The list in sight and its layout, made from the model; the focus on `cur`
 * or the last place before it, the scroll at `top` or as near as shows it */
static void list_build(album_state *st, int cur, int top)
{
	long *key = NULL, now = album_now();
	int n = 0;

	tex_free(st);
	alb_lay_free(&st->lay);
	free(st->list);
	st->list = NULL;
	st->nlist = 0;
	free(st->word);
	st->word = NULL;
	st->list_del = st->list_imm = false;
	st->drop = st->open >= 0 && st->section == ALB_CAPTURES ? OPEN_H : 0;
	st->words_for = -1;

	if (!pictures(st)) {
		alb_lay_albums(st->nal, ZYPEROS_SCREEN_W, ZYPEROS_SCREEN_H, &st->lay);
	} else if (st->tab == ALBUM_TAB_IMMICH) {
		st->list_imm = true;
		imm_lay(st, album_imm_begin(st));
	} else {
		const alb_album *al = st->open >= 0 ? &st->al[st->open] : NULL;
		const alb_sort by = album_sort_now(st);
		long long *bytes = NULL;
		alb_item *src = st->it;
		bool flat;
		int count = st->n;

		if (al && al->kind == ALB_A_DELETED) {
			src = st->del;
			count = st->ndel;
			st->list_del = true;
		}
		if (count > 0) {
			st->list = malloc((size_t)count * sizeof *st->list);
			key = malloc((size_t)count * sizeof *key);
			if (by == ALB_S_LARGEST) bytes = malloc((size_t)count * sizeof *bytes);
			else if (!alb_sort_dated(by)) st->word = malloc((size_t)count * sizeof *st->word);
		}
		if (st->list && key) {
			for (int i = 0; i < count; i++) {
				if (!in_tab(st, &src[i]) || (al && (!alb_in_section(st->section, &src[i]) || (!st->list_del && !alb_in_album(al, &src[i]))))) continue;
				if (bytes) bytes[n] = item_bytes(&src[i]);
				if (st->word) st->word[n] = sort_word(st, by, &src[i]);
				st->list[n++] = i;
			}
			/* Recently Deleted stays as it is, the one deleted last first */
			if (!st->list_del && ((!bytes && by == ALB_S_LARGEST) || (!st->word && !alb_sort_dated(by) && by != ALB_S_LARGEST) ||
			                      !alb_order(by, st->list, st->word, bytes, n))) {
				free(st->word);
				st->word = NULL;
			}
			for (int k = 0; k < n; k++) {
				alb_head h;

				if (st->word) {
					key[k] = k && !strcmp(st->word[k], st->word[k - 1]) ? key[k - 1] : k;
					continue;
				}
				alb_head_of(src[st->list[k]].when, now, album_group(st), &h);
				key[k] = h.key;
			}
		}
		st->nlist = n;
		flat = st->list_del || by == ALB_S_LARGEST;
		alb_lay_photos(key, n, flat, alb_zoom_tile(st->zoom), ZYPEROS_SCREEN_W, ZYPEROS_SCREEN_H - st->drop, &st->lay);
		free(bytes);
		free(key);
	}
	st->zoom_at = 0;
	st->tile_side = tile_side(st);
	if (st->lay.n > 0) {
		st->tex = calloc((size_t)st->lay.n, sizeof *st->tex);
		st->ntex = st->tex ? st->lay.n : 0;
	}
	st->cur = cur < 0 ? 0 : cur >= st->lay.n ? st->lay.n - 1 : cur;
	if (st->cur < 0) st->cur = 0;
	st->top_from = st->top_to = alb_aim(&st->lay, st->cur, top);
	st->top_at = 0;
	ring_rest(st);
}

/* The pictures the list has read, kept across a change of it: a picture
 * that is still in the list keeps its texture, so a Delete leaves the others
 * on the screen and reads nothing again. */
typedef struct {
	int was;                /* its place in the list before */
	char path[256];
	album_tex x;
} kept_tex;

/* Takes them out of the list, which then frees none of them */
static int tex_keep(album_state *st, kept_tex **out)
{
	kept_tex *k;
	int n = 0;

	*out = NULL;
	if (!pictures(st) || !st->tex) return 0;
	for (int i = 0; i < st->ntex && i < st->nlist; i++) n += st->tex[i].t != NULL;
	if (!n || !(k = malloc((size_t)n * sizeof *k))) return 0;
	n = 0;
	for (int i = 0; i < st->ntex && i < st->nlist; i++) {
		if (!st->tex[i].t) continue;
		k[n].was = i;
		snprintf(k[n].path, sizeof k[n].path, "%s", album_at(st, i)->path);
		k[n++].x = st->tex[i];
		memset(&st->tex[i], 0, sizeof st->tex[i]);
	}
	*out = k;
	return n;
}

/* ...and puts each back where its picture is now: one place gone or come
 * moves the rest by one at most. One whose picture left is freed. */
static void tex_back(album_state *st, kept_tex *k, int n)
{
	for (int j = 0; j < n; j++) {
		int to = -1;

		for (int d = -1; pictures(st) && st->tex && d <= 1 && to < 0; d++) {
			int i = k[j].was + d;

			if (i >= 0 && i < st->ntex && i < st->nlist && !st->tex[i].t && !strcmp(album_at(st, i)->path, k[j].path)) to = i;
		}
		if (to < 0) {
			SDL_DestroyTexture(k[j].x.t);
		} else {
			st->tex[to] = k[j].x;
			st->tex[to].asked = false;
		}
	}
	free(k);
}

/* One of the section's own opened from a list of it: a game's, its favorites,
 * its deleted ones. Its tabs stay, and B is back at the place it was. */
static void open_from(album_state *st, int al)
{
	if (st->open < 0) {
		st->back_section = st->section;
		st->back_tab = st->tab;
		st->back_cur = st->cur;
		st->back_top = st->top_to;
		st->back_sort = st->sort;
	}
	st->open = al;
	st->sort = ALB_S_NEWEST;
	st->tab = ALBUM_TAB_LIBRARY;
	list_build(st, 0, 0);
}

static void opened_back(album_state *st)
{
	st->open = -1;
	st->tab = st->back_tab;
	st->sort = st->back_sort;
	if (st->section != st->back_section) {
		st->section = st->back_section;
		albums_build(st);
	}
	list_build(st, st->back_cur, st->back_top);
}

/* The albums and the list again after the model changed, the focus on place
 * `cur` or the last one before it */
static void list_again(album_state *st, int cur)
{
	int open_kind = st->open >= 0 ? (int)st->al[st->open].kind : -1;
	short owner = st->open >= 0 ? st->al[st->open].owner : -1;
	char game[128] = "";

	if (st->open >= 0) snprintf(game, sizeof game, "%s", st->al[st->open].game);
	albums_build(st);
	/* The album that was open, where it is now: a game's can have moved,
	 * or gone with its last picture */
	if (open_kind >= 0) {
		st->open = -1;
		for (int i = 0; i < st->nal; i++)
			if ((int)st->al[i].kind == open_kind && st->al[i].owner == owner && !strcmp(st->al[i].game, game)) st->open = i;
		if (st->open < 0) {
			/* Back to where it was opened from */
			if (st->section == ALB_CAPTURES) {
				opened_back(st);
				return;
			}
			cur = st->keep_cur[st->tab];
		}
	}
	list_build(st, cur, st->top_to);
}

/* The deleted picture at place `at` went back where it was: into the card's
 * pictures at its place in their order, the card not read */
static void album_came_back(album_state *st, int at, alb_item x)
{
	kept_tex *k;
	int n = tex_keep(st, &k);

	x.days = 0;
	x.fav = 0;
	alb_put_in(&st->it, &st->n, &x);
	deleted_read(st);
	list_again(st, at);
	tex_back(st, k, n);
}

/* The card's own picture at place `at` of the list in sight, to be changed:
 * never asked of the server's photos (list_imm) or the deleted ones, whose
 * places are in lists of their own */
static alb_item *card_item(album_state *st, int at)
{
#ifdef ZYPEROS_DESK
	if (st->list_imm || st->list_del || at < 0 || at >= st->nlist || st->list[at] >= st->n) {
		fprintf(stderr, "album: place %d is none of the card's pictures\n", at);
		abort();
	}
#endif
	return &st->it[st->list[at]];
}

bool album_mended_here(album_state *st, int at)
{
	alb_item *it, x;
	char rel[600], was[600];

	if (st->list_imm || st->list_del) return false;
	it = card_item(st, at);
	if (it->lost != ALB_MENDING) return false;
	for (int s = st->mended; albmend_next(&s, rel, sizeof rel);)
		if (albmend_was(s - 1, was, sizeof was) && !strcmp(was, it->path) && alb_one(P_CARD, rel, it->owner, &x) &&
		    x.lost != ALB_MENDING) {
			*it = x;
			return true;
		}
	return false;
}

/* The recordings that were made whole, or given up, while the page is open
 * (src/albummend.h), each at its place, the focus on the picture it was on. Not
 * while the card is read: what that read may have it already, or not. */
static void mended_in(album_state *st)
{
	char rel[600], was[600];

	clip_trimmed_in(st);
	if (late_work_may()) albmend_go(P_CARD);
	if (albmend_full(rel, sizeof rel)) hometoast_say(TOASTART_CAMERA, TOAST_WARNING, T(S_ALBUM_MEND_WAIT), false);
	while (!st->rd && albmend_next(&st->mended, rel, sizeof rel)) {
		const bool imm = st->tab == ALBUM_TAB_IMMICH;      /* its lists are the server's */
		int on = pictures(st) && !imm && !st->list_del && st->nlist ? st->list[st->cur] : -1, at, n;
		int had = -1;
		kept_tex *k;
		alb_item x;

		if (!albmend_was(st->mended - 1, was, sizeof was)) was[0] = '\0';
		for (int i = 0; i < st->n && had < 0; i++)
			if (!strcmp(st->it[i].path, rel) || !strcmp(st->it[i].path, was)) had = i;
		if (had >= 0 && st->it[had].lost != ALB_MENDING) continue;
		if (!alb_one(P_CARD, rel, owner_of(st->a, rel), &x)) continue;
		if (x.lost == ALB_LOST) hometoast_say(TOASTART_CAMERA, TOAST_FAILED, T(S_ALBUM_BROKEN), false);
		if (had >= 0) {
			/* It waited in the list: what it is now, where it was */
			st->it[had] = x;
			for (int i = 0; pictures(st) && !imm && !st->list_del && i < st->ntex && i < st->nlist; i++)
				if (st->list[i] == had) st->tex[i].failed = false;
			st->words_for = -1;
			redraw_now();
			continue;
		}
		if (imm) {
			/* The card's lists are made again with their tab (turn_tab) */
			alb_put_in(&st->it, &st->n, &x);
			continue;
		}
		n = tex_keep(st, &k);
		if ((at = alb_put_in(&st->it, &st->n, &x)) >= 0) {
			list_again(st, st->cur);
			if (on >= at) on++;
			for (int i = 0; on >= 0 && !st->list_del && i < st->nlist; i++)
				if (st->list[i] == on && i != st->cur) {
					list_build(st, i, st->top_to);
					break;
				}
		}
		tex_back(st, k, n);
	}
}

void album_new_in(album_state *st, const char *rel)
{
	const int on = pictures(st) && !st->list_imm && !st->list_del && st->nlist ? st->list[st->cur] : -1;
	kept_tex *k;
	alb_item x;
	int at, n;

	/* While the card is read, that read has it or the next one does */
	if (st->rd || !alb_one(P_CARD, rel, owner_of(st->a, rel), &x)) return;
	for (int i = 0; i < st->n; i++)
		if (!strcmp(st->it[i].path, rel)) return;
	n = tex_keep(st, &k);
	if ((at = alb_put_in(&st->it, &st->n, &x)) >= 0) {
		list_again(st, st->cur);
		for (int i = 0; on >= 0 && i < st->nlist; i++)
			if (st->list[i] == on + (on >= at) && i != st->cur) {
				list_build(st, i, st->top_to);
				break;
			}
	}
	tex_back(st, k, n);
}

/* The picture at place `at` left the list in sight (deleted, deleted
 * forever, or no favorite any more in Favorites): the model changed in
 * memory, the card not read. `gone` when it left the card's pictures too. */
static void album_left(album_state *st, int at, bool gone)
{
	kept_tex *k;
	int n = tex_keep(st, &k);

	if (gone && !st->list_del) {
		int i = (int)(card_item(st, at) - st->it);

		memmove(&st->it[i], &st->it[i + 1], (size_t)(st->n - i - 1) * sizeof *st->it);
		st->n--;
	}
	if (gone) deleted_read(st);
	list_again(st, at);
	tex_back(st, k, n);
}

/* ---- motion ------------------------------------------------------------- */

static float glide(float from, float to, unsigned at, unsigned now, unsigned ms)
{
	float t;

	if (!at || now - at >= ms) return to;
	t = ds_out((float)(now - at) / (float)ms);
	return from + (to - from) * t;
}

static float top_now(const album_state *st, unsigned now)
{
	return glide((float)st->top_from, (float)st->top_to, st->top_at, now, DS_MS_MOVE);
}

/* A zoom of the grid under way */
static bool zooming(const album_state *st, unsigned now)
{
	return st->zoom_at && now - st->zoom_at < DS_MS_MOVE;
}

/* The grid at another zoom: the focus stays on its picture, which stays
 * about where it is on the screen, and every texture read is kept (one read
 * small shows at once and is read again larger). */
static void zoom_to(album_state *st, int z)
{
	const alb_cell *c;
	kept_tex *k;
	unsigned now = anim_now();
	float s, x, y;
	int n, first = st->win_first, last = st->win_last, top;

	if (z == st->zoom) return;
	st->zoom = z;
	db_set_int(db_dev(), ZOOM_KEY[st->section], z);
	if (!pictures(st) || !st->lay.n) return;
	c = &st->lay.cell[st->cur];
	s = (float)c->w;
	x = (float)c->x + (float)c->w / 2;
	y = (float)c->y + (float)c->h / 2 - top_now(st, now);
	n = tex_keep(st, &k);
	list_build(st, st->cur, 0);
	tex_back(st, k, n);
	if (!st->lay.n) return;
	c = &st->lay.cell[st->cur];
	top = (int)lroundf((float)c->y + (float)c->h / 2 - y);
	st->top_from = st->top_to = alb_aim(&st->lay, st->cur, top);
	/* The cells that have a texture stay in the window while it zooms */
	st->win_first = first;
	st->win_last = last;
	st->zoom_s = s / (float)c->w;
	st->zoom_x = x;
	st->zoom_y = y;
	st->zoom_at = now ? now : 1;
}

static void focus_to(album_state *st, int to)
{
	unsigned now = anim_now();
	const alb_cell *c = &st->lay.cell[to];

	for (int k = 0; k < 4; k++) st->ring_from[k] = glide(st->ring_from[k], st->ring_to[k], st->ring_at, now, DS_MS_QUICK);
	st->top_from = (int)lroundf(top_now(st, now));
	st->cur = to;
	st->top_to = alb_aim(&st->lay, to, st->top_to);
	st->ring_to[0] = (float)c->x;
	st->ring_to[1] = (float)c->y;
	st->ring_to[2] = (float)c->w;
	st->ring_to[3] = (float)c->h;
	st->top_at = st->ring_at = now ? now : 1;
	st->words_for = -1;
}

/* ---- pictures ----------------------------------------------------------- */

SDL_Texture *album_load_now(SDL_Renderer *r, const char *path, int max_side, int *w, int *h)
{
	SDL_Surface *s = vidstill_named(path) ? vidstill_load(path) : albumfit_reads(path) ? card2_img_load(path) : NULL;
	SDL_Texture *t;

	s = max_side < 0 ? albumfit_tile(s, -max_side) : albumfit_shrink(s, max_side);
	if (!s) return NULL;
	t = SDL_CreateTextureFromSurface(r, s);
	if (t) {
		*w = s->w;
		*h = s->h;
	}
	SDL_FreeSurface(s);
	return t;
}

/* The picture a cell shows: a picture's own, an album's newest */
static const alb_item *cell_item(const album_state *st, int i)
{
	if (pictures(st)) return album_at(st, i);
	if (st->al[i].first < 0 || st->al[i].kind == ALB_A_DELETED) return NULL;
	return &st->it[st->al[i].first];
}

/* A picture read, in place of one read smaller where there was one */
static void tex_put(album_state *st, album_tex *x, SDL_Surface *s, int side)
{
	SDL_Texture *t = SDL_CreateTextureFromSurface(st->a->r, s);

	if (t) {
		if (x->t) SDL_DestroyTexture(x->t);
		x->t = t;
		x->w = s->w;
		x->h = s->h;
	}
	x->side = side;
	x->failed = !x->t;
}

static void album_got(void *ctx, texload_got *g)
{
	album_state *st = ctx;

	if (g->sys == ALBUM_TILE_SYS) {
		album_tex *x = g->idx >= 0 && g->idx < st->ntex ? &st->tex[g->idx] : NULL;

		if (g_pending > 0) g_pending--;
		if (x) {
			x->asked = false;      /* one that left the window on the way is asked again when it is back */
			/* One read larger that failed leaves the smaller, and is not
			 * asked again every frame */
			if (!g->surf) {
				x->failed = !x->t;
				x->side = st->tile_side;
			} else if (g->idx >= st->win_first && g->idx <= st->win_last) tex_put(st, x, g->surf, st->tile_side);
		}
	}
	if (g->sys == ALBUM_VIEW_SYS && g->idx == st->view_for) {
		st->view.asked = false;
		/* A second read, larger, that failed leaves the first */
		if (g->surf) tex_put(st, &st->view, g->surf, st->view_side);
		else if (st->view.t) st->view.side = st->view_side;
		else st->view.failed = true;
	}
	if (g->surf) {
		if (g->card) ui_card_free(g->surf);
		else SDL_FreeSurface(g->surf);
	}
	/* Every picture in sight read, said once a list: for the checks */
	if (!st->said_read && st->win_last >= st->win_first) {
		bool all = true;

		for (int i = st->win_first; all && i <= st->win_last && i < st->ntex; i++)
			all = st->tex[i].t || st->tex[i].failed;
		if (all) {
			st->said_read = true;
			fprintf(stderr, "album: in sight read\n");
		}
	}
}

/* The page that is open, for a picture that comes while a menu, a question
 * or a message is over it: those draw the page under them through the
 * shelf's own pass, which takes what the workers made (shelf_put) */
static album_state *g_page;

bool album_put(texload_got *g)
{
	if (g->sys == ALBUM_SHOW_SYS) {
		album_show_got(g);
		return true;
	}
	if (g->sys != ALBUM_TILE_SYS && g->sys != ALBUM_VIEW_SYS) return false;
	if (g_page) {
		album_got(g_page, g);
	} else if (g->surf) {
		if (g->card) ui_card_free(g->surf);
		else SDL_FreeSurface(g->surf);
	}
	return true;
}

/* What the server sent since the last pass */
static void imm_pass(album_state *st)
{
	/* The photo in focus, by its id: its place is the list's, which can go */
	if (st->list_imm && st->cur >= 0 && st->cur < st->nlist) snprintf(st->focus_id, sizeof st->focus_id, "%s", album_at(st, st->cur)->path);
	else st->focus_id[0] = '\0';
	if (!album_imm_pass(st)) return;
	if (st->open >= 0) {
		imm_grow(st);
	} else {
		albums_build(st);
		list_build(st, st->cur, st->top_to);
	}
}

/* What was asked and will not come: another part (MP4, a list Sync brought)
 * told the workers to let go of everything */
void album_ask_again(album_state *st)
{
	const unsigned gen = texload_gen();

	if (gen == st->asked_gen) return;
	st->asked_gen = gen;
	g_pending = 0;
	st->view.asked = false;
	for (int i = 0; i < st->ntex; i++) st->tex[i].asked = false;
}

static void textures(album_state *st, int top);

void album_tick(album_state *st)
{
	/* The strip's pictures after a fast step, whose turn had not come */
	textures(st, st->top_to);
	texload_deliver(theme_index(), album_got, st);
	imm_pass(st);
}

/* The cells near the window get their pictures, the nearest to the focus
 * first; those that left it give theirs back, but for while the grid zooms */
static void textures(album_state *st, int top)
{
	int first, last;
	bool hold = zooming(st, anim_now()) && st->win_last >= st->win_first;

	album_ask_again(st);
	if (!st->ntex) return;
	alb_window(&st->lay, top, &first, &last);
	/* A wide canvas's strip reaches past the rows round the focus */
	if (st->strip && st->cur >= first && st->cur <= last) {
		if (first > st->cur - st->strip) first = st->cur > st->strip ? st->cur - st->strip : 0;
		if (last < st->cur + st->strip) last = st->cur + st->strip < st->ntex ? st->cur + st->strip : st->ntex - 1;
	}
	for (int i = st->win_first; !hold && i <= st->win_last && i < st->ntex; i++) {
		album_tex *x = &st->tex[i];

		if ((i < first || i > last) && x->t) {
			SDL_DestroyTexture(x->t);
			x->t = NULL;
		}
	}
	st->win_first = hold && st->win_first < first ? st->win_first : first;
	st->win_last = hold && st->win_last > last ? st->win_last : last;
	for (int d = 0; d <= last - first; d++) {
		for (int s = -1; s <= 1; s += 2) {
			int i = st->cur + s * d;
			const alb_item *it;
			album_tex *x;
			char path[1536];
			/* An album's is cut to its card; a picture's own is whole */
			const int side = pictures(st) ? st->tile_side : -st->tile_side;

			if (i < first || i > last || i >= st->ntex || (d == 0 && s > 0)) continue;
			x = &st->tex[i];
			if (x->asked || x->failed || (x->t && (x->side >= st->tile_side || !album_tex_cut(x)))) continue;
			if (st->tab == ALBUM_TAB_IMMICH) {
				if (!album_imm_tile(st, i, path, sizeof path)) continue;
			} else {
				if (!(it = cell_item(st, i))) continue;
				if (it->lost) { x->failed = true; continue; }   /* nothing in it to show */
				album_path(it, path, sizeof path);
			}
			if (!texload_running()) {
				if (x->t) SDL_DestroyTexture(x->t);
				x->t = album_load_now(st->a->r, path, side, &x->w, &x->h);
				x->side = st->tile_side;
				x->failed = !x->t;
			} else if (g_pending < ASK_MAX && texload_want_fit(ALBUM_TILE_SYS, i, path, side)) {
				x->asked = true;
				g_pending++;
			}
		}
	}
	if (st->tab == ALBUM_TAB_IMMICH) album_imm_asked(st);
}

/* ---- the frame ---------------------------------------------------------- */

static void heading_words(const alb_head *h, char *out, size_t n)
{
	static const str_id WDAY[7] = { S_ALBUM_WDAY_SUN, S_ALBUM_WDAY_MON, S_ALBUM_WDAY_TUE, S_ALBUM_WDAY_WED,
	                                S_ALBUM_WDAY_THU, S_ALBUM_WDAY_FRI, S_ALBUM_WDAY_SAT };

	switch (h->kind) {
	case ALB_H_TODAY: snprintf(out, n, "%s", T(S_ALBUM_TODAY)); break;
	case ALB_H_YESTERDAY: snprintf(out, n, "%s", T(S_ALBUM_YESTERDAY)); break;
	case ALB_H_WEEKDAY: snprintf(out, n, "%s", T(WDAY[h->wday % 7])); break;
	case ALB_H_DAY:
		if (h->dated) snprintf(out, n, T(S_ALBUM_DAY_YEAR), clock_month_dated(h->mon - 1), h->day, h->year);
		else snprintf(out, n, T(S_ALBUM_DAY), clock_month_dated(h->mon - 1), h->day);
		break;
	case ALB_H_MONTH:
		if (h->dated) snprintf(out, n, T(S_ALBUM_MONTH_YEAR), T((str_id)(S_CLOCK_MONTH_JAN + h->mon - 1)), h->year);
		else snprintf(out, n, "%s", T((str_id)(S_CLOCK_MONTH_JAN + h->mon - 1)));
		break;
	case ALB_H_YEAR: snprintf(out, n, "%d", h->year); break;
	}
}

static void head_text(album_state *st, int hi, char *out, size_t n)
{
	alb_head h;

	if (st->word) {
		snprintf(out, n, "%s", st->word[st->lay.head[hi].item]);
		return;
	}
	alb_head_of(album_at(st, st->lay.head[hi].item)->when, album_now(), album_group(st), &h);
	heading_words(&h, out, n);
}

/* A picture's middle, cut to the shape of `dst`, drawn: by the nearest
 * pixel when it is drawn larger than it is, smoothly when smaller */
static void draw_cut(SDL_Renderer *r, const album_tex *x, const SDL_Rect *dst)
{
	SDL_Rect src = { 0, 0, x->w, x->h };

	if ((long)x->w * dst->h > (long)x->h * dst->w) {
		src.w = (int)((long)x->h * dst->w / dst->h);
		src.x = (x->w - src.w) / 2;
	} else {
		src.h = (int)((long)x->w * dst->h / dst->w);
		src.y = (x->h - src.h) / 2;
	}
	SDL_SetTextureScaleMode(x->t, (float)dst->w * ds_focus_k() >= (float)src.w ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
	SDL_RenderCopy(r, x->t, &src, dst);
}

/* The whole of a picture in `dst`, in its middle */
static void draw_whole(SDL_Renderer *r, const album_tex *x, const SDL_Rect *dst)
{
	SDL_Rect q = *dst;

	if (x->w <= 0 || x->h <= 0) return;
	if ((long)x->w * dst->h > (long)x->h * dst->w) {
		q.h = (int)((long)x->h * dst->w / x->w);
		q.y += (dst->h - q.h) / 2;
	} else {
		q.w = (int)((long)x->w * dst->h / x->h);
		q.x += (dst->w - q.w) / 2;
	}
	SDL_SetTextureScaleMode(x->t, (float)q.w * ds_focus_k() >= (float)x->w ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
	SDL_RenderCopy(r, x->t, NULL, &q);
}

static void draw_tabs(album_state *st)
{
	const char *const WORD[ALBUM_TABS] = { T(S_ALBUM_ALL), T(S_ALBUM_TAB_SHOTS), T(S_ALBUM_TAB_CLIPS), ALB_PICTURES_DIR, T(S_ALBUM_ALBUMS), "Immich" };
	const char *TAB[ALBUM_TABS];
	int id[ALBUM_TABS], at = 0;
	const int tabs = tabs_of(st, id);
	SDL_Renderer *r = st->a->r;
	TTF_Font *on = ui_face_at(34, true), *off = ui_face_at(34, false);
	int cy = DS_ALBUM_TABS_Y + DS_ALBUM_TABS_H / 2, w[ALBUM_TABS], small[ALBUM_TABS], x, x0, x1;
	const char *prev = abk_name(st->keys.key[ABK_PREV]), *next = abk_name(st->keys.key[ABK_NEXT]);
	int bw = ui_button_width(prev, 32), nw2 = ui_button_width(next, 32);
	alb_tabs_row row;

	/* The top bar's row: what its clock and its marks leave of it */
	header_room(&x0, &x1);
	/* An open album of Captures': its name under the tabs, or under how many are picked */
	if (st->drop) {
		TTF_Font *f = ui_face_at(37, true);

		ui_text(r, f, st->al_name[st->open], DS_ALBUM_SIDE, ui_cap_y(f, DS_ALBUM_TOP + 20), -1, UI_TEXT);
	}
	if (st->picking) {
		char s[96];

		snprintf(s, sizeof s, TN(S_ALBUM_SELECTED, st->nsel), st->nsel);
		x = alb_line_x(ui_text_width(on, s), x0, x1, ZYPEROS_SCREEN_W);
		ui_text(r, on, s, x, ui_cap_y(on, cy), -1, UI_TEXT);
		return;
	}
	if (st->open >= 0 && !st->drop) {
		char count[32];
		int full = ui_text_width(on, st->al_name[st->open]), nw = full, cw;

		if (st->list_imm) album_imm_count(st, count, sizeof count);
		else snprintf(count, sizeof count, "%d", st->lay.n);
		cw = ui_text_width(off, count);
		/* A name longer than that room slides */
		if (nw > x1 - x0 - 16 - cw) nw = SDL_max(x1 - x0 - 16 - cw, 0);
		x = alb_line_x(nw + 16 + cw, x0, x1, ZYPEROS_SCREEN_W);
		if (full > nw) ui_text_marquee(r, on, st->al_name[st->open], x, ui_cap_y(on, cy), nw, anim_now(), UI_TEXT);
		else ui_text(r, on, st->al_name[st->open], x, ui_cap_y(on, cy), -1, UI_TEXT);
		ui_text(r, off, count, x + nw + 16, ui_cap_y(off, cy), -1, UI_TEXT_DIM);
		return;
	}
	for (int i = 0; i < tabs; i++) {
		TAB[i] = WORD[id[i]];
		if (id[i] == st->tab) at = i;
	}
	for (int i = 0; i < tabs; i++) {
		w[i] = ui_text_width(i == at ? on : off, TAB[i]);
		small[i] = ui_text_width(ui_face_at(28, i == at), TAB[i]);
	}
	alb_tabs_fit(w, small, tabs, at, bw, nw2, x0, x1, ZYPEROS_SCREEN_W, &row);
	if (row.small) on = ui_face_at(28, true), off = ui_face_at(28, false);
	ui_button(r, prev, row.prev + bw / 2, cy, 32, UI_BUTTON_PLAIN);
	for (int i = row.first; i < row.first + row.n; i++) {
		TTF_Font *f = i == at ? on : off;
		char fit[64];

		x = row.x[i];
		if (i != at) {
			ui_text(r, f, TAB[i], x, ui_cap_y(f, cy), -1, UI_TEXT_DIM);
			continue;
		}
		ui_fit_text(f, TAB[i], fit, sizeof fit, row.w);
		ui_text(r, f, fit, x, ui_cap_y(f, cy), -1, UI_TEXT);
		ui_round_rect(r, &(SDL_Rect){ x, DS_ALBUM_TABS_Y + DS_ALBUM_TABS_H - 7, row.w, 5 }, 2, ui_col(theme()->accent_ink, 255));
	}
	ui_button(r, next, row.next + nw2 / 2, cy, 32, UI_BUTTON_PLAIN);
}

/* An album with no picture of its own to show: its art, on its plate. */
static void draw_album_art(album_state *st, SDL_Renderer *r, const alb_album *al, const SDL_Rect *q)
{
	const char *const *rows;
	int w, h, at;

	switch (al->kind) {
	case ALB_A_IMMICH:
		/* One of the server's whose cover is not here: a heart on its
		 * favorites, the prints on all of it, and nothing on an album */
		if (!strcmp(al->game, "favorites")) goto heart;
		if (strcmp(al->game, "all")) return;
		at = 3, rows = PIXEL_THINGS_IMMICH_PHOTOS_ALL;
		w = PIXEL_THINGS_IMMICH_PHOTOS_ALL_W, h = PIXEL_THINGS_IMMICH_PHOTOS_ALL_H;
		break;
	case ALB_A_FAV:
	heart:
		at = 0, rows = PIXEL_THINGS_ALBUM_FAVORITES;
		w = PIXEL_THINGS_ALBUM_FAVORITES_W, h = PIXEL_THINGS_ALBUM_FAVORITES_H;
		break;
	case ALB_A_FOLDER:
		at = 1, rows = PIXEL_THINGS_ALBUM_PICTURES;
		w = PIXEL_THINGS_ALBUM_PICTURES_W, h = PIXEL_THINGS_ALBUM_PICTURES_H;
		break;
	case ALB_A_DELETED:
		at = 2, rows = PIXEL_THINGS_ALBUM_DELETED;
		w = PIXEL_THINGS_ALBUM_DELETED_W, h = PIXEL_THINGS_ALBUM_DELETED_H;
		break;
	default:
		return;
	}
	if (!st->art[at]) st->art[at] = sprite_texture(r, rows, w, h);
	if (!st->art[at]) return;
	sprite_draw_in(r, st->art[at], w, h, at == 3 ? 5 : ART_CELL, q);
}

/* The few words on a picture: a pill at one of its corners */
static void draw_pill(SDL_Renderer *r, const char *s, int right, int top)
{
	TTF_Font *f = ui_face_at(24, false);
	int w = ui_text_width(f, s) + 20;
	SDL_Rect q = { right - w, top, w, 32 };

	ui_round_rect(r, &q, 16, (SDL_Color){ 0, 0, 0, 168 });
	ui_text(r, f, s, q.x + 10, ui_cap_y(f, q.y + 16), -1, (SDL_Color){ 255, 255, 255, 255 });
}

void album_play_mark(SDL_Renderer *r, float x, float cy, float h, SDL_Color c)
{
	const float w = h * .86f;
	SDL_Vertex v[3] = { { { x, cy - h / 2 }, c, { 0, 0 } }, { { x + w, cy }, c, { 0, 0 } }, { { x, cy + h / 2 }, c, { 0, 0 } } };

	SDL_RenderGeometry(r, NULL, v, 3, NULL, 0);
}

void album_lost_mark(SDL_Renderer *r, const SDL_Rect *q, bool never)
{
	const float h = (float)(q->h < q->w ? q->h : q->w) * .34f, cx = (float)q->x + (float)q->w / 2, cy = (float)q->y + (float)q->h / 2;
	const float t = h * .07f, d = h * .72f;
	const SDL_Color back = ui_col(theme()->raised, 255), ink = UI_TEXT_DIM;
	const int two[6] = { 0, 1, 2, 2, 1, 3 };

	album_play_mark(r, cx - h * .36f, cy, h, ink);
	/* The bar across it, on a wider one of the tile's own color */
	for (int k = 0; never && k < 2; k++) {
		const float w = k ? t : t * 3;
		const SDL_Color c = k ? ink : back;
		const SDL_Vertex v[4] = { { { cx - d - w, cy + d - w }, c, { 0, 0 } }, { { cx - d + w, cy + d + w }, c, { 0, 0 } },
		                          { { cx + d - w, cy - d - w }, c, { 0, 0 } }, { { cx + d + w, cy - d + w }, c, { 0, 0 } } };

		SDL_RenderGeometry(r, NULL, v, 4, two, 6);
	}
}

/* Select Several's circle at a tile's upper left, filled with a check when it
 * is picked; `part` of the way in */
static void draw_circle(SDL_Renderer *r, const SDL_Rect *q, bool on, float part, bool small)
{
	const int d = (int)lroundf((float)(small ? 24 : 38) * (.6f + .4f * part)), in = small ? 4 : 10, full = small ? 24 : 38;
	const Uint8 a = (Uint8)lroundf(255 * part);
	const SDL_Rect c = { q->x + in + (full - d) / 2, q->y + in + (full - d) / 2, d, d }, m = { c.x + 3, c.y + 3, d - 6, d - 6 };

	ui_round_rect(r, &c, d / 2, on ? ui_col(theme()->accent, a) : (SDL_Color){ 255, 255, 255, a });
	if (on) ui_glyph_draw(r, UI_GLYPH_CHECK, c.x + d / 2, c.y + d / 2, d * 3 / 5, (SDL_Color){ 20, 22, 21, a });
	else ui_round_rect(r, &m, (d - 6) / 2, (SDL_Color){ 20, 22, 21, a });
}

/* A recording's pill at its tile's lower right: the play mark and how long
 * it is; on the smallest tiles the mark alone */
static void draw_length(SDL_Renderer *r, const alb_item *it, const SDL_Rect *q, bool small)
{
	TTF_Font *f = ui_face_at(24, false);
	char s[24] = "";
	SDL_Rect p = { 0, 0, small ? 26 : 32, small ? 24 : 32 };
	const int in = small ? 4 : 6;

	if (!small && it->ms) {
		vidstill_time(it->ms, s, sizeof s);
		p.w = 12 + 14 + 8 + ui_text_width(f, s) + 12;
	}
	p.x = q->x + q->w - in - p.w;
	p.y = q->y + q->h - in - p.h;
	ui_round_rect(r, &p, p.h / 2, (SDL_Color){ 0, 0, 0, 168 });
	album_play_mark(r, (float)p.x + (s[0] ? 12 : ((float)p.w - 12) / 2 + 1), (float)p.y + (float)p.h / 2, small ? 12 : 14,
	                (SDL_Color){ 255, 255, 255, 255 });
	if (s[0]) ui_text(r, f, s, p.x + 12 + 14 + 8, ui_cap_y(f, p.y + p.h / 2), -1, (SDL_Color){ 255, 255, 255, 255 });
}

/* Where the grid is in a zoom's move: the focused cell's middle in the
 * window, that middle in the grid, how large the cells are of their size,
 * and how far the move is (1 at rest) */
typedef struct { float x, y, cx, cy, s, t; } grid_at;

static grid_at grid_now(const album_state *st, int top, unsigned now)
{
	const alb_cell *c = &st->lay.cell[st->cur];
	grid_at g = { .cx = (float)c->x + (float)c->w / 2, .cy = (float)c->y + (float)c->h / 2, .s = 1, .t = 1 };

	g.x = g.cx;
	g.y = g.cy - (float)top;
	if (zooming(st, now)) {
		g.t = ds_out((float)(now - st->zoom_at) / (float)DS_MS_MOVE);
		g.s = st->zoom_s + (1 - st->zoom_s) * g.t;
		g.x = st->zoom_x + (g.x - st->zoom_x) * g.t;
		g.y = st->zoom_y + (g.y - st->zoom_y) * g.t;
	}
	return g;
}

static SDL_Rect cell_at(const album_state *st, int i, const grid_at *g)
{
	const alb_cell *c = &st->lay.cell[i];
	float x = g->x + ((float)c->x - g->cx) * g->s, y = g->y + ((float)c->y - g->cy) * g->s;
	int l = (int)lroundf(x), t = (int)lroundf(y);

	return (SDL_Rect){ l, t + TOP(st), (int)lroundf(x + (float)c->w * g->s) - l, (int)lroundf(y + (float)c->h * g->s) - t };
}

/* The first heading worth drawing at `top`, a zoom's room over it kept: a
 * card can have a heading a day for years */
static int heads_from(const alb_layout *l, int top)
{
	int lo = 0, hi = l->nhead;

	while (lo < hi) {
		int mid = (lo + hi) / 2;

		if (l->head[mid].y < top - 2 * l->view_h) lo = mid + 1;
		else hi = mid;
	}
	return lo;
}

/* The grid's place while the card is read: plates where the first pictures
 * will be, and after a moment a line that says so */
static void draw_reading(album_state *st)
{
	SDL_Renderer *r = st->a->r;
	int w = 0, h, tile = alb_zoom_tile(st->zoom), gap = alb_gap(tile), cols, room = ZYPEROS_SCREEN_W - 2 * DS_ALBUM_SIDE;

	if (pictures(st) && st->tab != ALBUM_TAB_IMMICH) {
		cols = (room + gap + (tile + gap) / 2) / (tile + gap);
		w = (room - gap * (cols - 1)) / cols;
		h = w * 3 / 4;
		SDL_RenderSetClipRect(r, &(SDL_Rect){ 0, TOP(st), ZYPEROS_SCREEN_W, st->lay.view_h });
		for (int y = TOP(st) + DS_ALBUM_HEAD_H; y < TOP(st) + st->lay.view_h; y += h + gap)
			for (int c = 0; c < cols; c++)
				ui_round_rect(r, &(SDL_Rect){ DS_ALBUM_SIDE + c * (w + gap), y, w, h }, TILE_RADIUS, ui_col(theme()->raised, 255));
		SDL_RenderSetClipRect(r, NULL);
	}
	if (anim_now() - st->rd_at >= READ_SAID) {
		TTF_Font *f = ui_font(UI_F_META);

		ui_text(r, f, T(S_ALBUM_READING), DS_ALBUM_SIDE, ui_cap_y(f, ZYPEROS_SCREEN_H - DS_ALBUM_INFO_UP + 26), -1, UI_TEXT_DIM);
	}
}

static void draw_cells(album_state *st, int top)
{
	SDL_Renderer *r = st->a->r;
	TTF_Font *hf = ui_face_at(28, true), *nf = page_font(PAGE_META);
	int first = st->win_first, last = st->win_last;
	bool pics = pictures(st);
	unsigned now = anim_now();
	grid_at g = grid_now(st, top, now);
	char s[160];

	if (pics)
		for (int i = heads_from(&st->lay, top); i < st->lay.nhead; i++) {
			SDL_Color col = UI_TEXT_SOFT;
			int y = (int)lroundf(g.y + ((float)st->lay.head[i].y - g.cy) * g.s) + TOP(st);

			if (y > TOP(st) + st->lay.view_h) break;
			/* The headings of the new zoom come in as it settles */
			col.a = (Uint8)lroundf((float)col.a * g.t);
			head_text(st, i, s, sizeof s);
			ui_text(r, hf, s, DS_ALBUM_SIDE, ui_cap_y(hf, y + DS_ALBUM_HEAD_H / 2), -1, col);
			if (!st->list_imm) {
				/* How many are under it, but for the server's, which are not all known */
				TTF_Font *cf = ui_face_at(24, false);
				SDL_Color dim = UI_TEXT_DIM;
				char k[16];

				dim.a = col.a;
				snprintf(k, sizeof k, "%d", (i + 1 < st->lay.nhead ? st->lay.head[i + 1].item : st->nlist) - st->lay.head[i].item);
				ui_text(r, cf, k, DS_ALBUM_SIDE + ui_text_width(hf, s) + 14, ui_cap_y(hf, y + DS_ALBUM_HEAD_H / 2), -1, dim);
			}
			if (!i && st->tab != ALBUM_TAB_IMMICH && st->open < 0) album_backup_words_draw(r, ZYPEROS_SCREEN_W - DS_ALBUM_SIDE, y + DS_ALBUM_HEAD_H / 2, col.a);
		}
	/* Smaller than they will be, more of them are in sight */
	while (g.s < 1 && first > 0 && cell_at(st, first - 1, &g).y + cell_at(st, first - 1, &g).h > TOP(st)) first--;
	while (g.s < 1 && last + 1 < st->lay.n && cell_at(st, last + 1, &g).y < TOP(st) + st->lay.view_h) last++;
	for (int i = first; i <= last && i < st->lay.n; i++) {
		const alb_cell *c = &st->lay.cell[i];
		const album_tex *x = st->ntex ? &st->tex[i] : NULL;
		SDL_Rect q = cell_at(st, i, &g);

		if (q.y + q.h < TOP(st) - 80 || q.y > TOP(st) + st->lay.view_h + 80) continue;

		if (x && x->t) {
			const alb_item *of = st->tab == ALBUM_TAB_IMMICH ? NULL : cell_item(st, i);

			if (of && alb_from_immich(of)) private_mark();     /* one saved from there */
			if (pics) {
				ui_round_rect(r, &q, TILE_RADIUS, ui_col(theme()->surface, 255));
				draw_whole(r, x, &q);
			} else {
				draw_cut(r, x, &q);
			}
		} else {
			ui_round_rect(r, &q, pics ? TILE_RADIUS : CARD_RADIUS, st->list_imm ? album_imm_color(st, i) : ui_col(theme()->raised, 255));
			if (!pics) draw_album_art(st, r, &st->al[i], &q);
			else if (album_at(st, i)->lost) album_lost_mark(r, &q, album_at(st, i)->lost == ALB_LOST);
		}
		if (pics) {
			const alb_item *it = album_at(st, i);
			ui_glyph cloud = album_backup_mark(it);

			if ((it->kind == ALB_VIDEO || it->kind == ALB_CLIP) && !it->lost && !st->list_imm) draw_length(r, it, &q, c->w < SMALL_TILE);
			if (cloud != UI_GLYPH_COUNT && !st->picking) album_backup_mark_draw(r, &q, cloud);
			{
				const float t = st->pick_at && now - st->pick_at < DS_MS_QUICK ? ds_out((float)(now - st->pick_at) / DS_MS_QUICK) : 1;
				const float part = st->picking ? t : 1 - t;

				if (part > 0) draw_circle(r, &q, st->picking && picked(st, i), part, c->w < SMALL_TILE);
			}
			if (st->list_imm && album_imm_ms(st, i)) album_imm_video_mark(r, &q, album_imm_ms(st, i));
			/* On the smallest tiles the days are the line's to say, under the grid */
			if (it->days > 0) {
				if (c->w < SMALL_TILE) continue;
				snprintf(s, sizeof s, T(S_ALBUM_DAYS_LEFT), it->days);
				draw_pill(r, s, q.x + q.w - 6, q.y + 6);
			} else if (it->fav) {
				float hr = c->w < SMALL_TILE ? 7 : 10, in = hr * 2;

				draw_heart(r, (float)q.x + in, (float)(q.y + q.h) - in + 1, hr + 1, (SDL_Color){ 0, 0, 0, 120 });
				draw_heart(r, (float)q.x + in, (float)(q.y + q.h) - in, hr, (SDL_Color){ 255, 255, 255, 255 });
			}
		} else {
			const alb_album *al = &st->al[i];
			char name[160];

			if (al->count > 0) {
				snprintf(s, sizeof s, "%d", al->count);
				draw_pill(r, s, q.x + q.w - 8, q.y + q.h - 40);
			}
			ui_fit_text(nf, al->kind == ALB_A_DELETED ? T(S_ALBUM_DELETED_SHORT) : st->al_name[i], name, sizeof name, c->w - 4);
			ui_text(r, nf, name, q.x + 2, ui_cap_y(nf, q.y + q.h + 26), -1, UI_TEXT_SOFT);
		}
	}
}

/* The line under the grid: the picture's words, what kind of capture it is
 * before them, and how large its file is after them where they go by that */
#define LINE_GAP (DS_SECTION + DS_RELATED) /* between the name and the facts */
static bool name_slides(const album_state *st)
{
	return ui_text_width(page_font(PAGE_GAME_TITLE), st->name) + LINE_GAP + ui_text_width(page_font(PAGE_META), st->facts) > ZYPEROS_SCREEN_W - 2 * DS_ALBUM_SIDE;
}

static void line_words(album_state *st)
{
	alb_item *it = album_at(st, st->cur);
	char facts[sizeof st->facts], size[24];

	const char *said = facts, *sys = sort_word(st, ALB_S_SYSTEM, it);
	const alb_sort by = album_sort_now(st);
	size_t said_kind = 0;

	album_words(st, it, st->name, sizeof st->name, facts, sizeof facts);
	/* The heading says the system already, and a size takes its room */
	if (!st->list_imm && alb_of_game(it) && (by == ALB_S_SYSTEM || by == ALB_S_LARGEST) && !strncmp(facts, sys, strlen(sys)) &&
	    !strncmp(facts + strlen(sys), " \xc2\xb7 ", 4)) said = facts + strlen(sys) + 4;
	if (!st->list_imm && !it->days && alb_of_game(it)) {
		const char *kind = T(is_a_clip(it) ? S_MP4_HINT_CLIP : S_MEDIA_KIND_SHOT);

		snprintf(st->facts, sizeof st->facts, "%s \xc2\xb7 %s", kind, said);
		said_kind = strlen(kind) + strlen(" \xc2\xb7 ");
	} else snprintf(st->facts, sizeof st->facts, "%s", said);
	if (!st->list_imm && !st->list_del && album_sort_now(st) == ALB_S_LARGEST) {
		const size_t have = strlen(st->facts);

		bios_size_text((unsigned long long)item_bytes(it), size, sizeof size);
		snprintf(st->facts + have, sizeof st->facts - have, " \xc2\xb7 %s", size);
	}
	/* The name before the kind, which the picture says as well, and then
	 * before the hour, which Details says */
	if (said_kind && name_slides(st)) memmove(st->facts, st->facts + said_kind, strlen(st->facts + said_kind) + 1);
	if (name_slides(st)) {
		char when[64], day[48], *at;

		album_when_words(it->when, when, sizeof when);
		day_words(it->when, day, sizeof day);
		at = strstr(st->facts, when);
		if (at) memmove(at + strlen(day), at + strlen(when), strlen(at + strlen(when)) + 1);
	}
}

static bool sorts_here(const album_state *st) { return pictures(st) && st->nlist > 0 && !st->list_del; }

/* The page's buttons, each in its place (src/footline.h) */
static int page_hints(album_state *st, key_hint *h)
{
	int n = 0;

	h[n++] = (key_hint){ "B", T(S_GAMES_BACK) };
	h[n++] = (key_hint){ "MENU", T(S_MP4_HINT_HELP) };
	if (!pictures(st)) {
		h[n++] = (key_hint){ "A", T(S_GAMES_OPEN) };
		return n;
	}
	if (st->picking) {
		h[n++] = (key_hint){ "A", T(picked(st, st->cur) ? S_ALBUM_UNSELECT : S_ALBUM_SELECT) };
		h[n++] = (key_hint){ "START", T(st->nsel == pick_most(st) ? S_ALBUM_UNSELECT_ALL : S_ALBUM_SELECT_ALL) };
		if (st->nsel) h[n++] = (key_hint){ "X", T(S_GAMES_DETAILS) };
		return n;
	}
	h[n++] = (key_hint){ "A", T(!st->list_imm && is_a_clip(album_at(st, st->cur)) ? S_MP4_HINT_PLAY : S_GAMES_VIEW) };
	if (album_at(st, st->cur)->lost != ALB_MENDING) h[n++] = (key_hint){ "X", T(S_GAMES_DETAILS) };
	if (sorts_here(st)) h[n++] = (key_hint){ "Y", T(S_ALBUM_HINT_SORT) };
	if (album_has_pics(st) && abk_of(&st->keys, IN_START) < 0) h[n++] = (key_hint){ "START", T(S_ALBUM_HINT_SHOW) };
	return n;
}

static void album_draw(album_state *st)
{
	app *a = st->a;
	SDL_Renderer *r = a->r;
	unsigned now = anim_now();
	int W = ZYPEROS_SCREEN_W, H = ZYPEROS_SCREEN_H, top = (int)lroundf(top_now(st, now));
	int info = H - DS_ALBUM_INFO_UP + 26, foot = H - (768 - DS_FOOT_Y), nf = 0;
	bool pics = pictures(st);
	key_hint hints[6];
	float ring[4];

	/* The server's photos and albums, their names too, with a photo here or
	 * none yet: never in a recording */
	if (st->tab == ALBUM_TAB_IMMICH) private_mark();
	draw_background(a);
	draw_status(a);
	draw_tabs(st);

	if (!st->lay.n) {
		TTF_Font *f = ui_font(UI_F_META);
		bool del = st->open >= 0 && st->al[st->open].kind == ALB_A_DELETED;

		if (st->rd) draw_reading(st);
		else if (st->tab == ALBUM_TAB_IMMICH) {
			const int cy = TOP(st) + st->lay.view_h / 2;
			const bool offline = !album_imm_waits(st) && imp_offline();
			if (offline) ui_text(r, f, album_imm_reason(), W / 2, ui_cap_y(f, cy - DS_GRID * 4), 0, UI_TEXT);
			ui_text(r, f, album_imm_nothing(st), W / 2, ui_cap_y(f, cy + (offline ? DS_GRID * 4 : 0)), 0, UI_TEXT_DIM);
		}
		else ui_text(r, f, T(del ? S_ALBUM_DELETED_EMPTY : S_ALBUM_EMPTY), W / 2, ui_cap_y(f, TOP(st) + st->lay.view_h / 2), 0, UI_TEXT_DIM);
		hints[nf++] = (key_hint){ "B", T(S_GAMES_BACK) };
		hints[nf++] = (key_hint){ "MENU", T(S_MP4_HINT_HELP) };
		footline_draw(r, hints, nf, foot, 255);
		return;
	}

	textures(st, top);
	SDL_RenderSetClipRect(r, &(SDL_Rect){ 0, TOP(st), W, st->lay.view_h });
	draw_cells(st, top);
	for (int k = 0; k < 4; k++) ring[k] = glide(st->ring_from[k], st->ring_to[k], st->ring_at, now, DS_MS_QUICK);
	if (zooming(st, now)) {
		grid_at g = grid_now(st, top, now);
		SDL_Rect q = cell_at(st, st->cur, &g);

		ring[0] = (float)q.x, ring[1] = (float)(q.y - TOP(st) + top), ring[2] = (float)q.w, ring[3] = (float)q.h;
	}
	ds_focus_ring(r, (SDL_FRect){ ring[0], ring[1] + (float)(TOP(st) - top), ring[2], ring[3] },
	              pics ? TILE_RADIUS : CARD_RADIUS, 255);
	SDL_RenderSetClipRect(r, NULL);

	/* The heading that scrolled away, kept in sight */
	if (pics) {
		int hi = alb_head_at(&st->lay, top);

		if (hi >= 0) {
			TTF_Font *f = ui_face_at(26, true);
			char s[160];
			int w;

			head_text(st, hi, s, sizeof s);
			w = ui_text_width(f, s) + 32;
			ui_round_rect(r, &(SDL_Rect){ DS_ALBUM_SIDE - 8, TOP(st) + 4, w, 42 }, 21, ui_col(theme()->ground, 230));
			ui_text(r, f, s, DS_ALBUM_SIDE + 8, ui_cap_y(f, TOP(st) + 25), -1, UI_TEXT_SOFT);
		}
	}
	/* With no way to the server: only what was seen before shows */
	const char *s = album_imm_pill(st);
	if (s) {
		TTF_Font *f = ui_face_at(26, false);
		int w = ui_text_width(f, s) + 32;

		ui_round_rect(r, &(SDL_Rect){ W - DS_ALBUM_SIDE + 8 - w, TOP(st) + 4, w, 42 }, 21, ui_col(theme()->ground, 230));
		ui_text(r, f, s, W - DS_ALBUM_SIDE - 8, ui_cap_y(f, TOP(st) + 25), 1, UI_TEXT_DIM);
	}
	/* The rail, as the Grid view's */
	if (st->lay.height > st->lay.view_h) {
		int x = W - DS_RAIL_INSET - DS_BAR, h = st->lay.view_h - 16, mh = h * st->lay.view_h / st->lay.height, my;

		if (mh < DS_RAIL_MIN) mh = DS_RAIL_MIN;
		my = TOP(st) + 8 + (int)((long)(h - mh) * top / (st->lay.height - st->lay.view_h));
		ui_round_rect(r, &(SDL_Rect){ x, TOP(st) + 8, DS_BAR, h }, DS_BAR / 2, ui_col(theme()->track, 255));
		ui_round_rect(r, &(SDL_Rect){ x, my, DS_BAR, mh }, DS_BAR / 2, ui_col(theme()->accent_ink, 255));
	}

	/* The line about what is in focus: its name, and at the right its facts */
	{
		TTF_Font *title = page_font(PAGE_GAME_TITLE), *meta = page_font(PAGE_META);
		int x = DS_ALBUM_SIDE, right = W - DS_ALBUM_SIDE, room, fw;
		bool fav = false;

		if (st->words_for != st->cur) {
			if (pics) {
				line_words(st);
			} else {
				const alb_album *al = &st->al[st->cur];

				snprintf(st->name, sizeof st->name, "%s", st->al_name[st->cur]);
				st->facts[0] = '\0';
				if (al->count >= 0) snprintf(st->facts, sizeof st->facts, TN(S_ALBUM_COUNT, al->count), al->count);
			}
			st->words_for = st->cur;
			st->name_at = now;
		}
		if (pics) fav = album_at(st, st->cur)->fav && !st->list_del;
		fw = ui_text_width(meta, st->facts);
		ui_text(r, meta, st->facts, right, ui_cap_y(meta, info), 1, UI_TEXT_DIM);
		if (fav) {
			float hr = ui_cap_height(title) * .55f;

			draw_heart(r, (float)x + hr, (float)info, hr, ui_col(theme()->favorite, 255));
			x += (int)lroundf(hr * 2) + 16;
		}
		room = right - fw - LINE_GAP - x;
		if (ui_text_width(title, st->name) > room) ui_text_marquee(r, title, st->name, x, ui_cap_y(title, info), room, now - st->name_at, UI_TEXT);
		else ui_text(r, title, st->name, x, ui_cap_y(title, info), -1, UI_TEXT);
	}

	if (st->doing_of) {
		/* What is done to all that were picked: how far it is, in the buttons' place */
		TTF_Font *f = ui_font(UI_F_META);
		char s[48];

		snprintf(s, sizeof s, "%d / %d", st->doing, st->doing_of);
		ui_text(r, f, s, W / 2, ui_cap_y(f, foot), 0, UI_TEXT_DIM);
		return;
	}
	nf = page_hints(st, hints);
	footline_draw(r, hints, nf, foot, 255);
}

#ifdef ZYPEROS_DESK
/* tools/desk's `state`: "Captures All", "Photos Albums", "Captures <the album
 * that is open> <its tab>" or "Photos <the album that is open>", the focused place, and the picture's path or the
 * album's name ("" with nothing in sight): tools/album-walk-check.py */
static void album_desk_note(const album_state *st)
{
	char screen[192];

	static const char *const TAB[ALBUM_TABS] = { "All", "Screenshots", "Clips", "Pictures", "Albums", "Immich" };

	snprintf(screen, sizeof screen, "%s %s%s%s", st->section == ALB_CAPTURES ? "Captures" : "Photos",
	         st->open >= 0 ? st->al_name[st->open] : "", st->open >= 0 && st->drop ? " " : "",
	         st->open < 0 || st->drop ? TAB[st->tab] : "");
	desk_note_focus(screen, st->lay.n ? st->cur : -1,
	                !st->lay.n ? "" : pictures(st) ? album_at(st, st->cur)->path : st->al_name[st->cur]);
}
#endif

static void album_base(app *a, void *ctx)
{
	(void)a;
	album_draw(ctx);
}

void album_draw_page(album_state *st)
{
	album_draw(st);
}

SDL_Rect album_cell_on_screen(const album_state *st, int i)
{
	const alb_cell *c;

	if (i < 0 || i >= st->lay.n) return (SDL_Rect){ ZYPEROS_SCREEN_W / 2, ZYPEROS_SCREEN_H / 2, 0, 0 };
	c = &st->lay.cell[i];
	return (SDL_Rect){ c->x, c->y + TOP(st) - st->top_to, c->w, c->h };
}

void album_focus(album_state *st, int to)
{
	if (to < 0 || to >= st->lay.n) return;
	st->cur = to;
	st->top_from = st->top_to = alb_aim(&st->lay, to, st->top_to);
	st->top_at = 0;
	st->words_for = -1;
	ring_rest(st);
	textures(st, st->top_to);
}

void album_tile_draw(album_state *st, int i, const SDL_Rect *dst)
{
	if (alb_from_immich(album_at(st, i))) private_mark();
	if (i >= 0 && i < st->ntex && st->tex[i].t) draw_cut(st->a->r, &st->tex[i], dst);
	else ui_round_rect(st->a->r, dst, TILE_RADIUS, st->list_imm ? album_imm_color(st, i) : ui_col(theme()->raised, 255));
}

/* ---- Album's menu ------------------------------------------------------- */

static const str_id ZOOM[ALB_ZOOMS] = { S_ALBUM_ZOOM_DAYS, S_ALBUM_ZOOM_RECENT, S_ALBUM_ZOOM_MONTHS, S_ALBUM_ZOOM_YEARS };

/* What can be sorted by, as the menu's rows say it */
static const char *sort_name(alb_sort s)
{
	static const str_id NAME[ALB_SORTS] = { [ALB_S_NEWEST] = S_ALBUM_NEWEST, [ALB_S_OLDEST] = S_ALBUM_OLDEST, [ALB_S_GAME] = S_ALBUM_SORT_GAME,
	                                        [ALB_S_SYSTEM] = S_SORT_SYSTEM, [ALB_S_LARGEST] = S_ALBUM_SORT_LARGEST, [ALB_S_TYPE] = S_ALBUM_SORT_TYPE };

	return T(NAME[s]);
}

static void menu_under(app *a, void *ctx)
{
	album_state *st = ctx;

	(void)a;
	texload_deliver(theme_index(), album_got, st);
	album_draw(st);
}

/* A menu over the page closed: false when MP4 is to close with it */
static bool menu_back(album_state *st, int picked)
{
	if (picked != BOTTOM_GONE && st->a->running && !g_mp4_gone) return true;
	st->how = MP4_CLOSE;
	return false;
}

help_section album_help(const album_state *st)
{
	return st->section == ALB_PHOTOS ? HELP_PHOTOS : st->tab == ALBUM_TAB_CLIPS ? HELP_CLIPS : HELP_CAPTURES;
}

/* Sort By: the order that is on has a check. False when the page closes. */
static bool sort_menu(album_state *st)
{
	alb_sort by[ALB_SORTS];
	ds_bottom_row row[ALB_SORTS];
	const int n = sorts_of(st, by);
	bottom_run b = { .under = menu_under, .under_ctx = st };
	int k;

	for (int i = 0; i < n; i++) {
		const bool on = by[i] == album_sort_now(st);

		row[i] = (ds_bottom_row){ .word = sort_name(by[i]), .on = on };
		if (on) b.m.sel = i;
	}
	b.m.title = T(S_SYSMENU_SORT_BY);
	b.m.row = row;
	b.m.nrows = n;
	k = bottom_menu_run(st->a, &b, true);
	if (!menu_back(st, k)) return false;
	if (k < 0 || by[k] == album_sort_now(st)) return true;
	st->sort = by[k];
	/* A game's own is for as long as it is open */
	if (st->open < 0 || !st->drop) db_set_int(db_dev(), SORT_KEY[st->section], st->sort);
	memset(st->keep_cur, 0, sizeof st->keep_cur);
	memset(st->keep_top, 0, sizeof st->keep_top);
	list_build(st, 0, 0);
	return true;
}

typedef enum { AM_SHOW, AM_SEVERAL, AM_SORT, AM_FAVS, AM_DELETED, AM_ZOOM, AM_KEYS, AM_IMMICH, AM_ALL, AM_NONE, AM_MOST } page_row;
typedef struct {
	album_state *st;
	ds_bottom_row row[AM_MOST];
	page_row id[AM_MOST];
	int n;
} page_rows;

static void page_put(page_rows *c, page_row id, const char *word, const char *value, bool dead)
{
	c->id[c->n] = id;
	c->row[c->n++] = (ds_bottom_row){ .word = word, .value = value, .dead = dead };
}

static void page_rows_now(bottom_run *b)
{
	page_rows *c = b->ctx;
	album_state *st = c->st;

	c->n = 0;
	if (st->picking) {
		page_put(c, AM_ALL, T(S_ALBUM_SELECT_ALL), NULL, st->nsel == pick_most(st));
		page_put(c, AM_NONE, T(S_ALBUM_UNSELECT_ALL), NULL, !st->nsel);
	} else {
		if (album_has_pics(st)) page_put(c, AM_SHOW, T(S_ALBUM_SHOW), NULL, false);
		if (pictures(st) && st->nlist) page_put(c, AM_SEVERAL, T(S_ALBUM_SEVERAL), NULL, false);
		if (sorts_here(st)) page_put(c, AM_SORT, T(S_SYSMENU_SORT_BY), sort_name(album_sort_now(st)), false);
		if (st->section == ALB_CAPTURES && st->open < 0) {
			page_put(c, AM_FAVS, T(S_LIBRARY_FAVORITES), NULL, false);
			page_put(c, AM_DELETED, T(S_ALBUM_DELETED), NULL, false);
		}
		page_put(c, AM_ZOOM, T(S_ALBUM_ZOOM), T(ZOOM[st->zoom]), !pictures(st));
		page_put(c, AM_KEYS, T(S_ALBUM_SHORTCUTS), NULL, false);
		if (st->section == ALB_PHOTOS && immichd_on()) page_put(c, AM_IMMICH, "Immich", immich_row_value(), false);
	}
	b->m.row = c->row;
	b->m.nrows = c->n;
}

/* Zoom turns where it is read, the page under the menu with it */
static bool page_rows_turn(bottom_run *b, int row, int d)
{
	page_rows *c = b->ctx;

	if (c->id[row] != AM_ZOOM) return false;
	zoom_to(c->st, (c->st->zoom + d + ALB_ZOOMS) % ALB_ZOOMS);
	return true;
}

/* Immich's settings were open: what shows of it can be other, or nothing */
static void imm_changed(album_state *st)
{
	album_imm_close(st);
	if (st->tab != ALBUM_TAB_IMMICH) return;
	st->open = -1;
	if (!album_imm_on()) st->tab = ALBUM_TAB_LIBRARY;
	albums_build(st);
	list_build(st, 0, 0);
}

static void show_from_here(album_state *st)
{
	album_focus(st, album_show(st, st->cur));
}

static void pick_every(album_state *st, bool on)
{
	for (int i = 0; i < st->nlist; i++) pick_set(st, i, on);
	st->tog = -1;
}

/* MENU on the page. False when the page closes. */
static bool page_menu(album_state *st)
{
	page_rows c = { .st = st };
	bottom_run b = { .under = menu_under, .under_ctx = st, .live = true, .rows = page_rows_now, .turn = page_rows_turn, .ctx = &c,
	                 .help = album_help(st), .help_first = true, .quick = true };
	int k;

	b.m.title = album_section_name(st);
	k = bottom_menu_run(st->a, &b, true);
	if (!menu_back(st, k)) return false;
	if (k < 0) return true;
	switch (c.id[k]) {
	case AM_SHOW: show_from_here(st); break;
	case AM_SEVERAL: if (!pick_start(st)) uisound_play(DS_SOUND_DENY); break;
	case AM_SORT: return sort_menu(st);
	case AM_FAVS: open_from(st, 0); break;
	case AM_DELETED: open_from(st, st->nal - 1); break;
	case AM_KEYS: album_keys_screen(st->a, &st->keys); break;
	case AM_IMMICH:
		immich_row_open(st->a);
		imm_changed(st);
		break;
	case AM_ALL: pick_every(st, true); break;
	case AM_NONE: pick_every(st, false); break;
	default: break;
	}
	return menu_back(st, BOTTOM_CLOSED);
}

/* ---- the keys ----------------------------------------------------------- */

static void said_failed(album_state *st)
{
	uisound_play(DS_SOUND_DENY);
	result_message(st->a, album_section_name(st), T(S_ALBUM_NOT_MOVED));
}

/* The question before a picture leaves the card for good. That Immich has it
 * is said only when it said so a moment ago (immichd_seek, as the picture's
 * menu opened), and else nothing of Immich. */
static bool forever_ask(album_state *st, int at, cq_id ask, cq_id stays)
{
	app *a = st->a;
	char q[512];

	if (immichd_stays(album_at(st, at)->path)) ask = stays;
	cq_text(ask, q, sizeof q);
	return confirm_ask(a, ask, q) && a->running;
}

/* Delete on a card with no room for a line in Recently Deleted's list, when
 * the player deletes to make room: off the card, asked first */
static bool delete_full(album_state *st, int at)
{
	if (!forever_ask(st, at, CQ_ALBUM_FULL, CQ_ALBUM_FULL_STAYS)) return false;
	if (!alb_remove(db_lib(), P_CARD, album_at(st, at))) { said_failed(st); return false; }
	album_left(st, at, true);
	return true;
}

bool album_do_delete(album_state *st, int at)
{
	if (!alb_delete(db_lib(), P_CARD, album_at(st, at), album_now() / 86400)) {
		if (errno == ENOSPC) return delete_full(st, at);
		said_failed(st);
		return false;
	}
	uisound_play(DS_SOUND_ACCEPT);
	hometoast_say(TOASTART_CAMERA, TOAST_PLAIN, T(S_ALBUM_MOVED), true);
	album_left(st, at, true);
	immichd_look();
	return true;
}

bool album_do_delete_lost(album_state *st, int at)
{
	app *a = st->a;

	uisound_play(DS_SOUND_ACCEPT);
	if (!confirm_ask(a, CQ_ALBUM_FOREVER, T(S_ALBUM_BROKEN_ASK)) || !a->running) return false;
	if (!alb_remove(db_lib(), P_CARD, album_at(st, at))) { said_failed(st); return false; }
	album_left(st, at, true);
	return true;
}

bool album_do_again(album_state *st, int at)
{
	if (!albmend_again(P_CARD, album_at(st, at)->path)) { said_failed(st); return false; }
	uisound_play(DS_SOUND_ACCEPT);
	hometoast_say(TOASTART_CAMERA, TOAST_PLAIN, T(S_ALBUM_MENDING), true);
	card_item(st, at)->lost = ALB_MENDING;
	return true;
}

bool album_do_restore(album_state *st, int at)
{
	alb_item x = *album_at(st, at);

	if (!alb_restore(P_CARD, &x)) { said_failed(st); return false; }
	uisound_play(DS_SOUND_ACCEPT);
	hometoast_say(TOASTART_CAMERA, TOAST_DONE, T(S_ALBUM_RESTORED), true);
	album_came_back(st, at, x);
	immichd_look();
	return true;
}

bool album_do_forever(album_state *st, int at)
{
	uisound_play(DS_SOUND_ACCEPT);
	if (!forever_ask(st, at, CQ_ALBUM_FOREVER, CQ_ALBUM_FOREVER_STAYS)) return false;
	if (!alb_forever(P_CARD, album_at(st, at))) { said_failed(st); return false; }
	album_left(st, at, true);
	return true;
}

bool album_do_fav(album_state *st, int at)
{
	alb_item *it = album_at(st, at);

	if (st->list_del || it->lost || !alb_fav_set(db_lib(), it, !it->fav)) { uisound_play(DS_SOUND_DENY); return false; }
	uisound_play(DS_SOUND_ACCEPT);
	/* In Favorites, one that is no favorite any more leaves the album */
	if (st->open >= 0 && st->al[st->open].kind == ALB_A_FAV) album_left(st, at, false);
	else if (st->tab != ALBUM_TAB_IMMICH) albums_build(st);
	return true;
}

/* Use as Cover (Board 21): the picture copied in as the game's cover, as
 * the row of that name in the game's details does (media_screen.h), the
 * cover from before its screenshots kept as Before */
bool album_do_cover(album_state *st, int at, int shelf, int game)
{
	app *a = st->a;
	const system_cfg *s = &a->sys.systems[shelf];
	const game_entry *g = &sys_games_c(&a->view[shelf])->items[game];
	const alb_item *it = album_at(st, at);
	const char *roms = game_roms_root(s, g), *folder = game_folder(s, g);
	char from[1536], dest[1536], said[320];

	album_path(it, from, sizeof from);
	/* One from Pictures was put there by anyone: a file that is no picture
	 * is not made a cover, which no page here would show */
	if (it->kind == ALB_PIC && !art_is_cover(from)) {
		result_message(a, album_section_name(st), T(S_MEDIA_NOT_PICTURE));
		return false;
	}
	/* One from Pictures is the player's own, and has no record */
	if (it->kind == ALB_PIC ? !mf_file_use(roms, folder, g->name, from, NULL, dest, (int)sizeof dest)
	                        : !mf_file_use_own(roms, folder, g->name, from, it->when, dest, (int)sizeof dest)) {
		result_message(a, album_section_name(st), T(mf_file_name_fits(g->name) ? S_MEDIA_UNCHANGED : S_MEDIA_NAME_LONG));
		return false;
	}
	art_shrink(dest);
	st->covers_changed = true;
	if (coverkeep_out(P_CARD, roms, folder, g->name)) snprintf(said, sizeof said, "%s", T(S_MEDIA_KEPT));
	else snprintf(said, sizeof said, T(S_ALBUM_COVER_NOW), g->title);
	hometoast_say(TOASTART_CAMERA, TOAST_DONE, said, true);
	return true;
}

/* ---- to all that are picked ---------------------------------------------- */

/* A long one says how far it is, ten times a second */
static void all_said(album_state *st, unsigned *last)
{
	if (anim_now() - *last < 100) return;
	*last = anim_now();
	album_draw(st);
	plat_draw_osd(st->a->r);
	plat_present();
}

bool album_do_all(album_state *st, album_all what)
{
	static const str_id SAID[] = { [ALBUM_ALL_FAV] = S_ALBUM_N_FAVED, [ALBUM_ALL_UNFAV] = S_ALBUM_N_UNFAVED, [ALBUM_ALL_DELETE] = S_ALBUM_N_MOVED,
	                               [ALBUM_ALL_RESTORE] = S_ALBUM_N_RESTORED };
	const bool gone = what == ALBUM_ALL_DELETE;
	unsigned last = anim_now();
	int done = 0, asked = st->nsel, cur = st->cur, before = 0;
	bool failed = false;
	alb_item *back = NULL;
	kept_tex *k;
	char s[320];
	int n;

	if (st->list_imm || !asked) { uisound_play(DS_SOUND_DENY); return false; }
	if (what == ALBUM_ALL_FOREVER) {
		uisound_play(DS_SOUND_ACCEPT);
		snprintf(s, sizeof s, TN(S_ALBUM_N_FOREVER_ASK, asked), asked);
		if (!confirm_ask(st->a, CQ_ALBUM_FOREVER, s) || !st->a->running) return false;
	}
	if (what == ALBUM_ALL_RESTORE && !(back = malloc((size_t)asked * sizeof *back))) { said_failed(st); return false; }
	st->doing_of = asked;
	for (int i = 0; i < st->nlist && !failed; i++) {
		alb_item *it = album_at(st, i);

		if (!it->pick) continue;
		switch (what) {
		case ALBUM_ALL_FAV:
		case ALBUM_ALL_UNFAV: failed = it->fav != (what == ALBUM_ALL_FAV) && !alb_fav_set(db_lib(), it, what == ALBUM_ALL_FAV); break;
		case ALBUM_ALL_DELETE: failed = !alb_delete(db_lib(), P_CARD, it, album_now() / 86400); break;
		case ALBUM_ALL_RESTORE:
			back[done] = *it;
			failed = !alb_restore(P_CARD, &back[done]);
			break;
		case ALBUM_ALL_FOREVER: failed = !alb_forever(P_CARD, it); break;
		}
		if (failed) break;
		/* What is still marked after this is what is left of the card's own */
		it->pick = 2;
		done++;
		before += i < cur;
		st->doing = done;
		all_said(st, &last);
	}
	st->doing = st->doing_of = 0;
	n = tex_keep(st, &k);
	if (gone) {
		int to = 0;

		for (int i = 0; i < st->n; i++)
			if (st->it[i].pick != 2) st->it[to++] = st->it[i];
		st->n = to;
	}
	pick_stop(st);
	for (int i = 0; back && i < done; i++) {
		back[i].days = back[i].fav = back[i].pick = 0;
		alb_put_in(&st->it, &st->n, &back[i]);
	}
	free(back);
	if (what >= ALBUM_ALL_DELETE) deleted_read(st);
	/* The one the cursor was on, or the next that is left */
	if (what >= ALBUM_ALL_DELETE || (st->open >= 0 && st->al[st->open].kind == ALB_A_FAV && what == ALBUM_ALL_UNFAV)) cur -= before;
	list_again(st, cur);
	tex_back(st, k, n);
	if (what >= ALBUM_ALL_DELETE) immichd_look();
	if (failed) {
		said_failed(st);
	} else if (what != ALBUM_ALL_FOREVER) {
		uisound_play(DS_SOUND_ACCEPT);
		snprintf(s, sizeof s, TN(SAID[what], done), done);
		hometoast_say(TOASTART_CAMERA, what == ALBUM_ALL_DELETE ? TOAST_PLAIN : TOAST_DONE, s, true);
	}
	return done > 0;
}

/* X while several are picked: what can be done to all of them. False when the
 * page closes. */
static bool several_menu(album_state *st)
{
	ds_bottom_row row[2];
	album_all what[2];
	int n = 0, k;
	char title[96];
	bottom_run b = { .under = menu_under, .under_ctx = st, .help = album_help(st) };

	if (st->list_imm) {
		row[n++] = (ds_bottom_row){ .word = T(S_IMMICH_SAVE) };
	} else if (st->list_del) {
		what[n] = ALBUM_ALL_RESTORE;
		row[n++] = (ds_bottom_row){ .word = T(S_ALBUM_RESTORE) };
		what[n] = ALBUM_ALL_FOREVER;
		row[n++] = (ds_bottom_row){ .word = T(S_ALBUM_FOREVER) };
	} else {
		bool all = true;

		/* All of them favorites already: taken off, else all made one */
		for (int i = 0; i < st->nlist; i++) all = all && (!picked(st, i) || album_at(st, i)->fav);
		what[n] = all ? ALBUM_ALL_UNFAV : ALBUM_ALL_FAV;
		row[n++] = (ds_bottom_row){ .word = T(all ? S_ALBUM_FAV_REMOVE : S_ALBUM_FAV_ADD) };
		what[n] = ALBUM_ALL_DELETE;
		row[n++] = (ds_bottom_row){ .word = T(S_GAMEMENU_DELETE_YES) };
	}
	snprintf(title, sizeof title, TN(S_ALBUM_SELECTED, st->nsel), st->nsel);
	b.m.title = title;
	b.m.row = row;
	b.m.nrows = n;
	k = bottom_menu_run(st->a, &b, true);
	if (!menu_back(st, k)) return false;
	if (k < 0) return true;
	if (st->list_imm) {
		if (album_imm_save_all(st)) pick_stop(st);
	} else {
		album_do_all(st, what[k]);
	}
	return menu_back(st, BOTTOM_CLOSED);
}

static void turn_tab(album_state *st, int d)
{
	int id[ALBUM_TABS], at = 0;
	const int n = tabs_of(st, id);
	const bool inside = st->open >= 0;

	/* In an open album each tab starts at its first */
	if (!inside) {
		st->keep_cur[st->tab] = st->cur;
		st->keep_top[st->tab] = (int)lroundf(top_now(st, anim_now()));
	}
	for (int i = 0; i < n; i++)
		if (id[i] == st->tab) at = i;
	st->tab = id[(at + d + n) % n];
	if (st->section == ALB_PHOTOS) albums_build(st);
	list_build(st, inside ? 0 : st->keep_cur[st->tab], inside ? 0 : st->keep_top[st->tab]);
}

/* Only This Game: everything of the game of place `at`, Captures' own album,
 * from Photos too, where B goes back to */
static void only_game(album_state *st, int at)
{
	const alb_item it = *album_at(st, at);
	const struct { alb_section section; int tab, top_to; alb_sort sort; } was = { st->section, st->tab, st->top_to, st->sort };

	if (was.section == ALB_PHOTOS) {
		st->section = ALB_CAPTURES;
		albums_build(st);
	}
	for (int i = 0; i < st->nal; i++) {
		if (st->al[i].kind != ALB_A_GAME || !alb_in_album(&st->al[i], &it)) continue;
		open_from(st, i);
		if (was.section == ALB_PHOTOS) {
			st->back_section = was.section;
			st->back_tab = was.tab;
			st->back_cur = at;
			st->back_top = was.top_to;
			st->back_sort = was.sort;
		}
		return;
	}
	st->section = was.section;
	albums_build(st);
}

/* A press on a picture. False when the page is to close. */
static bool picture_open(album_state *st, bool details)
{
	app *a = st->a;
	int to = album_view(st, st->cur, album_cell_on_screen(st, st->cur), details);

	if (to == ALBUM_VIEW_PLAY) return false;
	if (to >= 0) {
		album_focus(st, to);
		if (st->only_asked) only_game(st, to);
	}
	mp4_input_reset();
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	return true;
}

static bool picture_keys(album_state *st)
{
	app *a = st->a;
	bool stays;

	/* One that is being repaired has no Details: not known yet what it is */
	if (a->in.pressed[IN_X] && album_at(st, st->cur)->lost == ALB_MENDING) {
		uisound_play(DS_SOUND_DENY);
		return true;
	}
	/* A opens it; X opens it with Details up, and is back here as they close */
	if (a->in.pressed[IN_ACCEPT] || a->in.pressed[IN_X]) {
		uisound_play(DS_SOUND_ACCEPT);
		stays = picture_open(st, a->in.pressed[IN_X]);
		st->only_asked = false;
		return stays;
	}
	return true;
}

/* While several are picked, the buttons that have a meaning of their own
 * then. 1 when one was pressed, 0 for none of them, -1 when the page closes. */
static int several_keys(album_state *st)
{
	app *a = st->a;

	if (a->in.pressed[IN_BACK]) {
		uisound_play(DS_SOUND_BACK);
		pick_stop(st);
		return 1;
	}
	if (a->in.pressed[IN_X]) {
		if (!st->nsel) { uisound_play(DS_SOUND_DENY); return 1; }
		uisound_play(DS_SOUND_ACCEPT);
		return several_menu(st) ? 1 : -1;
	}
	if (a->in.pressed[IN_START]) {
		uisound_play(DS_SOUND_ACCEPT);
		pick_every(st, st->nsel != pick_most(st));
		return 1;
	}
	if (a->in.pressed[IN_ACCEPT]) {
		if (!may_pick(st, st->cur)) { uisound_play(DS_SOUND_DENY); return 1; }
		uisound_play(DS_SOUND_ACCEPT);
		pick_set(st, st->cur, !picked(st, st->cur));
		return 1;
	}
	if (a->in.pressed[IN_Y] || a->in.pressed[st->keys.key[ABK_PREV]] || a->in.pressed[st->keys.key[ABK_NEXT]]) {
		uisound_play(DS_SOUND_DENY);
		return 1;
	}
	return 0;
}

/* This pass's keys; false when the page closes */
static bool album_keys(album_state *st)
{
	app *a = st->a;
	in_button b = in_repeat(&a->in, IN_LEFT) ? IN_LEFT : in_repeat(&a->in, IN_RIGHT) ? IN_RIGHT :
	              in_repeat(&a->in, IN_UP) ? IN_UP : in_repeat(&a->in, IN_DOWN) ? IN_DOWN : IN_NONE;
	const in_button prev = st->keys.key[ABK_PREV], next = st->keys.key[ABK_NEXT], out = st->keys.key[ABK_OUT], in = st->keys.key[ABK_IN];
	int k;

	/* While the card is read there is nothing to do but leave */
	if (st->rd) {
		if (a->in.pressed[IN_BACK]) uisound_play(DS_SOUND_BACK);
		return !a->in.pressed[IN_BACK];
	}
	if (st->picking && !st->nlist) pick_stop(st);
	if (a->in.pressed[IN_MENU]) {
		uisound_play(DS_SOUND_ACCEPT);
		return page_menu(st);
	}
	if (st->picking && (k = several_keys(st))) return k > 0;
	if (a->in.pressed[IN_BACK]) {
		uisound_play(DS_SOUND_BACK);
		if (st->open < 0 || st->alone) return false;
		if (st->drop) {
			opened_back(st);
		} else {
			st->open = -1;
			list_build(st, st->keep_cur[st->tab], st->keep_top[st->tab]);
		}
		return true;
	}
	if ((st->open < 0 || st->drop) && (a->in.pressed[prev] || a->in.pressed[next])) {
		step_sound(a, a->in.pressed[prev] ? IN_L1 : IN_R1, 0, 1);
		turn_tab(st, a->in.pressed[prev] ? -1 : 1);
		return true;
	}
	if (a->in.pressed[IN_Y] && sorts_here(st)) {
		uisound_play(DS_SOUND_ACCEPT);
		return sort_menu(st);
	}
	if (a->in.pressed[IN_START] && abk_of(&st->keys, IN_START) < 0 && album_has_pics(st)) {
		uisound_play(DS_SOUND_ACCEPT);
		show_from_here(st);
		return true;
	}
	/* What a button has no use for here is said, as anywhere */
	if (a->in.pressed[IN_Y] || (a->in.pressed[IN_START] && abk_of(&st->keys, IN_START) < 0) ||
	    (a->in.pressed[IN_X] && (!st->lay.n || !pictures(st)))) {
		uisound_play(DS_SOUND_DENY);
		return true;
	}
	if (!st->lay.n) return true;
	if (a->in.pressed[out] || a->in.pressed[in]) {
		int z = st->zoom + (a->in.pressed[out] ? 1 : -1);

		if (!pictures(st) || z < 0 || z >= ALB_ZOOMS) {
			uisound_play(DS_SOUND_EDGE);
		} else {
			step_sound(a, a->in.pressed[out] ? IN_L1 : IN_R1, 0, 1);
			zoom_to(st, z);
			fprintf(stderr, "album: zoom %d\n", z);
		}
		return true;
	}
	if (b != IN_NONE) {
		int to = alb_move(&st->lay, st->cur, b == IN_LEFT ? -1 : b == IN_RIGHT ? 1 : 0, b == IN_UP ? -1 : b == IN_DOWN ? 1 : 0);

		/* An end: heard on the press, never again while it is held */
		if (to < 0) {
			if (a->in.pressed[b]) uisound_play(DS_SOUND_EDGE);
		} else {
			step_sound(a, b, st->cur, to);
			focus_to(st, to);
		}
		return true;
	}
	if (st->picking) return true;
	if (pictures(st)) {
		return picture_keys(st);
	} else if (a->in.pressed[IN_ACCEPT]) {
		uisound_play(DS_SOUND_ACCEPT);
		st->keep_cur[st->tab] = st->cur;
		st->keep_top[st->tab] = st->top_to;
		st->open = st->cur;
		if (st->tab == ALBUM_TAB_IMMICH) album_imm_opened(st);
		list_build(st, 0, 0);
	}
	return true;
}

/* ---- the page ----------------------------------------------------------- */

/* The card's pictures are read: into the page */
static void card_in(album_state *st)
{
	model_take(st);
	list_build(st, 0, 0);
}

static void album_open(album_state *st, app *a, alb_section s, bool wait)
{
	memset(st, 0, sizeof *st);
	st->a = a;
	st->section = st->back_section = s;
	st->how = MP4_BACK;
	st->open = -1;
	st->win_last = -1;
	st->view_for = -1;
	st->play_shelf = st->play_game = -1;
	st->sort = (alb_sort)db_get_int(db_dev(), SORT_KEY[s], ALB_S_NEWEST);
	st->zoom = db_get_int(db_dev(), ZOOM_KEY[s], ALB_ZOOM_SHIPS);
	if (st->zoom < 0 || st->zoom >= ALB_ZOOMS) st->zoom = ALB_ZOOM_SHIPS;
	album_keys_load(&st->keys);
	st->mended = albmend_count();
	st->rd = album_read_start(a);
	st->rd_at = anim_now();
	list_build(st, 0, 0);
	/* A shot is of the page with its pictures, however long they take */
	if (st->rd && album_read_done(st->rd, wait ? SDL_MUTEX_MAXWAIT : READ_WAIT)) card_in(st);
}

static void album_close(album_state *st)
{
	album_imm_close(st);
	tex_free(st);
	alb_lay_free(&st->lay);
	free(st->list);
	free(st->word);
	free(st->sel);
	model_free(st);
}

/* The one the page was opened for; false when the page is done with it */
static bool open_asked(album_state *st, const char *path, bool details)
{
	for (int i = 0; i < st->nlist; i++) {
		if (strcmp(album_at(st, i)->path, path)) continue;
		album_focus(st, i);
		if (!picture_open(st, details)) return false;
		/* Only This Game was asked for: the page is that */
		if (!st->only_asked) return false;
		st->only_asked = false;
		return true;
	}
	return true;
}

/* The album that the picture `path` is in, by itself: Only This Game, or its
 * folder of Pictures. B there leaves. */
static void open_whole(album_state *st, const char *path)
{
	int at = -1;

	for (int i = 0; i < st->n && at < 0; i++)
		if (!strcmp(st->it[i].path, path)) at = i;
	for (int i = 0; at >= 0 && i < st->nal; i++) {
		if ((st->al[i].kind != ALB_A_GAME && st->al[i].kind != ALB_A_FOLDER) || !alb_in_album(&st->al[i], &st->it[at])) continue;
		if (st->section == ALB_PHOTOS) {
			st->tab = ALBUM_TAB_ALBUMS;
			st->open = i;
			list_build(st, 0, 0);
		} else {
			open_from(st, i);
		}
		st->alone = true;
		return;
	}
}

typedef enum { ON_IT, ON_DETAILS, ON_ALBUM } page_on;
static mp4_exit page_run(app *a, alb_section s, const char *path, page_on on);

mp4_exit album_page(app *a, alb_section s) { return page_run(a, s, NULL, ON_IT); }
mp4_exit album_page_on(app *a, alb_section s, const char *path, bool details) { return page_run(a, s, path, details ? ON_DETAILS : ON_IT); }
mp4_exit album_page_whole(app *a, alb_section s, const char *path) { return page_run(a, s, path, ON_ALBUM); }

static mp4_exit page_run(app *a, alb_section s, const char *path, page_on on)
{
	void (*const was_page)(app *, void *) = g_base_page;
	void *const was_ctx = g_base_ctx;
	album_state *st = calloc(1, sizeof *st);
	unsigned opened = plat_now_ms();
	const unsigned gen = g_mp4_gen;
	bool drawn = false;
	mp4_exit how;

	if (!st) return MP4_BACK;
	album_open(st, a, s, false);
	/* Opened: what waits for Immich goes (nothing with none), and what
	 * went is held against the server, since the page says it is there. Its
	 * private network is wanted now, and not once the start is over. */
	immichd_hold(true);
	if (immichd_on() && immichd_by_mesh()) meshd_need();
	g_page = st;
	g_base_page = album_base;
	g_base_ctx = st;
	mp4_input_reset();
	while (!want_quit && a->running) {
		mp4_quicked quick;

		mp4_screen_poll();
		mp4_input(a);
		if (!a->running || mp4_display_changed(a)) { st->how = MP4_CLOSE; break; }
		if (a->in.quit_requested) { a->running = false; break; }
		if (usb_questions(a)) {
			plat_input_flush();
			memset(&a->in, 0, sizeof a->in);
			mp4_input_reset();
			continue;
		}
		if (a->in.pressed[IN_POWER] || idle_due(a)) { mp4_power(a); st->how = MP4_CLOSE; break; }
		quick = mp4_quick(a, &st->how);
		if (quick == MP4Q_LEAVE) break;
		if (quick == MP4Q_NOW) {
			const mp4_exit got = mp4_now_screen(a);

			if (got != MP4_BACK) { st->how = got; break; }
			mp4_input_reset();
			continue;
		}
		levels_keys(&a->in, BOOST_HIDE);
		if (st->rd && album_read_done(st->rd, 0)) card_in(st);
		mended_in(st);
		if (path && !st->rd) {
			const bool stays = on == ON_ALBUM || open_asked(st, path, on == ON_DETAILS);

			if (on == ON_ALBUM) open_whole(st, path);

			path = NULL;
			if (g_mp4_gone || !a->running) { st->how = MP4_CLOSE; break; }
			if (!stays && sheet_mp4_asks() == SHEET_ASKS_NOTHING) break;
			continue;
		}
		if (!album_keys(st)) break;
		if (g_mp4_gone || !a->running) { st->how = MP4_CLOSE; break; }

		texload_deliver(theme_index(), album_got, st);
		imm_pass(st);
		immichd_hold(false);
		tick_tint(a);
		tick_theme(a);
		album_draw(st);
#ifdef ZYPEROS_DESK
		album_desk_note(st);
#endif
		plat_draw_osd(a->r);
		plat_present();
		if (!drawn) {
			drawn = true;
			fprintf(stderr, "album: first frame %u ms\n", (unsigned)plat_now_ms() - opened);
		}
		ui_frame_rest(16);
	}
	g_base_page = was_page;
	g_base_ctx = was_ctx;
	how = st->how;
	{
		bool covers = st->covers_changed, known = !st->rd;
		int n = st->n, ndel = st->ndel;

		/* Play Game: MP4 closes, and the game's shelf is opened on it and it
		 * starts, as a pick from anywhere else is (mp4_front, pick_launch) */
		if (st->play_shelf >= 0 && a->running) {
			g_pick.shelf = st->play_shelf;
			g_pick.game = st->play_game;
			g_pick.hold_ms = 0;
			how = MP4_CLOSE;
		}
		if (st->rd) album_read_drop(st->rd);
		st->rd = NULL;
		g_page = NULL;
		album_close(st);
		free(st);
		/* The shelves' cards were made from the covers there were */
		if (covers) {
			free_all_textures(a);
			snapshelf_media_changed();
		}
		/* What the page knows of the card, which is not read for it again */
		if (known && a->running) {
			shelf_album_counted(n, ndel);
		}
	}
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	mp4_input_reset();
	/* The library read again while the page was up */
	return how == MP4_BACK && gen != g_mp4_gen ? MP4_REBUILT : how;
}

/* ---- a shot ------------------------------------------------------------- */

const char *shot_album;

void album_shot(app *a)
{
	static album_state st;
	static bool made;
	const char *name = shot_album;

	if (!made) {
		made = true;
		album_open(&st, a, !strncmp(name, "photos", 6) || !strcmp(name, "viewer-photo") || !strcmp(name, "viewer-broken") ||
		                   (shot_immich && !strncmp(shot_immich, "tab-", 4)) ? ALB_PHOTOS : ALB_CAPTURES, true);
		/* What the page read, for the checks that run a shot of it */
		fprintf(stderr, "album: %d pictures, first [%s] second [%s]\n", st.n, st.n > 0 ? st.it[0].path : "",
		        st.n > 1 ? st.it[1].path : "");
		/* delete-now: X on the first picture, as the page does it */
		if (!strcmp(name, "delete-now") && st.n > 0) {
			char was[256];

			snprintf(was, sizeof was, "%s", st.it[0].path);
			if (alb_delete(db_lib(), P_CARD, &st.it[0], album_now() / 86400)) fprintf(stderr, "album: deleted [%s]\n", was);
			album_left(&st, 0, true);
		}
		if (shot_immich && !strncmp(shot_immich, "tab-", 4)) {
			/* --immich tab-...: with --album, the tab, an album of it, or the viewer */
			if (strncmp(shot_immich, "tab-library", 11)) {
				album_imm_shot(&st, shot_immich);
				st.tab = ALBUM_TAB_IMMICH;
				albums_build(&st);
				if (strcmp(name, "immich")) st.open = strstr(shot_immich, "album") ? 2 : 0;
				list_build(&st, 0, 0);
			}
		} else if (!strcmp(name, "photos-albums")) {
			st.tab = ALBUM_TAB_ALBUMS;
			list_build(&st, 0, 0);
		} else if (!strcmp(name, "photos-open") || !strcmp(name, "photos-empty")) {
			/* A folder of Pictures, and Favorites with none */
			st.tab = ALBUM_TAB_ALBUMS;
			st.open = name[7] == 'o' && st.nal > 2 ? 1 : 0;
			list_build(&st, 0, 0);
		} else if (!strcmp(name, "photos-pictures")) {
			st.tab = ALBUM_TAB_PICS;
			list_build(&st, 0, 0);
		} else if (!strcmp(name, "shots") || !strcmp(name, "clips") || !strcmp(name, "sort-by-clips")) {
			st.tab = name[1] == 'h' ? ALBUM_TAB_SHOTS : ALBUM_TAB_CLIPS;
			list_build(&st, 0, 0);
		} else if (!strcmp(name, "open")) {
			for (int i = 0; i < st.nlist; i++)
				if (alb_of_game(album_at(&st, i)) && album_at(&st, i)->owner >= 0) { only_game(&st, i); break; }
		} else if (!strcmp(name, "deleted") || !strcmp(name, "deleted-empty") || !strcmp(name, "forever-ask") || !strcmp(name, "sheet-deleted")) {
			/* The newest capture deleted, for the album to have one */
			if (strcmp(name, "deleted-empty") && st.nlist > 0) {
				alb_delete(NULL, P_CARD, album_at(&st, 0), album_now() / 86400 - 4);
				album_left(&st, 0, true);
			}
			open_from(&st, st.nal - 1);
		} else if (!strcmp(name, "empty")) {
			open_from(&st, 0);            /* Favorites, with none */
		} else if (!strncmp(name, "by-", 3)) {
			/* The page in each of its orders */
			static const char *const BY[ALB_SORTS] = { "newest", "oldest", "game", "system", "largest", "type" };

			for (int i = 0; i < ALB_SORTS; i++)
				if (!strcmp(name + 3, BY[i])) st.sort = (alb_sort)i;
			if (st.sort == ALB_S_TYPE) st.tab = ALBUM_TAB_CLIPS;
			list_build(&st, 0, 0);
		} else if (!strcmp(name, "several") || !strcmp(name, "several-all") || !strcmp(name, "several-details")) {
			pick_start(&st);
			for (int i = 0; i < st.nlist && i < 5; i += 2) pick_set(&st, i, true);
			st.pick_at = 0;
			/* START there takes all of them off again */
			if (!strcmp(name, "several-all")) for (int i = 0; i < st.nlist; i++) pick_set(&st, i, true);
		} else if (!strncmp(name, "zoom-", 5)) {
			/* All at each of its zooms */
			zoom_to(&st, atoi(name + 5) % ALB_ZOOMS);
			st.zoom_at = 0;
		} else if (!strcmp(name, "reading")) {
			/* Before the card is read, long enough for its line */
			model_free(&st);
			list_build(&st, 0, 0);
			st.rd = album_read_start(a);
			st.rd_at = anim_now() - READ_SAID;
		} else if (!strcmp(name, "library-scrolled")) {
			list_build(&st, st.lay.n - 1, 0);
		}
	}
	if (!strncmp(name, "slideshow", 9)) {
		album_show_shot(&st, name + 9);
		return;
	}
	if (!strncmp(name, "viewer", 6) || !strncmp(name, "sheet", 5)) {
		album_view_shot(&st, name);
		return;
	}
	album_draw(&st);
	if (strstr(name, "-ask")) ui_fit_frame();   /* the question covers the page's words (the host's fit check) */
	if (!strcmp(name, "menu") || !strcmp(name, "photos-menu")) {
		page_menu(&st);
	} else if (!strcmp(name, "sort-by") || !strcmp(name, "sort-by-clips")) {
		sort_menu(&st);
	} else if (!strcmp(name, "several-details")) {
		several_menu(&st);
	} else if (!strcmp(name, "shortcuts") || !strcmp(name, "shortcut-wait")) {
		album_keys_shot(a, !strcmp(name, "shortcut-wait"));
	} else if (!strcmp(name, "forever-ask")) {
		/* X in Recently Deleted: the one question Album asks */
		confirm_preview(a, CQ_ALBUM_FOREVER, T(S_ALBUM_FOREVER_ASK));
	} else if (!strcmp(name, "full-ask")) {
		/* ...but for Delete on a card with no room left */
		confirm_preview(a, CQ_ALBUM_FULL, T(S_ALBUM_FULL_ASK));
	} else if (!strcmp(name, "lost-ask")) {
		/* ...and for a recording that could not be made whole */
		confirm_preview(a, CQ_ALBUM_FOREVER, T(S_ALBUM_BROKEN_ASK));
	} else if (!strcmp(name, "several-ask")) {
		/* ...and for all that Select Several has */
		char s[320];

		snprintf(s, sizeof s, TN(S_ALBUM_N_FOREVER_ASK, 12), 12);
		confirm_preview(a, CQ_ALBUM_FOREVER, s);
	}
}

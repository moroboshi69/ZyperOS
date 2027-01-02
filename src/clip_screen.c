/* SPDX-License-Identifier: GPL-3.0-only */
#include "clip_screen.h"
#include "clipkeep.h"
#include "confirmq.h"
#include "hometoast.h"
#include "bgm.h"
#include "cliptrim.h"

#include "../diatom/src/clipfile.h"
#include "album_screen.h"
#include "album_immich.h"
#include "atomic.h"
#include "aout_route.h"
#include "device/desk.h"
#include "ds/bottom_menu.h"
#include "farvid.h"
#include "i18n.h"
#include "immichd.h"
#include "immichvid.h"
#include "ingame_screen.h"
#include "keyboard.h"
#include "launch_screen.h"
#include "levels.h"
#include "mp4c.h"
#include "menukeys_screen.h"
#include "music_screen.h"
#include "mp4video.h"
#include "shots_screen.h"
#include "recproto.h"
#include "safemove.h"
#include "panel.h"
#include "platform.h"
#include "private.h"
#include "theme.h"
#include "share_screen.h"
#include "shotname.h"
#include "ui.h"
#include "uisound.h"
#include "video_player.h"
#include "vidstill.h"
#include "zyperdraw.h"

#include <SDL_image.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CLIP_NAME_MOST 64

/* What was saved while a clip is open, for Album's list after it */
static struct {
	bool open;
	char (*rel)[600];
	int n, cap;
} g_saved;

void clip_saved(const char *path)
{
	const size_t card = strlen(P_CARD);

	if (!g_saved.open || strncmp(path, P_CARD, card) || path[card] != '/') return;
	if (g_saved.n == g_saved.cap) {
		const int cap = g_saved.cap ? g_saved.cap * 2 : 8;
		void *more = realloc(g_saved.rel, (size_t)cap * sizeof *g_saved.rel);

		if (!more) return;
		g_saved.rel = more;
		g_saved.cap = cap;
	}
	snprintf(g_saved.rel[g_saved.n++], sizeof *g_saved.rel, "%s", path + card + 1);
}

/* ---- the menu over it ---------------------------------------------------- */

/* What its file is made into is a row down, in Save Options */
enum { ROW_HERE, ROW_SPEED, ROW_CUT, ROW_VHS, ROW_SAVE, ROW_SLEEP, ROWS };
enum { SAVE_FRAME, SAVE_VIDEO, SAVE_NAME, SAVES };

typedef struct {
	app *a;
	album_state *st;
	const alb_item *it;
	char path[1536];
	char name[192], facts[256];
	SDL_Texture *bg;           /* the paused frame */
	int sel, save;             /* the row in focus, in the menu and in Save Options */
	bool saving;               /* Save Options is up */
	double speed;
	bool video;                /* this handheld makes videos */
	bool picture;              /* it is a screenshot, and there is only the practice run's menu */
	int shelf;                 /* the game, and whether a save from here is one it can load */
	const game_entry *g;
	bool saves;
	unsigned at;
} clip_menu;

static int menu_rows(const clip_menu *m) { return m->saving ? SAVES : ROWS; }

static const char *row_word(const clip_menu *m, int row)
{
	static const str_id word[ROWS] = { S_ALBUM_CLIP_HERE, S_MP4_SPEED, S_ALBUM_LOOP_TRIM, S_SPEED_VHS, S_ALBUM_SAVE_OPTIONS, S_MP4_SLEEP };
	static const str_id save[SAVES] = { S_ALBUM_SAVE_FRAME, S_ALBUM_EXPORT_CLIP, S_ALBUM_RENAME_CLIP };

	return T(m->saving ? save[row] : word[row]);
}

static void clip_menu_draw(clip_menu *m, unsigned now)
{
	ds_bottom_row row[ROWS];
	key_hint key[3];
	ds_bottom_menu b = { .title = m->saving ? T(S_ALBUM_SAVE_OPTIONS) : m->name, .line = { m->facts }, .nlines = !m->saving, .row = row,
	                     .nrows = menu_rows(m), .sel = m->saving ? m->save : m->sel, .at = m->at, .key = key };
	char speed[16];

	vplay_speed_word(m->speed, speed, sizeof speed);
	for (int k = 0; k < b.nrows; k++)
		row[k] = (ds_bottom_row){ .word = row_word(m, k), .dead = m->saving && k == SAVE_VIDEO && !m->video };
	if (!m->saving) {
		row[ROW_SPEED].value = speed;
		row[ROW_VHS].value = album_vhs_word();
		row[ROW_SLEEP].value = music_sleep_text();
	}
	b.nkeys = album_menu_keys(key, HELP_CLIPS, &row[b.sel]);
	ds_bottom_menu_draw(m->a->r, &b, now);
}

/* The menu of a practice run, from a clip or from a picture */
enum { PLAYED_GO, PLAYED_SAVE, PLAYED_BACK, PLAYED_ROWS };

static const char *played_word(const clip_menu *m, int row)
{
	static const str_id word[PLAYED_ROWS] = { S_GAMEMENU_CONTINUE, S_GAMEMENU_SAVE, S_ALBUM_CLIP_BACK };

	return T(m->picture && row == PLAYED_BACK ? S_ALBUM_PICTURE_BACK : word[row]);
}

static void played_draw(clip_menu *m, unsigned now)
{
	ds_bottom_row row[PLAYED_ROWS];
	const ds_bottom_menu b = { .title = m->name, .line = { m->facts }, .nlines = 1, .row = row, .nrows = PLAYED_ROWS, .sel = m->sel, .at = m->at };

	for (int k = 0; k < PLAYED_ROWS; k++) row[k] = (ds_bottom_row){ .word = played_word(m, k), .dead = k == PLAYED_SAVE && !m->saves };
	ds_bottom_menu_draw(m->a->r, &b, now);
}

/* Under the keyboard: the paused frame alone */
static void menu_base(app *a, void *ctx) { paused_backdrop(a, ((clip_menu *)ctx)->bg, 0); }

/* What the clip's file says its name is, and that said anew */
static bool name_said(const clip_menu *m, char *name, size_t n)
{
	char meta[CLIP_META_MOST];
	FILE *f;

	*name = '\0';
	if (m->it->kind == ALB_VIDEO) {
		if (!(f = fopen(m->path, "rb"))) return false;
		(void)vidstill_name(f, name, n);
		fclose(f);
		return true;
	}
	if (!clip_meta(m->path, meta, sizeof meta)) return false;
	(void)clip_said(meta, "name", name, n);
	return true;
}

static bool name_say(const clip_menu *m, const char *name)
{
	char meta[CLIP_META_MOST];
	uint8_t *whole;
	size_t n = 0;
	FILE *f;
	bool ok = false;

	if (m->it->kind == ALB_VIDEO) return vidstill_rename(m->path, name);
	if (!clip_meta(m->path, meta, sizeof meta) || !clip_say(meta, sizeof meta, "name", name) || !(whole = clip_resaid(m->path, meta, &n))) return false;
	if ((f = atomic_open(m->path, 0644))) {
		if (fwrite(whole, 1, n, f) == n) ok = atomic_commit(f, m->path);
		else atomic_abort(f, m->path);
	}
	free(whole);
	return ok;
}

/* The clip's own name, typed: said in the file, whose name stays */
static void rename_clip(clip_menu *m)
{
	char name[CLIP_NAME_MOST] = "";

	if (!name_said(m, name, sizeof name)) { uisound_play(DS_SOUND_DENY); return; }
	kb_capital_next();
	if (!name[0]) kb_placeholder_next(m->name);
	if (keyboard_prompt(m->a, T(S_ALBUM_RENAME_CLIP), name, sizeof name) != KB_ACCEPT) return;
	if (!name_say(m, name)) {
		fprintf(stderr, "clip: %s could not be named\n", m->path);
		result_message(m->a, T(S_ALBUM_RENAME_CLIP), T(S_ALBUM_CLIP_NOT_SAVED));
		return;
	}
	album_words(m->st, m->it, m->name, sizeof m->name, m->facts, sizeof m->facts);
}

static void renamed(void *ctx) { rename_clip(ctx); }

/* The game played on from a clip or a picture paused by MENU (PAUSED
 * for=played). It is a practice run: what is kept of it is what Save puts in a
 * slot, on the game's own Save screen. */
static void played_over(clip_menu *m)
{
	app *a = m->a;
	bool on = true, back = false;

	m->bg = load_paused(a->r);
	m->sel = 0;
	m->at = anim_now();
	uisound_play(DS_SOUND_ACCEPT);
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	while (on && !want_quit && a->running) {
		in_state *in = &a->in;
		int ud;

		plat_input_poll(in);
		mp4_poll();
		aout_apply(false);
		if (in->quit_requested) { a->running = false; break; }
		if (plat_display_changed()) break;
		if (in->pressed[IN_POWER] || idle_due(a)) { game_power_off(a); break; }
		levels_keys(in, BOOST_HIDE);
		ud = in_repeat_axis(in, IN_UP, IN_DOWN);
		if (ud) {
			const int to = (m->sel + ud + PLAYED_ROWS) % PLAYED_ROWS;

			step_sound(a, in->pressed[IN_UP] || in->held[IN_UP] ? IN_UP : IN_DOWN, m->sel, to);
			m->sel = to;
		} else if (in->pressed[IN_ACCEPT]) {
			uisound_play(DS_SOUND_ACCEPT);
			back = m->sel == PLAYED_BACK;
			if (m->sel != PLAYED_SAVE) on = false;
			else if (!m->saves) result_message(a, T(S_GAMEMENU_SAVE), T(S_ALBUM_PLAYED_NO_SAVE));
			else if (game_slot_save(a, m->bg, m->shelf, m->g)) on = false;
		} else if (in->pressed[IN_BACK] || in->pressed[IN_MENU]) {
			uisound_play(DS_SOUND_BACK);
			on = false;
		}
		if (plat_run_power_pressed()) break;
		tick_theme(a);
		paused_backdrop(a, m->bg, 0);
		played_draw(m, anim_now());
#ifdef ZYPEROS_DESK
		desk_note_focus("Played", m->sel, played_word(m, m->sel));
#endif
		panel_leave_draw(a, 0);
		plat_draw_osd(a->r);
		plat_present();
		ui_frame_rest(16);
	}
	if (plat_run_power_pressed()) {
		/* STOP is said (game_power_off) */
	} else if (want_quit || !a->running) {
		plat_resident_line("STOP");
	} else {
		/* A picture is Album's to show */
		if (back) plat_resident_line(m->picture ? "STOP" : "SETCLIP\tdo=back");
		game_go_on(a, m->bg);
	}
	if (m->bg) SDL_DestroyTexture(m->bg);
	m->bg = NULL;
}

static bool row_turns(const clip_menu *m) { return !m->saving && (m->sel == ROW_SPEED || m->sel == ROW_VHS || m->sel == ROW_SLEEP); }

/* The Sleep Timer over a clip: it stands, and the handheld sleeps as it does
 * over any that is left standing */
static void stand(void) { plat_resident_line("SETCLIP\tdo=stand"); }

/* Diatom paused the clip for it (PAUSED for=clip), or for Help (for=help). What
 * is picked is said before the clip goes on, and done then. */
static void menu_over(app *a, void *ctx)
{
	clip_menu *m = ctx;
	void (*was_page)(app *, void *) = g_base_page;
	void *was_ctx = g_base_ctx;
	const char *ask = NULL;
	const bool help_alone = !strcmp(plat_resident_paused_for(), "help");
	bool on = true, helping = help_alone;
	help h;

	/* Played on from, it is a game, and its menu Album's */
	album_vhs_at(strcmp(plat_resident_paused_for(), "played") ? ALBUM_VHS_OVER : ALBUM_VHS_PAGE);
	if (!strcmp(plat_resident_paused_for(), "played")) { played_over(m); return; }

	m->bg = load_paused(a->r);
	m->speed = plat_resident_clip_speed() / 100.0;
	m->sel = m->save = 0;
	m->saving = false;
	m->at = anim_now();
	g_base_page = menu_base;
	g_base_ctx = m;
	uisound_play(DS_SOUND_ACCEPT);
	if (helping) help_open(&h, HELP_CLIPS, NULL);
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	while (on && !want_quit && a->running) {
		in_state *in = &a->in;
		int *const sel = m->saving ? &m->save : &m->sel;
		int ud, side;

		plat_input_poll(in);
		mp4_poll();
		aout_apply(false);
		if (in->quit_requested) { a->running = false; break; }
		if (plat_display_changed()) break;
		if (in->pressed[IN_POWER] || idle_due(a)) { game_power_off(a); break; }
		levels_keys(in, BOOST_HIDE);
		ud = in_repeat_axis(in, IN_UP, IN_DOWN);
		side = (in->pressed[IN_RIGHT] != 0) - (in->pressed[IN_LEFT] != 0);
		if (helping) {
			if (!h.out_at) (void)help_keys(&h, a);
			if (help_gone(&h)) {
				helping = false;
				help_free();
				if (help_alone) break;
			}
		} else if (ud) {
			const int n = menu_rows(m), to = (*sel + ud + n) % n;

			step_sound(a, in->pressed[IN_UP] || in->held[IN_UP] ? IN_UP : IN_DOWN, *sel, to);
			*sel = to;
		} else if (row_turns(m) && (side || in->pressed[IN_ACCEPT])) {
			const int d = side ? side : 1;

			switch (m->sel) {
			case ROW_SPEED: m->speed = vplay_speed_after(m->speed, d); break;
			case ROW_VHS:   album_vhs_turn(d); break;
			case ROW_SLEEP:
				music_sleep_turn(d);
				/* The end of a clip is seconds away */
				if (music_sleep_at_end()) music_sleep_turn(d);
				break;
			}
			step_sound(a, side < 0 ? IN_LEFT : IN_RIGHT, 0, 1);
		} else if (in->pressed[IN_ACCEPT]) {
			if (m->saving && m->save == SAVE_VIDEO && !m->video) { uisound_play(DS_SOUND_DENY); }
			else {
				uisound_play(DS_SOUND_ACCEPT);
				if (m->saving && m->save == SAVE_NAME) rename_clip(m);
				else if (m->saving) ask = m->save == SAVE_FRAME ? "frame" : "video";
				else if (m->sel == ROW_SAVE) m->saving = true, m->save = 0;
				else ask = m->sel == ROW_HERE ? "here" : "cut";
				on = !ask;
			}
		} else if (in->pressed[IN_Y]) {
			const char *word = row_word(m, *sel);

			if (!help_has(HELP_CLIPS, word)) {
				uisound_play(DS_SOUND_DENY);
			} else {
				uisound_play(DS_SOUND_ACCEPT);
				help_open(&h, HELP_CLIPS, word);
				helping = true;
			}
		} else if (in->pressed[IN_BACK] && m->saving) {
			uisound_play(DS_SOUND_BACK);
			m->saving = false;
		} else if (in->pressed[IN_BACK] || in->pressed[IN_X] || in->pressed[IN_MENU]) {
			uisound_play(DS_SOUND_BACK);
			on = false;
		}
		if (plat_run_power_pressed()) break;
		tick_theme(a);
		paused_backdrop(a, m->bg, 0);
		if (!help_alone) clip_menu_draw(m, anim_now());
		if (helping) help_draw(&h, a);
#ifdef ZYPEROS_DESK
		if (!helping) desk_note_focus(m->saving ? "Save Options" : "Clip", *sel, row_word(m, *sel));
#endif
		panel_leave_draw(a, 0);
		plat_draw_osd(a->r);
		plat_present();
		ui_frame_rest(16);
	}
	if (helping) help_free();
	g_base_page = was_page;
	g_base_ctx = was_ctx;
	if (plat_run_power_pressed()) {
		/* STOP is said (game_power_off) */
	} else if (want_quit || !a->running) {
		plat_resident_line("STOP");
	} else {
		if (!help_alone) {
			plat_resident_line("SETCLIP\tdo=speed\tclipto=%d", (int)lround(m->speed * 100));
			plat_resident_line("SETCLIP\tdo=vhs\tclipto=%d", album_vhs() != ALBUM_VHS_OFF);
		}
		if (ask) plat_resident_line("SETCLIP\tdo=%s", ask);
		game_go_on(a, m->bg);
	}
	if (m->bg) SDL_DestroyTexture(m->bg);
	m->bg = NULL;
}

/* ---- opened from Album --------------------------------------------------- */

bool clip_plays(const album_state *st, int i)
{
	const alb_item *it;

	if (st->list_imm) return album_imm_ms(st, i) > 0;
	it = album_at(st, i);
	return it->kind == ALB_CLIP ? !st->list_del : it->kind == ALB_VIDEO && !it->lost;
}

/* The one that plays beside place `at`, on the side `d`; -1 for none */
static int beside(const album_state *st, int at, int d)
{
	for (int i = at + d; i >= 0 && i < st->nlist; i += d)
		if (clip_plays(st, i)) return i;
	return -1;
}

/* A new file beside the clip `it`, of its game and this moment, the first second
 * from now that no other has; `end` its kind's. False for a name that says no game. */
static bool beside_now(const alb_item *it, const char *end, char *path, size_t n)
{
	const char *base = strrchr(it->path, '/');
	const time_t t = time(NULL);
	struct tm tm;
	char game[256], name[320];
	long was, when;

	localtime_r(&t, &tm);
	when = shot_secs(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
	if (!base || when < 0 || !shot_parse(base + 1, game, sizeof game, &was)) return false;
	do {
		if (!shot_file_name(game, when++, name, sizeof name)) return false;
		/* A video's, where shot_file_name gives a picture's */
		memcpy(name + strlen(name) - 3, end, 3);
		if (snprintf(path, n, "%s/%.*s/%s", P_CARD, (int)(base - it->path), it->path, name) >= (int)n) return false;
	} while (recp_taken(path));
	return true;
}

static void said_saved(bool ok, str_id saved, str_id not_saved, const char *path)
{
	const char *rel = ok ? path + strlen(P_CARD) + 1 : "", *base = strrchr(rel, '/');
	char folder[600];

	if (!ok) uisound_play(DS_SOUND_DENY);
	/* The folder's name under it, as for one the hotkey takes */
	snprintf(folder, sizeof folder, "%.*s", (int)(base ? base - rel : 0), rel);
	mk_note(ok ? TOAST_PLAIN : TOAST_FAILED, T(ok ? saved : not_saved), ok ? folder : T(S_ALBUM_CHECK_CARD), ok ? path : NULL);
}

/* Save This Frame of a recording: the picture that is out, as a screenshot */
static void frame_saved(void *ctx)
{
	const clip_menu *m = ctx;
	const mu_now *mn = mp4c_now();
	const int w = mn->vw, h = mn->vh;
	char path[1536], tmp[1600];
	SDL_Surface *s;
	bool ok = false;

	if (w > 0 && h > 0 && beside_now(m->it, "png", path, sizeof path) &&
	    (s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_XRGB8888))) {
		mp4v_pixels(s->pixels, w, h, &(SDL_Rect){ 0, 0, w, h }, &(SDL_Rect){ 0, 0, w, h });
		snprintf(tmp, sizeof tmp, "%s.tmp", path);
		ok = IMG_SavePNG(s, tmp) == 0 && safe_rename(tmp, path) != SAFEMOVE_NOT;
		if (!ok) unlink(tmp);
		SDL_FreeSurface(s);
	}
	if (ok) clip_saved(path);
	said_saved(ok, S_HOTKEYS_SHOT_SAVED, S_ALBUM_FRAME_NOT_SAVED, path);
}

/* The part of a recording that Trim was set to, a clip of its own
 * (cliptrim.h); clip_trimmed says how it went */
static void trimmed(void *ctx, double from, double to)
{
	const clip_menu *m = ctx;
	char path[1536], bin[1024];

	snprintf(bin, sizeof bin, "%s/zyrec", P_ROOT);
	if (!beside_now(m->it, "mp4", path, sizeof path) || !clip_trim_go(bin, m->path, from, to, path))
		said_saved(false, S_ALBUM_CLIP_SAVED, S_ALBUM_CLIP_NOT_SAVED, NULL);
}

/* The clips trimmed since Album last took them in */
static struct { char rel[4][600]; int n; } g_trimmed;

void clip_trimmed(void)
{
	char path[1536];
	const int is = clip_trim_look(path, sizeof path);

	if (!is) return;
	fprintf(stderr, "clip: %s: %s\n", path, is > 0 ? "trimmed" : "not trimmed");
	if (is > 0) {
		if (g_trimmed.n < 4) snprintf(g_trimmed.rel[g_trimmed.n++], sizeof *g_trimmed.rel, "%s", path + strlen(P_CARD) + 1);
		shots_taken();
	}
	said_saved(is > 0, S_ALBUM_CLIP_SAVED, S_ALBUM_CLIP_NOT_SAVED, path);
	redraw_now();
}

void clip_trimmed_in(album_state *st)
{
	for (int i = 0; i < g_trimmed.n; i++) album_new_in(st, g_trimmed.rel[i]);
	g_trimmed.n = 0;
}

/* A video of the Immich server's, whose transfer begins anew at each call */
static bool immich_open(void *ctx, char *path, size_t n)
{
	return immvid_open(((const clip_menu *)ctx)->it->path + strlen(ALB_IMMICH_PATH), path, n);
}

static const char *immich_stalled(void) { return immichd_network() ? "Immich" : album_imm_reason(); }

/* A recording of the card's, a deleted one's too, or a video of the server's,
 * as MP4's player has it. Deleted, or not the card's, it is only looked at.
 * `far` and `m` are its own for as long as it is open. */
static vplay_side video_of(clip_menu *m, vplay_far *far, int at, bool prev, bool next)
{
	const album_state *st = m->st;
	const bool card = !st->list_imm && !st->list_del;

	*far = (vplay_far){ .who = "Immich", .len = m->it->ms / 1000.0, .open = immich_open,
	                    .close = farvid_close, .stalled = immich_stalled };
	return (vplay_side){
		.path = m->path + strlen(P_CARD) + 1, .name = m->name, .facts = m->facts,
		.far = st->list_imm ? far : NULL,
		.clip = !strncmp(m->it->path, SHOT_DIR "/", sizeof SHOT_DIR),
		.secret = alb_from_immich(m->it),
		.still = st->view.t && st->view_for == at ? st->view.t : at < st->ntex ? st->tex[at].t : NULL,
		.prev = prev, .next = next,
		.frame = card ? frame_saved : NULL, .trim = card && m->video ? trimmed : NULL,
		.rename = card ? renamed : NULL, .ctx = m,
	};
}

int clip_open(album_state *st, int at)
{
	app *a = st->a;
	char here[256], bin[1024];
	clip_end end = CLIP_END_NOT;

	g_saved.open = true;
	g_saved.n = 0;
	snprintf(bin, sizeof bin, "%s/zyrec", P_ROOT);
	for (;;) {
		const alb_item one = *album_at(st, at);
		clip_menu m = { .a = a, .st = st, .it = &one, .video = access(bin, X_OK) == 0 };
		char meta[CLIP_META_MOST], file[64], why[320] = "", root[1024];
		const int prev = beside(st, at, -1), next = beside(st, at, 1);
		int shelf, game;

		album_path(&one, m.path, sizeof m.path);
		album_words(st, &one, m.name, sizeof m.name, m.facts, sizeof m.facts);
		if (one.kind == ALB_VIDEO) {
			static const clip_end ENDS[] = { [VSIDE_BACK] = CLIP_END_BACK, [VSIDE_PREV] = CLIP_END_PREV,
			                                 [VSIDE_NEXT] = CLIP_END_NEXT, [VSIDE_AWAY] = CLIP_END_AWAY };
			vplay_far far;
			const vplay_side s = video_of(&m, &far, at, prev >= 0, next >= 0);

			end = ENDS[vplay_side_open(a, &s)];
		/* As a game's start: File Transfer and Share Games' games first */
		} else if (!xs_before_game(a) || !share_before_game(a)) {
			end = CLIP_END_BACK;
		} else if (!album_game_of(st, &one, &shelf, &game)) {
			snprintf(why, sizeof why, "%s", T(S_ALBUM_CLIP_NO_GAME));
			end = CLIP_END_NOT;
		} else if (!clip_meta(m.path, meta, sizeof meta) || !clip_said(meta, "file", file, sizeof file) || strchr(file, '/')) {
			snprintf(why, sizeof why, "%s", T(S_ALBUM_CLIP_BROKEN));
			end = CLIP_END_NOT;
		} else {
			music_sleep_for(stand);
			m.shelf = shelf;
			m.g = &sys_games(&a->view[shelf])->items[game];
			m.saves = !strcmp(file, a->sys.systems[shelf].core) && !clipkeep_for(m.path, root, sizeof root);
			end = launch_clip(a, shelf, m.g, m.path, false, NULL, m.name, file,
			                  (prev >= 0 ? 1 : 0) | (next >= 0 ? 2 : 0), menu_over, &m, why, sizeof why);
			music_sleep_for(NULL);
		}
		album_vhs_at(ALBUM_VHS_PAGE);
		redraw_now();
		if (end == CLIP_END_NOT) {
			uisound_play(DS_SOUND_DENY);
			result_message(a, m.name, why);
		}
		if (end != CLIP_END_PREV && end != CLIP_END_NEXT) break;
		at = end == CLIP_END_PREV ? prev : next;
		album_focus(st, at);
	}
	g_saved.open = false;
	if (end == CLIP_END_AWAY) return at;
	snprintf(here, sizeof here, "%s", album_at(st, at)->path);
	for (int i = 0; i < g_saved.n; i++) album_new_in(st, g_saved.rel[i]);
	for (int i = 0; i < st->nlist; i++)
		if (!strcmp(album_at(st, i)->path, here)) at = i;
	album_focus(st, at);
	return at;
}

bool clip_moment(const alb_item *it)
{
	char path[1536], meta[CLIP_META_MOST];

	if (it->kind != ALB_SHOT || it->lost) return false;
	album_path(it, path, sizeof path);
	return clip_meta(path, meta, sizeof meta);
}

bool clip_moment_shape(const alb_item *it, double *aspect)
{
	char path[1536], meta[CLIP_META_MOST], v[24];

	album_path(it, path, sizeof path);
	if (!clip_meta(path, meta, sizeof meta) || !clip_said(meta, "aspect", v, sizeof v)) return false;
	*aspect = strtod(v, NULL);
	return true;
}

bool clip_play_picture(album_state *st, int at, int shelf, int game)
{
	app *a = st->a;
	const alb_item one = *album_at(st, at);
	clip_menu m = { .a = a, .st = st, .it = &one, .picture = true, .shelf = shelf, .g = &sys_games(&a->view[shelf])->items[game] };
	char meta[CLIP_META_MOST], file[64], why[320] = "", root[1024];
	clip_end end = CLIP_END_NOT;

	album_path(&one, m.path, sizeof m.path);
	album_words(st, &one, m.name, sizeof m.name, m.facts, sizeof m.facts);
	g_saved.open = true;
	g_saved.n = 0;
	/* As a game's start: File Transfer and Share Games' games first */
	if (!xs_before_game(a) || !share_before_game(a)) {
		end = CLIP_END_BACK;
	} else if (!clip_meta(m.path, meta, sizeof meta) || !clip_said(meta, "file", file, sizeof file) || strchr(file, '/')) {
		snprintf(why, sizeof why, "%s", T(S_ALBUM_PICTURE_BROKEN));
	} else {
		m.saves = !strcmp(file, a->sys.systems[shelf].core) && !clipkeep_for(m.path, root, sizeof root);
		end = launch_clip(a, shelf, m.g, m.path, true, NULL, m.name, file, 0, menu_over, &m, why, sizeof why);
	}
	album_vhs_at(ALBUM_VHS_PAGE);
	redraw_now();
	if (end == CLIP_END_NOT) {
		uisound_play(DS_SOUND_DENY);
		result_message(a, m.name, why);
	}
	g_saved.open = false;
	if (end == CLIP_END_AWAY) return false;
	for (int i = 0; i < g_saved.n; i++) album_new_in(st, g_saved.rel[i]);
	return true;
}

/* ---- those that only a kept emulator plays --------------------------------- */

static void no_menu(app *a, void *ctx)
{
	(void)ctx;
	game_go_on(a, NULL);
}

/* A video of each clip there is that an emulator of before plays, one after
 * another, until B. Diatom says which it is at, over the clip itself. */
static void kept_videos(album_state *st)
{
	app *a = st->a;
	char (*path)[1536] = NULL, root[1024], said[128];
	int n = 0, made = 0, at = 0;
	clip_end end = CLIP_END_NEXT;

	for (int i = 0; i < st->n; i++)
		if (st->it[i].kind == ALB_CLIP) n++;
	if (!n || !(path = calloc((size_t)n, sizeof *path))) return;
	n = 0;
	for (int i = 0; i < st->n; i++) {
		if (st->it[i].kind != ALB_CLIP) continue;
		album_path(&st->it[i], path[n], sizeof path[n]);
		if (clipkeep_for(path[n], root, sizeof root)) n++;
	}
	g_saved.open = true;
	g_saved.n = 0;
	if (!xs_before_game(a) || !share_before_game(a)) n = 0;
	for (at = 0; at < n && end != CLIP_END_BACK && end != CLIP_END_AWAY && a->running && !want_quit; at++) {
		char meta[CLIP_META_MOST], file[64], name[192], facts[256], each[16], why[320];
		int shelf, game, i = 0;

		while (i < st->n && strcmp(path[at] + strlen(P_CARD) + 1, st->it[i].path)) i++;
		if (i == st->n || !album_game_of(st, &st->it[i], &shelf, &game) || !clip_meta(path[at], meta, sizeof meta) ||
		    !clip_said(meta, "file", file, sizeof file))
			continue;
		album_words(st, &st->it[i], name, sizeof name, facts, sizeof facts);
		snprintf(each, sizeof each, "%d/%d", at + 1, n);
		end = launch_clip(a, shelf, &sys_games(&a->view[shelf])->items[game], path[at], false, each, name, file, 0, no_menu, NULL, why, sizeof why);
		if (end == CLIP_END_NEXT) made++;
	}
	bgm_hold(BGM_HOLD_GAME, false);
	free(path);
	g_saved.open = false;
	album_vhs_at(ALBUM_VHS_PAGE);
	redraw_now();
	if (end == CLIP_END_AWAY || !a->running) return;
	for (int i = 0; i < g_saved.n; i++) album_new_in(st, g_saved.rel[i]);
	if (made) uisound_play(DS_SOUND_ACCEPT);
	else uisound_play(DS_SOUND_DENY);
	snprintf(said, sizeof said, TN(S_ALBUM_KEPT_MADE, made), made);
	hometoast_say(TOASTART_CAMERA, made == n ? TOAST_DONE : TOAST_WARNING, said, true);
}

void clip_kept_said(album_state *st)
{
	const int clips = clipkeep_news();
	char bin[1024], s[512];

	if (!clips) return;
	clipkeep_told();
	snprintf(bin, sizeof bin, "%s/zyrec", P_ROOT);
	if (access(bin, X_OK) == 0) {
		cq_text(CQ_ALBUM_KEPT, s, sizeof s, clips);
		if (confirm_ask(st->a, CQ_ALBUM_KEPT, s) && st->a->running) kept_videos(st);
	} else {
		snprintf(s, sizeof s, TN(S_ALBUM_KEPT_ASK, clips), clips);
		result_message(st->a, T(S_ALBUM_KEPT_HEADING), s);
	}
}

void clip_menu_shot(album_state *st, int at, bool played, bool saving)
{
	const alb_item *it = album_at(st, at);
	clip_menu m = { .a = st->a, .st = st, .it = it, .video = true, .speed = 1.0, .saving = saving, .saves = true, .picture = it->kind == ALB_SHOT };

	album_words(st, it, m.name, sizeof m.name, m.facts, sizeof m.facts);
	if (played) played_draw(&m, anim_now());
	else clip_menu_draw(&m, anim_now());
}

void clip_video_shot(album_state *st, int at, const char *what)
{
	const alb_item one = *album_at(st, at);
	clip_menu m = { .a = st->a, .st = st, .it = &one, .video = true };
	vplay_far far;
	vplay_side s;

	album_path(&one, m.path, sizeof m.path);
	album_words(st, &one, m.name, sizeof m.name, m.facts, sizeof m.facts);
	s = video_of(&m, &far, at, beside(st, at, -1) >= 0, beside(st, at, 1) >= 0);
	vplay_side_shot(st->a, &s, what);
}

void clip_said_shot(album_state *st, int at, int k)
{
	static const str_id WHY[] = { S_ALBUM_CLIP_NO_GAME, S_ALBUM_CLIP_VERSION, S_ALBUM_CLIP_SAVES, S_ALBUM_CLIP_BROKEN,
	                              S_ALBUM_PICTURE_VERSION, S_ALBUM_PICTURE_BROKEN, S_ALBUM_PLAYED_NO_SAVE };
	char name[192], facts[256], s[512];

	if (k < 0 || k > (int)(sizeof WHY / sizeof *WHY)) return;
	if (k == (int)(sizeof WHY / sizeof *WHY)) {       /* an update left clips with an old emulator */
		cq_text(CQ_ALBUM_KEPT, s, sizeof s, 12);
		ui_fit_frame();   /* the question covers the page's words (the host's fit check) */
		confirm_preview(st->a, CQ_ALBUM_KEPT, s);
		return;
	}
	album_words(st, album_at(st, at), name, sizeof name, facts, sizeof facts);
	result_preview(st->a, WHY[k] == S_ALBUM_PLAYED_NO_SAVE ? T(S_GAMEMENU_SAVE) : name, T(WHY[k]));
}

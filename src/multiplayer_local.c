/* SPDX-License-Identifier: GPL-3.0-only */
/* A fresh match, on this handheld or with another one. The resident owns the
 * screen between RESUME and PAUSED/EXIT. No path from a single-player session
 * is reused. */
#include "multiplayer_local.h"
#include "multiplayer_screen.h"
#include "zypernet/n64.h"
#include "aout_route.h"
#include "bgm.h"
#include "card2_shelf.h"
#include "ctl_channel.h"
#include "dlq.h"
#include "levels.h"
#include "link_screen.h"
#include "game_menu.h"
#include "lidrun.h"
#include "mp4c.h"
#include "osdbar.h"
#include "panel.h"
#include "platform.h"
#include "zypernet/launcher/device.h"
#include "rmtree.h"
#include "uisound.h"
#include "zyperdraw.h"
#ifdef ZYPEROS_DESK
#include "device/desk.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void clear_input(app *a)
{
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
}

/* The game owns its own wireless lobby. Wait for the first visible
 * frame and a free overlay. Keep the request here, not in the queue,
 * so stopping behind an alert cannot leak a tip into the next game. */
static bool radio_tip;

void multiplayer_local_tick(void)
{
	if (!radio_tip || !g_ctl_game.on || g_ctl_game.paused || g_ctl_game.stopping ||
	    plat_resident_stop_asked() || !plat_resident_has_picture()) return;
	if (g_nq.n || (int32_t)(plat_now_ms() - g_nq.busy_until) < 0) return;
	radio_tip = false;
	notice_queue_art(NQ_SET, 4000, TOASTART_WIFI_3, TOAST_PLAIN,
	                 T(S_MULTIPLAYER_ROW), T(S_MULTIPLAYER_RADIO_TIP));
}

/* No save, load or restart actions. A negative layout is a single
 * display. The DS's two notes can use the compact panel spacing. */
enum { DS_QUIT_ROW = 4 };

static void pause_panel(app *a, int selected, int layout, bool swap, bool stylus, float k)
{
	menu_row rows[DS_QUIT_ROW + 3];
	int n = 0;
	rows[n++] = (menu_row){ T(S_GAMEMENU_CONTINUE), NULL, true };
	if (layout >= 0) {
		rows[n++] = (menu_row){ T(S_GAMEMENU_SCREENS), gm_layout_label(layout), true };
		rows[n++] = (menu_row){ T(S_GAMEMENU_SWAP), T(swap ? S_MENU_ON_TITLE : S_MENU_OFF_TITLE), true };
		rows[n++] = (menu_row){ T(S_GAMEMENU_STYLUS), T(stylus ? S_MENU_ON_TITLE : S_MENU_OFF_TITLE), true };
	}
	rows[n++] = (menu_row){ T(S_GAMEMENU_QUIT), NULL, true };
	if (layout >= 0) rows[n++] = MENU_NOTE(T(S_MULTIPLAYER_RADIO_TIP));
	rows[n++] = MENU_NOTE(T(S_MULTIPLAYER_PROGRESS));
	draw_shelf(a);
	ui_scrim_k(a->r, 0, k);
	const menu_style st = { .fixed_w = menu_std_width(a), .accent = a->tint, .close = layout >= 0 };
	menu_draw_styled(a, &st, T(S_MULTIPLAYER_ROW), rows, n, selected);
#ifdef ZYPEROS_DESK
	desk_note_focus(T(S_MULTIPLAYER_ROW), selected, rows[selected].label);
#endif
}

/* The other handheld's menu is open, and this game waits for it */
static void held_panel(app *a, float k)
{
	draw_shelf(a);
	ui_scrim_k(a->r, 0, k);
	link_held_match(a);
#ifdef ZYPEROS_DESK
	desk_note_focus(T(S_MULTIPLAYER_ROW), -1, T(S_MULTIPLAYER_HELD));
#endif
}

#ifdef ZYPEROS_DESK
void multiplayer_local_shot(app *a, bool ds, bool held)
{
	if (held) held_panel(a, 1.0f);
	else pause_panel(a, 0, ds ? GM_LAYOUT_DEFAULT : -1, false, false, 1.0f);
}
#endif

static bool ds_screens(int layout, bool swap)
{
	return plat_resident_line("SETSCREENS\tlayout=%s\tswap=%d", gm_layout_names[layout], swap ? 1 : 0) &&
	       plat_resident_sync_screens(300);
}

static bool continue_match(app *a, bool lid, int *layout)
{
	const int lv = panel_open();
	int selected = 0;
	float k;
	bool go = false, shown = false;
	/* A DS match starts with the usual saved layout. Changes here
	 * affect just this player and end when the match ends. */
	const int quit = layout ? DS_QUIT_ROW : 1;
	clear_input(a);
	if (lid) lid_game_held(true);
	while (a->running && !want_quit && !plat_resident_stop_asked() && plat_resident_match_word() != MATCH_OVER) {
		plat_input_poll(&a->in);
		mp4_poll();
		ui_sounds_follow();
		levels_keys(&a->in, BOOST_HIDE);
		if (a->in.quit_requested) { a->running = false; break; }
		if (a->in.pressed[IN_POWER] || idle_due(a)) { plat_note_power_pressed(); break; }
		tick_theme(a);
		if (lid) {
			if (!plat_lid_shut()) { go = true; break; }
			ui_frame_rest(30);
			continue;
		}
		if (a->in.pressed[IN_MENU] || a->in.pressed[IN_BACK]) { go = true; break; }
		if (a->in.pressed[IN_X]) break;
		bool accept = shown && a->in.pressed[IN_ACCEPT];
		if (accept && (selected == 0 || selected == quit)) { go = selected == 0; break; }
		int d = in_repeat_axis(&a->in, IN_UP, IN_DOWN);
		if (d) {
			in_button dir = d < 0 ? IN_UP : IN_DOWN;
			int next = selected + d;
			if (a->in.pressed[dir]) next = (next + quit + 1) % (quit + 1);
			else if (next < 0 || next > quit) next = selected;
			step_sound(a, dir, selected, next);
			selected = next;
		}
		if (layout) {
			int turn = accept ? 1 : in_repeat_axis(&a->in, IN_LEFT, IN_RIGHT);
			if (!d && turn && selected > 0 && selected < quit) {
				bool ok;
				if (selected == 3) {
					ok = plat_resident_line("SETSTYLUS\ton=%d", !plat_resident_stylus()) &&
					     plat_resident_sync_screens(300);
				} else {
					int next = selected == 1 ? (*layout + turn + GM_LAYOUTS) % GM_LAYOUTS : *layout;
					ok = ds_screens(next, plat_resident_swap() != (selected == 2));
					if (ok) *layout = next;
				}
				uisound_play(ok ? DS_SOUND_MOVE : DS_SOUND_DENY);
				if (!ok) break;
			}
		}
		if (!panel_frame(a, lv, &k)) break;
		tick_tint(a);
		pause_panel(a, selected, layout ? *layout : -1, layout && plat_resident_swap(),
		            layout && plat_resident_stylus(), k);
		plat_draw_osd(a->r);
		plat_present();
		shown = snap_shown() == lv;
		ui_frame_rest(8);
	}
	if (lid) lid_game_held(false);
	panel_close(a, lv, true);
	clear_input(a);
	return go;
}

/* Over the game while the other handheld's menu is open, until that one goes
 * on. MENU opens this one's own menu, and from there this player says when
 * it goes on; X is Quit, as on the Link Cable's same panel. */
typedef enum { HELD_ON, HELD_MENU, HELD_QUIT } held_end;

static held_end held_match(app *a)
{
	const int lv = panel_open();
	held_end end = HELD_QUIT;
	float k;

	clear_input(a);
	while (a->running && !want_quit && !plat_resident_stop_asked()) {
		plat_input_poll(&a->in);
		mp4_poll();
		ui_sounds_follow();
		levels_keys(&a->in, BOOST_HIDE);
		const match_word word = plat_resident_match_word();
		if (word == MATCH_BACK) { end = HELD_ON; break; }
		if (word == MATCH_OVER) break;
		if (a->in.quit_requested) { a->running = false; break; }
		if (a->in.pressed[IN_POWER] || idle_due(a)) { plat_note_power_pressed(); break; }
		if (a->in.pressed[IN_MENU]) { end = HELD_MENU; break; }
		if (a->in.pressed[IN_X]) { uisound_play(DS_SOUND_ACCEPT); break; }
		if (!panel_frame(a, lv, &k)) continue;
		tick_theme(a);
		held_panel(a, k);
		plat_draw_osd(a->r);
		plat_present();
		ui_frame_rest(8);
	}
	panel_close(a, lv, true);
	clear_input(a);
	return end;
}

static bool resume_match(void)
{
	int vol = plat_volume_get(), bri = plat_brightness_get();
	uisound_release();
	plat_resident_line("SETMUTE\ton=%d", plat_muted() ? 1 : 0);
	plat_resident_line("SETSPEAKERQUIET\ton=%d", plat_speaker_quiet_on() ? 1 : 0);
	if (!plat_resident_line("RESUME")) return false;
	if (vol >= 0) plat_resident_line("SETLEVEL\tkind=volume\tindex=%d\tcount=%d\tboost=%d",
	                                vol, PLAT_VOL_MAX + 1, levels_boost(OSDBAR_VOLUME));
	if (bri >= 0) plat_resident_line("SETLEVEL\tkind=brightness\tindex=%d\tcount=%d\tboost=%d",
	                                bri, PLAT_BRIGHT_MAX + 1, levels_boost(OSDBAR_BRIGHT));
	return true;
}

static bool setup(app *a, const system_cfg *s, const game_entry *g, const mp_profile *p, mp_local_mode mode, zn_path *ready)
{
	switch (mode) {
	case MP_PHONE: return multiplayer_stream(a, s, g, p->core, ready);
	case MP_USB:   return plat_usb_pad() > 0 && zn_usb_set(true) && plat_usb_pad() > 0;
	case MP_TURNS: return zn_same_set(true);
	case MP_WIRELESS: return true;
	}
	return false;
}

/* Why there is no match, or no more: for a message, NULL for none */
static const char *ended(int result, bool pair)
{
	if (result == RES_EXIT) {
		if (plat_resident_crashed()) return T(S_MULTIPLAYER_CONTENT);
		if (!pair) return NULL;
		return plat_resident_linklost() ? T(S_LINK_LOST) : plat_resident_differs() ? T(S_MULTIPLAYER_SYNC) : NULL;
	}
	if (result != RES_DEAD) return NULL;
	const char *code = pair ? plat_resident_error() : "";
	if (!strcmp(code, "left")) return NULL;
	return T(!strcmp(code, "linklost") ? S_LINK_LOST : !strcmp(code, "differs") ? S_MULTIPLAYER_CORE
	                                                                               : S_MULTIPLAYER_CONTENT);
}

/* `pair`: with the other handheld of this session, by the DS's radio or with
 * the same game on both; NULL for a match on this one alone */
static bool match(app *a, const system_cfg *s, const game_entry *g, mp_local_mode mode, zn_path *ready, const mp_session *pair)
{
	const mp_profile *p = pair ? pair->profile : mp_system(s->tag);
	const bool radio = pair && p && p->transport == MP_RADIO;
	char core[1024], rom[LIB_PATH * 2], dir[] = "/tmp/zypernet-local.XXXXXX", keys[384];
	mp_launch run;
	int rn, cn, layout = GM_LAYOUT_DEFAULT;
	bool played = false, stopping = false;
	const char *error = T(S_MULTIPLAYER_CONTENT);
	unsigned waited;

	const bool n64 = p && !strcmp(p->tag, "N64");
	if (!p || (!pair && (p->transport == MP_RADIO || !mp_supported(s->tag, g->file))) ||
	    (mode == MP_TURNS && (p->transport != MP_SHARED || n64)) ||
	    (mode == MP_PHONE && !plat_guests())) goto failed;
	if (mode == MP_USB && plat_usb_pad() <= 0) { error = T(S_MULTIPLAYER_USB_NONE); goto failed; }
	/* A tab or a line break must not introduce another RUN key. */
	if (pair) {
		if (!mp_command(pair, P_ROOT, &run)) goto failed;
		cn = snprintf(core, sizeof core, "%s", run.core);
		rn = snprintf(rom, sizeof rom, "%s", run.game);
	} else {
		cn = snprintf(core, sizeof core, "%s/cores/%s", P_ROOT, p->library);
		rn = snprintf(rom, sizeof rom, "%s/%s/%s", game_roms_root(s, g), game_folder(s, g), g->file);
	}
	if (cn <= 0 || (size_t)cn >= sizeof core || rn <= 0 || (size_t)rn >= sizeof rom ||
	    strpbrk(rom, "\t\r\n") || strpbrk(core, "\t\r\n")) goto failed;
	if (!plat_resident_await(1000, &waited) && !plat_resident_start()) goto failed;
	/* An older resident ignores unknown RUN fields. Do not start a match
	 * unless this one explicitly supports temporary save isolation. */
	if (!plat_resident_temporary() || (pair && !(radio ? plat_resident_radio() : plat_resident_match()))) { error = T(S_MULTIPLAYER_CORE); goto failed; }
	if (!mkdtemp(dir)) goto failed;

	/* No resume, exit state, card frame, achievements, cheats or quick slot.
	 * Diatom scopes both the cartridge and the core's own saves to dir. */
	multiplayer_quick_clear();
	if (radio)
		snprintf(keys, sizeof keys, "paused=1\ttemporary=1\tscreens=2\tradio=%s\tseat=%d\tsaves=%s",
		         run.socket, pair->host ? 0 : 1, dir);
	else if (pair)
		snprintf(keys, sizeof keys, "paused=1\ttemporary=1%s\tmatch=%s\tsystem=%s\tseat=%d\tsaves=%s",
		         n64 ? "\tstick=dpad" : "", run.socket, p->system, pair->host ? 0 : 1, dir);
	else snprintf(keys, sizeof keys, "paused=1\ttemporary=1%s\tsaves=%s", n64 ? "\tstick=dpad" : "", dir);
	plat_resident_run_keys(keys);
	plat_resident_map(n64 ? ZN_N64_MAP : "");
	uisound_release();
	bgm_hold(BGM_HOLD_GAME, true);
	aout_before_launch();
	plat_resident_quiet(aout_game_quiet(mp4c_playing()));
	if (!plat_resident_send(&(plat_game_run){ .tag = p->tag, .core = core, .rom = rom })) {
		plat_resident_run_keys("");
		goto done;
	}
	g_ctl_game = (ctl_game_state){ .on = true, .since = (long)time(NULL) };
	snprintf(g_ctl_game.tag, sizeof g_ctl_game.tag, "%s", p->tag);
	snprintf(g_ctl_game.core, sizeof g_ctl_game.core, "%s", p->core);
	snprintf(g_ctl_game.name, sizeof g_ctl_game.name, "%s", s ? s->name : p->tag);
	memcpy(g_ctl_game.path, rom, (size_t)rn + 1);
	screen_shader_apply();
	dlq_game(true);
	game_idle_say(a);
	/* For paused=1 PAUSE terminates the startup commands. Without it
	 * Diatom still waits for setup and never hands the screen back. */
	if (!plat_resident_line("PAUSE")) {
		stopping = true;
		plat_resident_line("STOP");
	} else error = NULL;
	int result;
	while ((result = plat_resident_wait()) == RES_PAUSED) {
		const char *why = plat_resident_paused_for();
		/* The game had the screen since the last panel: none is there to
		 * leave before this one comes */
		g_snap->ok = false;
		g_ctl_game.paused = true;
		levels_game_paused(true);
		bool go = !stopping && a->running && !want_quit && !plat_run_power_pressed() && strcmp(why, "quit");
		const bool held = pair && !strcmp(why, "link");
		if (go && !played) {
			if (radio) {
				bool swap;
				screens_get(p->tag, &layout, &swap);
				go = ds_screens(layout, swap);
			} else if (!pair) go = setup(a, s, g, p, mode, ready);
			if (!go && mode != MP_PHONE) error = T(mode == MP_USB ? S_MULTIPLAYER_USB_NONE : S_MULTIPLAYER_FAILED);
		} else if (go && held) {
			/* Once MENU is pressed here, this player's menu holds the two
			 * games as the other one's does */
			held_end end = held_match(a);
			go = end == HELD_ON || (end == HELD_MENU && plat_resident_line("PAUSE") && continue_match(a, false, radio ? &layout : NULL));
		} else if (go) {
			go = continue_match(a, !strcmp(why, "lid"), radio ? &layout : NULL);
		}
		levels_game_paused(false);
		g_ctl_game.paused = false;
		/* Over under the menu: the other handheld is gone */
		if (pair && plat_resident_match_word() == MATCH_OVER) continue;
		if (go && !plat_resident_stop_asked() && resume_match()) {
			if (!played && radio && !strcmp(p->tag, "NDS")) radio_tip = true;
			played = true;
		} else {
			stopping = true;
			if (!plat_resident_stop_asked()) plat_resident_line("STOP");
		}
	}
	radio_tip = false;
	const char *last = ended(result, pair != NULL);
	if (last) error = last;
	if (!pair) {
		zn_game_over();
		zn_browser_stop();
	}
	dlq_game(false);
	g_ctl_game = (ctl_game_state){0};
	g_ctl_close_menu = false;
	screen_shader_apply();
done:
	aout_on_shelf();
	bgm_hold(BGM_HOLD_GAME, false);
	if (!rm_tree(dir)) perror("multiplayer: temporary save directory");
	present_ground(a);
	clear_input(a);
	if (plat_run_power_pressed()) {
		if (!pair && a->running && !want_quit) power_off(a);
		return played;
	}
failed:
	if (error && a->running && !want_quit) result_message(a, T(S_MULTIPLAYER_ROW), error);
	return played;
}

bool multiplayer_local(app *a, const system_cfg *s, const game_entry *g, mp_local_mode mode, zn_path *ready)
{
	return mode != MP_WIRELESS && match(a, s, g, mode, ready, NULL);
}

bool multiplayer_wireless(app *a, const mp_session *session, zn_path *way)
{
	zn_match_way(way);
	const bool played = session && match(a, NULL, NULL, MP_WIRELESS, NULL, session);
	zn_match_way(NULL);
	return played;
}

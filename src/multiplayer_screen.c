/* SPDX-License-Identifier: GPL-3.0-only */
#include "multiplayer_screen.h"
#include "aout_route.h"
#include "bgm.h"
#include "card2_shelf.h"
#include "ds/pixelmark.h"
#include "keyhints.h"
#include "linkpanel.h"
#include "ingame_screen.h"
#include "multiplayer_local.h"
#include "panel.h"
#include "platform.h"
#include "share_screen.h"
#include "sharecable.h"
#include "sys_menu.h"
#include "uisound.h"
#include "webway.h"
#include "hotspotuse.h"
#include "quickart.h"
#include "quickart_tex.h"
#include "link.h"
#include "shareview_screen.h"
#include "sshlink.h"
#include "sharetv.h"
#include "zyperdraw.h"
#ifdef ZYPEROS_DESK
#include "device/desk.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

const char *multiplayer_preview;

static void flush_buttons(app *a)
{
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
}

/* The page never draws or waits on a network operation. The same panel
 * levels, motions, input clock and button sounds as Share Games. */
static bool input(app *a, bool *power, bool transferring)
{
	plat_input_poll(&a->in);
	ui_sounds_follow();
	if (a->in.quit_requested) a->running = false;
	if (!a->running || want_quit) return false;
	if (a->in.pressed[IN_POWER] || (transferring ? idle_due_home(a) : idle_due(a))) {
		*power = true;
		return false;
	}
	if (menu_leaving(a)) return false;
	return true;
}

static void backdrop(app *a, float k)
{
	tick_tint(a);
	draw_shelf(a);
	ui_scrim_k(a->r, 0, k);
}

static void show(app *a)
{
	plat_draw_osd(a->r);
	plat_present();
	ui_frame_rest(8);
}

/* The two handhelds in the system's pixel art carry the role, and the
 * cable's data direction never changes who controls player one. */
static void choices(app *a, bool connection, bool host, int sel, float k)
{
	static const int roles[] = { DS_PIXELMARK_SEND, DS_PIXELMARK_RECEIVE };
	menu_row rows[6];
	backdrop(a, k);
	if (connection) {
		const int marks[] = { QUICKART_MARK + quickart_at("wifi-3"), QUICKART_MARK + quickart_at("cable"),
		                      QUICKART_MARK + quickart_at(host ? "hotspot" : "globe"), QUICKART_MARK + quickart_at("globe") };
		int count = host ? 4 : 3;
		rows[0] = (menu_row){ T(S_MULTIPLAYER_NEARBY), T(S_MULTIPLAYER_NETWORK), true };
		rows[1] = (menu_row){ T(S_QUICKRADIO_USB_CABLE), T(S_MULTIPLAYER_CABLE), true };
		if (host) rows[2] = (menu_row){ T(S_SYSMENU_HOTSPOT), T(S_SCREENSHARE_WAY_HOT), true };
		rows[count - 1] = (menu_row){ T(S_MULTIPLAYER_INTERNET), T(S_MULTIPLAYER_PRIVATE), true };
		const char *note = rows[sel].value;
		for (int i = 0; i < count; i++) rows[i].value = NULL;
		rows[count] = MENU_NOTE(note);
		rows[count + 1] = MENU_NOTE(list_hints(T(S_KEYHINT_CLOSE)));
		tiles_show(a, PANEL_LIST, T(host ? S_LINK_HOST : S_LINK_JOIN), rows, count + 2, marks, count, sel);
	} else {
		rows[0] = (menu_row){ T(S_LINK_HOST), NULL, true };
		rows[1] = (menu_row){ T(S_LINK_JOIN), NULL, true };
		rows[2] = MENU_NOTE(T(sel ? S_MULTIPLAYER_JOIN : S_MULTIPLAYER_HOST));
		rows[3] = MENU_NOTE(T(S_MULTIPLAYER_GAMES));
		rows[4] = MENU_NOTE(tiles_hints(T(S_KEYHINT_CLOSE_TILES)));
		tiles_show(a, PANEL_TILES, T(S_MULTIPLAYER_ROW), rows, 5, roles, 2, sel);
	}
#ifdef ZYPEROS_DESK
	desk_note_focus(T(S_MULTIPLAYER_ROW), sel, rows[sel].label);
#endif
}

static int choose(app *a, bool connection, bool host, int sel, bool *power)
{
	int lv = panel_open(), result = -1;
	bool shown = false;
	float k;

	flush_buttons(a);
	while (input(a, power, false)) {
		const in_button up = connection ? IN_UP : IN_LEFT;
		const in_button down = connection ? IN_DOWN : IN_RIGHT;
		int d = in_repeat_axis(&a->in, up, down);
		if (d) {
			int count = connection ? (host ? 4 : 3) : 2;
			int next = sel + d;
			if (connection && a->in.pressed[d < 0 ? up : down]) next = (next + count) % count;
			if (next < 0 || next >= count) next = sel;
			step_sound(a, d < 0 ? up : down, sel, next);
			sel = next;
		}
		if (shown && a->in.pressed[IN_ACCEPT]) {
			uisound_play(DS_SOUND_ACCEPT);
			result = sel;
			break;
		}
		if (!panel_frame(a, lv, &k)) continue;
		tick_theme(a);
		choices(a, connection, host, sel, k);
		show(a);
		shown = snap_shown() == lv;
	}
	panel_close(a, lv, !a->running);
	return result;
}

static const char *failure(mp_error err)
{
	switch (err) {
	case MP_INCOMPATIBLE: return T(S_MULTIPLAYER_CORE);
	case MP_NETWORK: return T(S_MULTIPLAYER_FAILED);
	case MP_CONTENT: return T(S_MULTIPLAYER_CONTENT);
	case MP_DECLINED: return T(S_MULTIPLAYER_CLOSED);
	default: return T(S_SYNC_START_FAILED);
	}
}

/* The code is a Link panel's secret field. Its privacy mark keeps the
 * comparison off screenshots, recordings and shared displays. */
static void status(app *a, const mp_session *s, bool cable_wait, bool hot, float k)
{
	menu_row rows[LINKPANEL_ROWS];
	const char *big = "", *one = NULL, *two = NULL, *three = NULL, *code = NULL;
	key_hint keys[2];
	char size[48], title[512], network[128], pass[128];
	int n = 0;
	bool dots = true;

	if (s->stage == MP_ROOMS) {
		char labels[4][40];
		menu_row list[6] = {0};
		int marks[4];
		for (unsigned i = 0; i < s->count; i++) {
			const mp_profile *p = s->rooms[i].profile;
			snprintf(labels[i], sizeof labels[i], "%s     %s", s->rooms[i].number,
			         !strcmp(p->tag, "SFC") ? "SNES" : p->tag);
			list[i] = (menu_row){ labels[i], NULL, true };
			marks[i] = QUICKART_MARK + quickart_at("two-handhelds");
		}
		list[s->count] = MENU_NOTE(T(S_MULTIPLAYER_PICK));
		list[s->count + 1] = MENU_NOTE(list_hints(T(S_KEYHINT_CLOSE)));
		backdrop(a, k);
		tiles_show(a, PANEL_LIST, T(S_MULTIPLAYER_NEARBY), list, s->count + 2, marks, s->count, s->selected);
		return;
	}
	if (cable_wait) {
		big = T(hot ? S_XFER_STARTING_HOTSPOT : S_MULTIPLAYER_CABLE);
	} else switch (s->stage) {
	case MP_ROOMS: break; /* drawn as a list above */
	case MP_WAIT:
		if (s->host && *s->code && !hot) {
			big = T(s->internet ? S_MULTIPLAYER_INVITE : S_MULTIPLAYER_NEARBY);
			code = s->code;
			one = T(s->internet ? S_MULTIPLAYER_TELL : S_MULTIPLAYER_WAIT);
			two = T(S_LINK_WAITING);
			break;
		}
		big = T(s->host ? S_LINK_WAITING : S_LINK_LOOKING);
		one = T(s->host ? S_MULTIPLAYER_WAIT : S_MULTIPLAYER_JOIN_WAIT);
		if (hot) {
			if (*s->code) {
				snprintf(title, sizeof title, "%s   %s", T(S_MULTIPLAYER_NEARBY), s->code);
				big = title;
			}
			snprintf(network, sizeof network, "%s   %s", T(S_HOTPANEL_NETWORK), hotspot_ssid());
			snprintf(pass, sizeof pass, "%s   %s", T(S_PANEL_PASSWORD), hotspot_password());
			one = network;
			two = pass;
			three = T(S_MULTIPLAYER_GUEST_WIFI);
		}
		break;
	case MP_PAIR:
		big = T(S_MULTIPLAYER_PAIR);
		code = s->code;
		one = T(S_MULTIPLAYER_GAMES);
		two = T(S_MULTIPLAYER_LEAVE);
		keys[n++] = (key_hint){ "A", T(S_SYNC_HINT_SAME) };
		dots = false;
		break;
	case MP_SEND:
	case MP_TAKE:
		big = T(s->stage == MP_SEND ? S_MULTIPLAYER_SEND : S_MULTIPLAYER_TAKE);
		sys_menu_bytes(s->bytes, size, sizeof size);
		ui_fit_text(ui_font(UI_F_META), s->title, title, sizeof title, linkpanel_line_w());
		one = title;
		two = size;
		three = T(S_MULTIPLAYER_TEMPORARY);
		keys[n++] = (key_hint){ "A", T(s->stage == MP_SEND ? S_SHARE_SEND : S_SHARE_RECEIVE) };
		dots = false;
		break;
	case MP_LOBBY:
	case MP_START:
		big = T(s->stage == MP_LOBBY ? S_MULTIPLAYER_LOBBY : S_LINK_WAITING);
		ui_fit_text(ui_font(UI_F_META), s->title, title, sizeof title, linkpanel_line_w());
		one = title;
		two = T(S_MULTIPLAYER_RADIO);
		three = T(s->internet ? S_MULTIPLAYER_LAG : S_MULTIPLAYER_TEMPORARY);
		if (s->stage == MP_LOBBY) {
			keys[n++] = (key_hint){ "A", T(S_KEYHINT_START) };
			dots = false;
		}
		break;
	case MP_CHECK: big = T(S_SHARE_CHECKING); break;
	case MP_TRANSFER: big = T(S_MULTIPLAYER_TRANSFER); break;
	case MP_READY: big = T(S_SYNC_STARTING); one = T(S_MULTIPLAYER_LEAVE); break;
	case MP_ERROR: big = failure(s->error); dots = false; break;
	}
	keys[n++] = (key_hint){ "B", T(s->stage == MP_ERROR ? S_KEYHINT_CLOSE : S_KEYHINT_STOP) };
	rows[0] = (menu_row){ big, NULL, false };
	const char *lines[LINKPANEL_LINES] = { one, two, three };
	for (int i = 0; i < LINKPANEL_LINES; i++) rows[1 + i] = (menu_row){ lines[i], NULL, false };
	rows[1 + LINKPANEL_LINES] = (menu_row){ dots ? "..." : NULL, NULL, false };
	rows[2 + LINKPANEL_LINES] = (menu_row){ code, NULL, hot && s->stage == MP_WAIT };
	rows[LINKPANEL_ROWS - 1] = MENU_NOTE(keyhints_legend(keys, n));
	backdrop(a, k);
	panel_show(a, PANEL_LINK, T(S_MULTIPLAYER_ROW), rows, LINKPANEL_ROWS, 0, 0, a->tint, NULL, false, 0, NULL);
#ifdef ZYPEROS_DESK
	desk_note_focus(T(S_MULTIPLAYER_ROW), -1, big);
#endif
}

static int play(app *a, const mp_session *s)
{
	if (s->profile->transport == MP_RADIO) {
		multiplayer_wireless(a, s);
		return 0; /* the resident reports errors and link loss */
	}
	mp_launch run;
	if (!mp_command(s, P_ROOT, &run)) return -1;
	uisound_release();
	bgm_hold(BGM_HOLD_GAME, true);
	aout_before_launch();
	int result = plat_multiplayer_run(run.argv, s->dir);
	aout_on_shelf();
	bgm_hold(BGM_HOLD_GAME, false);
	present_ground(a);
	return result;
}

/* Connections > Join has no selected cartridge. Give the helper only
 * eligible local games. No path comes from the remote player. */
static bool library_index(void *ctx, int fd)
{
	app *a = ctx;
	int copy = dup(fd);
	if (copy < 0) return false;
	FILE *out = fdopen(copy, "w");
	if (!out) { close(copy); return false; }
	bool ok = true;
	for (int i = 0; i < a->sys.count && ok; i++) {
		const system_cfg *s = &a->sys.systems[i];
		if (!mp_system(s->tag)) continue;
		sysview *v = &a->view[i];
		for (int j = 0; j < sys_games(v)->count; j++) {
			const game_entry *g = sys_game(v, j);
			if (!mp_supported(s->tag, g->file) || strpbrk(g->file, "\t\r\n")) continue;
			const char *root = game_roms_root(s, g), *folder = game_folder(s, g);
			if (!root || *root != '/' || !folder || strpbrk(folder, "\t\r\n")) continue;
			if (fprintf(out, "%s\t%s/%s/%s\n", s->tag, root, folder, g->file) < 0) {
				ok = false;
				break;
			}
		}
	}
	return fclose(out) == 0 && ok;
}

static bool session(app *a, bool host, int way, const char *tag, const char *rom, const char *title, const mp_route *route, bool *power)
{
	mp_session s = { .host = host, .fd = -1 };
	sharecable cable = {0};
	char self[16] = "", peer[16] = "";
	bool launched = false, started = false, shown = false;
	float k;
	int lv = panel_open(), result = 0;

	bool usb = way == 1, hot = way == 2;
	if (hot && !hotspot_acquire(HOT_MULTIPLAYER)) {
		panel_close(a, lv, true);
		result_message(a, T(S_MULTIPLAYER_ROW), T(S_XFER_HOTSPOT_FAILED));
		return false;
	}
	if (usb) sharecable_use(&cable, &sharecable_port_ops);
	flush_buttons(a);
	while (input(a, power, s.stage == MP_TRANSFER)) {
		if (!panel_frame(a, lv, &k)) continue;
		tick_theme(a);
		mp_stage before = s.stage;
		uint8_t cursor = s.count ? s.rooms[s.selected].id : 0;
		if (usb) {
			sharecable_tick(&cable, true);
			if (!sharecable_addrs(&cable, self, sizeof self, peer, sizeof peer) && started) {
				s.stage = MP_ERROR;
				s.error = MP_NETWORK;
			}
		}
		if (hot) {
			hotspot_state hs = hotspot_poll();
			if (hs == HOTSPOT_UP) snprintf(self, sizeof self, "%s", hotspot_addr());
			else if (hs != HOTSPOT_STARTING) { started = true; s.stage = MP_ERROR; s.error = MP_NETWORK; }
		}
		if (!started && ((!usb && !hot) || self[0])) {
			started = true;
			if (!hot && !usb && !webway_net_addr(self, sizeof self)) {
				s.stage = MP_ERROR;
				s.error = MP_NETWORK;
			} else if (mp_begin_indexed(&s, P_ROOT, host, tag, rom, self, peer, library_index, a, route) && host) {
				snprintf(s.title, sizeof s.title, "%s", title);
			}
		}
		mp_poll(&s);
		if (before == MP_ROOMS && s.stage == MP_ROOMS) {
			int step = in_repeat_axis(&a->in, IN_UP, IN_DOWN);
			if (step) {
				int next = ((int)s.selected + step + (int)s.count) % (int)s.count;
				step_sound(a, step < 0 ? IN_UP : IN_DOWN, s.selected, next);
				s.selected = (unsigned)next;
			} else if (shown && cursor == s.rooms[s.selected].id && a->in.pressed[IN_ACCEPT] && mp_pick(&s)) uisound_play(DS_SOUND_ACCEPT);
		}
		/* Only a fresh press on a question the player saw can accept it.
		 * Comparing codes never accepts the following game transfer. */
		if (shown && before == s.stage && a->in.pressed[IN_ACCEPT] &&
		    (s.stage == MP_PAIR || s.stage == MP_SEND || s.stage == MP_TAKE || s.stage == MP_LOBBY)) {
			if (mp_accept(&s)) uisound_play(DS_SOUND_ACCEPT);
		}
		status(a, &s, !started, hot, k);
		show(a);
		shown = snap_shown() == lv;
		if (s.stage == MP_READY) {
			launched = true;
			result = play(a, &s);
			break;
		}
	}
	mp_end(&s);
	if (usb) sharecable_tick(&cable, false);
	if (hot) hotspot_release(HOT_MULTIPLAYER);
	panel_close(a, lv, !a->running || launched);
	if (launched && result && !plat_run_power_pressed() && !want_quit) {
		const char *why = result == 5 ? T(S_LINK_LOST) : result == 6 ? T(S_MULTIPLAYER_SYNC)
		                 : T(S_MULTIPLAYER_CONTENT);
		result_message(a, T(S_MULTIPLAYER_ROW), why);
	}
	return launched;
}

static bool handhelds(app *a, const system_cfg *system, const game_entry *game)
{
	char rom[LIB_PATH * 3];
	bool launched = false, power = false;
	int role = 0, way = 0;
	const char *tag = game ? system->tag : NULL;
	if (game) {
		int n = snprintf(rom, sizeof rom, "%s/%s/%s", game_roms_root(system, game),
		                 game_folder(system, game), game->file);
		if (n < 1 || (size_t)n >= sizeof rom || !mp_supported(tag, game->file)) return false;
	}
	if (share_busy() || g_xs.on) {
		result_message(a, T(S_MULTIPLAYER_ROW), g_xs.on ? T(S_SHARE_BUSY_TRANSFER) : share_busy_text());
		return false;
	}
	/* Connections opens Join directly so a guest needs no library entry. */
	bool select_role = game != NULL;
	while (a->running && !g_menu_closing && !want_quit) {
		if (select_role) {
			role = choose(a, false, true, role, &power);
			if (role < 0) break;
		} else role = 1;
		select_role = false;
		int pick = choose(a, true, !role, role && way == 2 ? 0 : role && way == 3 ? 2 : way, &power);
		if (pick < 0) {
			if (!game || power) break;
			select_role = true;
			continue;
		}
		way = role && pick == 2 ? 3 : pick;
		char ip[16];
		if (way == 1 && !sharecable_port_can()) {
			result_message(a, T(S_MULTIPLAYER_ROW), T(S_MULTIPLAYER_NO_USB));
			continue;
		}
		if ((!way || way == 3) && !webway_net_addr(ip, sizeof ip)) {
			result_message(a, T(S_MULTIPLAYER_ROW), T(S_MULTIPLAYER_NETWORK));
			continue;
		}
		if (way == 2 && (!hotspot_available() || link_holds_radio() || share_holds_radio() ||
		    screenshare_running() || (sshlink_running() == SSHLINK_NET && sshlink_sessions() > 0))) {
			result_message(a, T(S_MULTIPLAYER_ROW), T(S_XFER_HOTSPOT_FAILED));
			continue;
		}
		char endpoint[22] = {0}, invite[9] = {0};
		mp_route route = { .nearby = way == 0 || way == 2 };
		if (way == 3) {
			/* No public service or automatic outgoing connections. A private
			 * server may be preconfigured for the two test devices. */
			const char *preset = getenv("ZYPERNET_RELAY");
			if (preset && *preset) route.relay = preset;
			else {
				if (keyboard_prompt(a, T(S_MULTIPLAYER_SERVER), endpoint, sizeof endpoint) != KB_ACCEPT ||
				    !*endpoint || !a->running || g_menu_closing) continue;
				route.relay = endpoint;
			}
			if (role) {
				if (keyboard_prompt_digits(a, T(S_MULTIPLAYER_INVITE), invite, sizeof invite, 8) != KB_ACCEPT ||
				    !a->running || g_menu_closing) continue;
				route.invite = invite;
			}
		}
		launched = session(a, !role, way, tag, game ? rom : NULL, game ? game->title : NULL, &route, &power);
		memset(invite, 0, sizeof invite);
		if (launched || power) break;
	}
	if (launched && plat_run_power_pressed()) power = true;
	flush_buttons(a);
	if (a->running && power) power_off(a);
	return launched;
}

/* A multiplayer action on an existing game cannot replace the core under
 * it. Keep the full game identity until normal STOP/EXIT returns the display
 * and commits the old game's saves. Never use a moved shelf cursor. */
static struct {
	mp_action mode;
	char tag[CFG_STR];
	game_entry game;
} next_game;

static bool shared_console(const char *tag)
{
	const mp_profile *p = mp_system(tag);
	return p && p->transport == MP_SHARED;
}

static void over(app *a, SDL_Texture *bg, float k)
{
	if (bg) paused_backdrop(a, bg, k);
	else backdrop(a, k);
}

/* The first question is what the players have. The connection and game
 * role come later, only on the paths that need them. */
static void hub_draw(app *a, SDL_Texture *bg, const char *tag, bool link, int sel, float k)
{
	menu_row rows[6];
	const int marks[] = { QUICKART_MARK + quickart_at("two-handhelds"), QUICKART_MARK + quickart_at("share-screen"),
	                      QUICKART_MARK + quickart_at("pad"), QUICKART_MARK + quickart_at(link ? "link" : "take-turns") };
	const bool together = shared_console(tag);
	int n = 0;

	rows[n++] = (menu_row){ T(S_MULTIPLAYER_TWO), T(together ? S_MULTIPLAYER_SAME : S_MULTIPLAYER_PAIRED), true };
	rows[n++] = (menu_row){ T(S_MULTIPLAYER_PHONE), T(S_MULTIPLAYER_BROWSER), true };
	rows[n++] = (menu_row){ T(S_MULTIPLAYER_CONTROLLER), T(together ? S_PLAYER2_USB_HOW : S_MULTIPLAYER_SPLIT), true };
	if (link)
		rows[n++] = (menu_row){ T(S_LINK_ROW), T(S_MULTIPLAYER_LINK_NOTE), true };
	else if (together)
		rows[n++] = (menu_row){ T(S_MULTIPLAYER_TURNS), T(S_PLAYER2_SAME_HOW), true };
	const char *note = rows[sel].value;
	for (int i = 0; i < n; i++) rows[i].value = NULL;
	rows[n] = MENU_NOTE(note);
	rows[n + 1] = MENU_NOTE(list_hints(T(S_KEYHINT_CLOSE)));
	over(a, bg, k);
	tiles_show(a, PANEL_LIST, T(S_MULTIPLAYER_ROW), rows, n + 2, marks, n, sel);
#ifdef ZYPEROS_DESK
	desk_note_focus(T(S_MULTIPLAYER_ROW), sel, rows[sel].label);
#endif
}

static mp_action hub(app *a, SDL_Texture *bg, const char *tag, bool link, int *at, bool *power)
{
	int lv = panel_open(), n = (link || shared_console(tag)) ? 4 : 3;
	mp_action picked = MP_BACK;
	float k;

	flush_buttons(a);
	while (input(a, power, false)) {
		if (bg && a->in.pressed[IN_X]) { picked = MP_QUIT; break; }
		int step = in_repeat_axis(&a->in, IN_UP, IN_DOWN);
		if (step) {
			in_button b = step < 0 ? IN_UP : IN_DOWN;
			int j = *at + step;
			if ((j < 0 || j >= n) && !a->in.pressed[b]) uisound_play(DS_SOUND_EDGE);
			else {
				*at = (j + n) % n;
				moved_sound(a, b);
			}
		}
		if (snap_shown() == lv && a->in.pressed[IN_ACCEPT]) {
			picked = *at == 0 ? MP_HANDHELDS : *at == 1 ? MP_WEB : *at == 2 ? MP_PAD :
			         link ? MP_LINK : MP_PASS;
			uisound_play(DS_SOUND_ACCEPT);
			break;
		}
		if (!panel_frame(a, lv, &k)) continue;
		tick_theme(a);
		hub_draw(a, bg, tag, link, *at, k);
		show(a);
	}
	panel_close(a, lv, !a->running);
	return picked;
}

/* Ask before leaving an active game or starting a temporary local match.
 * A used to enter this screen is never its answer. */
static bool fresh(app *a, SDL_Texture *bg, bool *power)
{
	int lv = panel_open();
	bool ok = false;
	float k;

	flush_buttons(a);
	while (input(a, power, false)) {
		if (snap_shown() == lv && a->in.pressed[IN_ACCEPT]) {
			uisound_play(DS_SOUND_ACCEPT);
			ok = true;
			break;
		}
		if (!panel_frame(a, lv, &k)) continue;
		tick_theme(a);
		menu_row rows[LINKPANEL_ROWS] = {0};
		key_hint h[] = { { "A", T(S_KEYHINT_START) }, { "B", T(S_PANEL_CANCEL) } };
		rows[0].label = T(bg ? S_MULTIPLAYER_RESTART : S_MULTIPLAYER_FRESH);
		rows[1].label = T(S_MULTIPLAYER_GAMES);
		rows[2].label = T(S_MULTIPLAYER_TEMPORARY);
		rows[LINKPANEL_ROWS - 1] = MENU_NOTE(keyhints_legend(h, 2));
		over(a, bg, k);
		panel_show(a, PANEL_LINK, T(S_MULTIPLAYER_ROW), rows, LINKPANEL_ROWS, 0, 0, a->tint, NULL, false, 0, NULL);
		show(a);
	}
	panel_close(a, lv, !a->running);
	return ok;
}

mp_action multiplayer_ingame(app *a, SDL_Texture *bg, const system_cfg *sys,
                              const game_entry *g, bool link)
{
	bool power = false;
	int at = 0;
	const mp_profile *p = mp_system(sys->tag);
	mp_action mode = p && p->transport == MP_RADIO ? MP_HANDHELDS : hub(a, bg, sys->tag, link, &at, &power);
	bool running = shared_console(sys->tag) && mode != MP_HANDHELDS;

	if (running && ((mode == MP_WEB && !p2_offered(sys->core, plat_player2())) ||
	                (mode == MP_PAD && plat_usb_pad() < 0))) {
		uisound_play(DS_SOUND_DENY);
		return MP_BACK;
	}
	if (mode != MP_LINK && !running && mode != MP_QUIT && mode != MP_BACK) {
		if (fresh(a, bg, &power)) {
			next_game.game = *g;
			snprintf(next_game.tag, sizeof next_game.tag, "%s", sys->tag);
			next_game.mode = mode;
			mode = MP_QUIT;
		} else mode = MP_BACK;
	}
	if (power) { plat_note_power_pressed(); return MP_QUIT; }
	return mode;
}

static bool open_mode(app *a, const system_cfg *s, const game_entry *g, mp_action action)
{
	if (action == MP_HANDHELDS) return handhelds(a, s, g);
	return multiplayer_local(a, s, g, action == MP_WEB ? MP_PHONE : action == MP_PAD ? MP_USB : MP_TURNS);
}

void multiplayer_after_game(app *a, bool clean_stop)
{
	mp_action mode = next_game.mode;
	next_game.mode = MP_BACK;
	if (mode == MP_BACK || !clean_stop || !a->running || want_quit || plat_run_power_pressed()) return;
	int owner = sys_at_tag(a, next_game.tag);
	if (owner < 0) return;
	const system_cfg *s = &a->sys.systems[owner];
	if (strcmp(s->tag, next_game.tag) || card2_shelf_deny(&next_game.game)) return;
	g_menu_closing = false;
	open_mode(a, s, &next_game.game, mode);
}

bool multiplayer_page(app *a, const system_cfg *system, const game_entry *game)
{
	if (!game) return handhelds(a, NULL, NULL);
	const mp_profile *p = mp_system(system->tag);
	if (p && p->transport == MP_RADIO) return handhelds(a, system, game);
	bool power = false;
	int at = 0;
	while (a->running && !want_quit && !g_menu_closing && !power) {
		mp_action mode = hub(a, NULL, system->tag, false, &at, &power);
		if (mode == MP_BACK) break;
		if (mode != MP_HANDHELDS && !fresh(a, NULL, &power)) continue;
		if (open_mode(a, system, game, mode)) return true;
	}
	flush_buttons(a);
	if (a->running && power) power_off(a);
	return false;
}

void multiplayer_shot(app *a, const char *kind)
{
	mp_session s = { .host = true, .code = "4268 1093", .title = "Sky Racers", .bytes = 4194304 };
	if (!strncmp(kind, "hub", 3)) {
		const char *tag = strstr(kind, "gba") ? "GBA" : strstr(kind, "gb") ? "GBC" : "NES";
		hub_draw(a, NULL, tag, !strcmp(kind, "hub-gb"), !strcmp(kind, "hub-phone"), 1);
		return;
	}
	if (!strcmp(kind, "host") || !strcmp(kind, "join")) {
		choices(a, false, true, !strcmp(kind, "join"), 1);
		return;
	}
	if (!strcmp(kind, "wifi") || !strcmp(kind, "usb")) {
		choices(a, true, true, !strcmp(kind, "usb"), 1);
		return;
	}
	if (!strcmp(kind, "internet")) { choices(a, true, true, 3, 1); return; }
	if (!strcmp(kind, "rooms")) {
		s.stage = MP_ROOMS;
		s.count = 3;
		s.rooms[0].profile = mp_system("NDS"); strcpy(s.rooms[0].number, "4268");
		s.rooms[1].profile = mp_system("GBA"); strcpy(s.rooms[1].number, "7180");
		s.rooms[2].profile = mp_system("SFC"); strcpy(s.rooms[2].number, "9136");
	}
	if (!strcmp(kind, "lobby")) s.stage = MP_LOBBY;
	if (!strcmp(kind, "online")) { s.stage = MP_LOBBY; s.internet = true; }
	if (!strcmp(kind, "invite")) s.internet = true;
	if (!strcmp(kind, "pair")) s.stage = MP_PAIR;
	if (!strcmp(kind, "send")) s.stage = MP_SEND;
	if (!strcmp(kind, "take")) s.stage = MP_TAKE;
	if (!strcmp(kind, "transfer")) s.stage = MP_TRANSFER;
	if (!strcmp(kind, "lost")) { s.stage = MP_ERROR; s.error = MP_NETWORK; }
	if (!strcmp(kind, "looking")) s.host = false;
	if (!strcmp(kind, "waiting")) s.code[0] = 0;
	if (!strcmp(kind, "nearby")) s.code[4] = 0;
	status(a, &s, !strcmp(kind, "cable"), false, 1);
}

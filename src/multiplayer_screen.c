/* SPDX-License-Identifier: GPL-3.0-only */
#include "multiplayer_screen.h"
#include "multiplayer_panel.h"
#include "multiplayer_page.h"
#include "codepage.h"
#include "usbport.h"
#include "mdns.h"
#include "aout_route.h"
#include "bgm.h"
#include "card2_shelf.h"
#include "ds/pixelmark.h"
#include "keyhints.h"
#include "shareusb.h"
#include "player2_screen.h"
#include "multiplayer_flow.h"
#include "ingame_screen.h"
#include "multiplayer_local.h"
#include "panel.h"
#include "platform.h"
#include "posename.h"
#include "share_screen.h"
#include "sharecable.h"
#include "sys_menu.h"
#include "uisound.h"
#include "webway.h"
#include "wipe.h"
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
	if (!a->running || want_quit || (g_in_game_menu && plat_resident_stop_asked())) return false;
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

static void over(app *a, SDL_Texture *bg, float k)
{
	if (bg || g_in_game_menu) paused_backdrop(a, bg, k);
	else backdrop(a, k);
}

static void show(app *a)
{
	plat_draw_osd(a->r);
	plat_present();
	ui_frame_rest(8);
}

/* The two handhelds in the system's pixel art carry the role, and the
 * cable's data direction never changes who controls player one. */
static void choices(app *a, SDL_Texture *bg, bool connection, bool host, bool phone, int sel, float k)
{
	static const int roles[] = { DS_PIXELMARK_SEND, DS_PIXELMARK_RECEIVE };
	menu_row rows[6];
	over(a, bg, k);
	if (connection) {
		const int marks[] = { QUICKART_MARK + quickart_at("wifi-3"), QUICKART_MARK + quickart_at("cable"),
		                      QUICKART_MARK + quickart_at(host ? "hotspot" : "globe"), QUICKART_MARK + quickart_at("globe") };
		int count = host && !phone ? 4 : 3;
		rows[0] = (menu_row){ T(phone ? S_MENU_WIFI : S_MULTIPLAYER_NEARBY), T(phone ? S_MULTIPLAYER_TRUSTED : host ? S_MULTIPLAYER_VISIBLE : S_MULTIPLAYER_NETWORK), true };
		rows[1] = (menu_row){ T(S_QUICKRADIO_USB_CABLE), T(phone ? S_MULTIPLAYER_WEB_CABLE : S_MULTIPLAYER_CABLE), true };
		if (host) rows[2] = (menu_row){ T(S_SYSMENU_HOTSPOT), T(S_SCREENSHARE_WAY_HOT), true };
		if (!phone) rows[count - 1] = (menu_row){ T(S_MULTIPLAYER_INTERNET), T(S_MULTIPLAYER_PRIVATE), true };
		const char *note = rows[sel].value;
		for (int i = 0; i < count; i++) rows[i].value = NULL;
		rows[count] = MENU_NOTE(note);
		rows[count + 1] = MENU_NOTE(list_hints(T(S_KEYHINT_CLOSE)));
		tiles_show(a, PANEL_LIST, T(phone ? S_MULTIPLAYER_PHONE : host ? S_LINK_HOST : S_LINK_JOIN), rows, count + 2, marks, count, sel);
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

static int choose(app *a, SDL_Texture *bg, bool connection, bool host, bool phone, int sel, bool *power)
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
			int count = connection ? (host && !phone ? 4 : 3) : 2;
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
		choices(a, bg, connection, host, phone, sel, k);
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

/* The browser joins through File Transfer's real code page. The fragment
 * authenticates the WebSocket and never belongs on the address line.
 * On a Wi-Fi network that leads to zyperos.com the code is the page there,
 * which sends a phone that needs no secure page on to the handheld's. Our own
 * hotspot has no internet and a computer on the cable needs none: there the
 * code is the handheld's page, until a phone asks for the other one. The
 * address with its PIN stays under each of them. */
static void phone_code(app *a, const mp_session *s, bool network, const char *name, bool numeric)
{
	char address[64];
	bool pin = s->pin[0] != 0;
	mp_address(s, numeric ? NULL : name, address, sizeof address);
	key_hint keys[2];
	int n = 0;
	codepage page = { .title = T(S_MULTIPLAYER_PHONE), .state = CODEPAGE_WAITS,
	                  .sub = T(network ? S_MESH_WAITING : s->asked ? S_MULTIPLAYER_WEB_IPHONE : pin ? S_MULTIPLAYER_WEB_SCAN : S_MESH_STEP_PHONE),
	                  .qr = network ? hotspot_qr_text() : mp_code(s) };
	if (network) {
		page.part[page.n++] = (codepage_part){ CODEPAGE_NAME, T(S_HOTPANEL_NETWORK), hotspot_ssid(), NULL };
		page.part[page.n++] = (codepage_part){ CODEPAGE_NAME, T(S_PANEL_PASSWORD), hotspot_password(), NULL };
		page.part[page.n++] = (codepage_part){ CODEPAGE_WORDS, NULL, T(S_MESH_STEP_PHONE), NULL };
		keys[n++] = (key_hint){ "A", T(S_KEYHINT_CONNECT) };
	} else {
		if (pin) {
			page.part[page.n++] = (codepage_part){ CODEPAGE_ADDRESS, T(S_SCREENSHARE_ADDRESS), address, NULL };
			page.part[page.n++] = (codepage_part){ CODEPAGE_CELLS, T(S_PLAYER2_PIN), s->pin, NULL };
			if (name) keys[n++] = (key_hint){ "Y", numeric ? name : T(S_MULTIPLAYER_IP) };
		}
		if (s->asked) page.part[page.n++] = (codepage_part){ CODEPAGE_WORDS, NULL, T(S_MULTIPLAYER_WEB_FIRST), NULL };
		page.part[page.n++] = (codepage_part){ CODEPAGE_WORDS, NULL, T(S_MULTIPLAYER_TRUSTED), NULL };
	}
	keys[n++] = (key_hint){ "B", T(S_KEYHINT_STOP) };
	page.legend = keyhints_legend(keys, n);
	codepage_show(a, &page);
}

#ifdef ZYPEROS_DESK
static menu_row multiplayer_hot_shot(void)
{
	return (menu_row){ pose_name("ZyperOS-4268"), pose_name("10249376"), false };
}
#endif

static void status(app *a, SDL_Texture *bg, const mp_session *s, bool cable_wait, bool hot, bool network, const char *name, bool numeric, float k)
{
	menu_row rows[MP_FIRST + 8] = {0};
	const char *heading = T(S_MULTIPLAYER_ROW), *sub = NULL, *one = NULL, *two = NULL;
	const char *art = s->internet ? "globe" : "wifi-3";
	const char *code = NULL, *game = NULL, *tag = s->profile ? s->profile->tag : NULL;
	unsigned look = s->phone ? MP_PAGE_PHONE : 0;
	key_hint keys[2];
	char size[48], countdown[160], path[384], step[192];
	int n = 0, used = MP_FIRST;

	over(a, bg, k);
	if (s->stage == MP_SCAN) { phone_code(a, s, network, name, numeric); return; }
	/* Connections opens Join directly. Use the actual translated tab and
	 * row names, including the physical MENU glyph on each handheld. */
	if (s->stage == MP_WAIT && s->host && !s->phone && (!cable_wait || !hot)) {
		snprintf(path, sizeof path, "MENU > %s > %s", T(S_SYSMENU_TAB_CONNECTIONS), T(S_MULTIPLAYER_ROW));
		const char *dest = T(s->internet ? S_MULTIPLAYER_INTERNET :
		                     hot || s->nearby ? S_MULTIPLAYER_NEARBY : S_QUICKRADIO_USB_CABLE);
		snprintf(step, sizeof step, T(S_MULTIPLAYER_NEXT), dest);
		rows[MP_GUEST] = (menu_row){ path, step, false };
	}
	if (cable_wait) {
		sub = T(hot ? S_XFER_STARTING_HOTSPOT : s->phone ? S_MULTIPLAYER_WEB_CABLE : S_MULTIPLAYER_CABLE);
		art = hot ? "hotspot" : "cable";
		if (s->host && !s->phone && !hot) one = T(S_MULTIPLAYER_WAIT);
		look |= MP_PAGE_WAIT;
	} else switch (s->stage) {
	case MP_ROOMS:
		heading = T(S_MULTIPLAYER_NEARBY);
		sub = T(S_MULTIPLAYER_PICK);
		look = MP_PAGE_ROOMS | MP_PAGE_WAIT;
		for (unsigned i = 0; i < s->count; i++) {
			const mp_profile *p = s->rooms[i].profile;
			int owner = sys_at_tag(a, p->tag);
			const char *system = owner >= 0 ? a->sys.systems[owner].name : p->tag;
			rows[used++] = (menu_row){ s->rooms[i].title, s->rooms[i].number, true };
			rows[used++] = (menu_row){ p->tag, system, false };
		}
		keys[n++] = (key_hint){ "A", T(S_LINK_JOIN) };
		break;
	case MP_SCAN: break;
	case MP_WAIT:
		look |= MP_PAGE_WAIT;
		if (s->phone) {
			sub = T(S_SHARE_CHECKING);
			game = s->title;
			art = "chip";
		} else if (s->host && *s->code) {
			heading = T(s->internet ? S_MULTIPLAYER_INVITE : S_MULTIPLAYER_NEARBY);
			sub = T(s->internet ? S_MULTIPLAYER_TELL : S_LINK_WAITING);
			code = s->code;
			one = T(S_MULTIPLAYER_WAIT);
			look |= MP_PAGE_PRIVATE;
			if (hot) {
				art = "hotspot";
				look |= MP_PAGE_HOT;
				sub = T(S_MULTIPLAYER_GUEST_WIFI);
				one = NULL;
#ifdef ZYPEROS_DESK
				if (multiplayer_preview) rows[MP_NET] = multiplayer_hot_shot();
				else
#endif
					rows[MP_NET] = (menu_row){ hotspot_ssid(), hotspot_password(), false };
			}
		} else {
			sub = T(s->host ? S_LINK_WAITING : S_LINK_LOOKING);
			if (!s->nearby && !s->internet) art = "cable";
			one = T(s->host ? S_MULTIPLAYER_WAIT : S_MULTIPLAYER_JOIN_WAIT);
		}
		break;
	case MP_PAIR:
		sub = T(S_MULTIPLAYER_PAIR);
		code = s->code;
		art = "padlock";
		look |= MP_PAGE_LIVE | MP_PAGE_PRIVATE;
		one = T(S_MULTIPLAYER_GAMES);
		if (s->internet) two = T(S_MULTIPLAYER_LAG);
		keys[n++] = (key_hint){ "A", T(S_SYNC_HINT_SAME) };
		break;
	case MP_SEND:
	case MP_TAKE:
		sub = T(s->stage == MP_SEND ? S_MULTIPLAYER_SEND : S_MULTIPLAYER_TAKE);
		sys_menu_bytes(s->bytes, size, sizeof size);
		game = s->title;
		if (!s->host) tag = NULL; /* the guest may have selected another game */
		art = "share-games";
		look |= MP_PAGE_LIVE;
		one = size;
		two = T(s->phone ? S_MULTIPLAYER_WEB_COPY : S_MULTIPLAYER_TEMPORARY);
		keys[n++] = (key_hint){ "A", T(s->stage == MP_SEND ? S_SHARE_SEND : S_SHARE_RECEIVE) };
		break;
	case MP_LOBBY:
	case MP_START:
		sub = T(s->stage == MP_LOBBY ? S_MULTIPLAYER_LOBBY : S_SYNC_STARTING);
		game = s->title;
		art = "wifi-3";
		look |= MP_PAGE_LIVE;
		one = T(S_MULTIPLAYER_RADIO);
		if (s->stage == MP_LOBBY) {
			unsigned elapsed = mp_elapsed(s, plat_now_ms());
			if (elapsed >= DS_MS_HOLD_DEMO) elapsed = DS_MS_HOLD_DEMO - 1;
			snprintf(countdown, sizeof countdown, T(S_MULTIPLAYER_START_IN), (int)((DS_MS_HOLD_DEMO - elapsed + 999) / 1000));
			two = countdown;
			look |= MP_PAGE_COUNT | (elapsed << MP_TIME_SHIFT);
			keys[n++] = (key_hint){ "A", T(S_KEYHINT_START) };
		} else look |= MP_PAGE_WAIT;
		break;
	case MP_CHECK:
	case MP_TRANSFER:
	case MP_READY:
		sub = T(s->stage == MP_CHECK ? S_SHARE_CHECKING : s->stage == MP_TRANSFER ? S_MULTIPLAYER_TRANSFER : S_SYNC_STARTING);
		look |= MP_PAGE_WAIT | MP_PAGE_LIVE;
		art = s->stage == MP_READY ? (s->profile->transport == MP_RADIO ? "wifi-3" : "check") : "transfer";
		game = s->title;
		if (!s->host && s->stage != MP_READY) tag = NULL;
		if (s->phone && s->stage == MP_CHECK) one = T(S_MULTIPLAYER_TEMPORARY);
		if (s->stage == MP_READY) one = T(s->profile->transport == MP_RADIO ? S_MULTIPLAYER_RADIO : S_MULTIPLAYER_LEAVE);
		break;
	case MP_ERROR:
		sub = failure(s->error);
		art = "link-lost";
		look |= MP_PAGE_WARN;
		one = T(S_MULTIPLAYER_TEMPORARY);
		break;
	}
	keys[n++] = (key_hint){ "B", T(s->stage == MP_ERROR || s->stage == MP_ROOMS ? S_KEYHINT_CLOSE : s->stage == MP_LOBBY ? S_PANEL_CANCEL : S_KEYHINT_STOP) };
	rows[MP_HEAD] = (menu_row){ sub, keyhints_legend(keys, n), false };
	rows[MP_GAME] = (menu_row){ game, tag, false };
	rows[MP_NOTE] = (menu_row){ one, two, false };
	rows[MP_ART] = (menu_row){ art, code, false };
	panel_show(a, PANEL_MULTIPLAYER, heading, rows, used, s->selected, 0, look, NULL, false, 0, NULL);
#ifdef ZYPEROS_DESK
	desk_note_focus(heading, s->stage == MP_ROOMS ? (int)s->selected : -1, sub);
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
	/* Standalone --zypernet does not draw the share sign. End both
	 * senders before it takes the display. DS uses the resident above. */
	screenshare_leave(SCREENSHARE_WAY_NO_SIGN);
	uisound_release();
	bgm_hold(BGM_HOLD_GAME, true);
	aout_before_launch();
	screenshare_leave_finish();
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

/* Only this object owns a live broker and its network. A solo game
 * stays paused through setup. Its clean STOP transfers play, never a
 * second connection, a second copy of the cartridge or a second prompt. */
typedef struct {
	mp_session session;
	unsigned claim;
	sharecable cable;
	webway web;
	bool hot;
} mp_room;

static void room_close(mp_room *room)
{
	mp_end(&room->session);
	mdns_drop_idle(room->claim);
	if (room->web.kind == WEBWAY_CABLE) webway_close(&room->web);
	if (room->cable.ops) sharecable_tick(&room->cable, false);
	if (room->hot) hotspot_release(HOT_MULTIPLAYER);
	*room = (mp_room){0};
}

static void play_result(app *a, int result)
{
	if (result && a->running && !plat_run_power_pressed() && !want_quit) {
		const char *why = result == 5 ? T(S_LINK_LOST) : result == 6 ? T(S_MULTIPLAYER_SYNC)
		                 : T(S_MULTIPLAYER_CONTENT);
		result_message(a, T(S_MULTIPLAYER_ROW), why);
	}
}

static void fresh_draw(app *a, SDL_Texture *bg, bool restart, mp_action mode,
                       const char *title, const char *tag, float k);

/* These are local capabilities. Room creation, device discovery and QR
 * invitations start only after the player chooses that connection. */
static const char *link_error(int way, bool phone)
{
	char ip[16];
	if (share_busy() || g_xs.on) return g_xs.on ? T(S_SHARE_BUSY_TRANSFER) : share_busy_text();
	if (way == 1) {
		if (phone ? !shareusb_available() : !sharecable_port_can()) return T(S_MULTIPLAYER_NO_USB);
	} else if (way == 2) {
		if (link_holds_radio() || share_holds_radio() || screenshare_running() ||
		    (sshlink_running() == SSHLINK_NET && sshlink_sessions() > 0)) return T(S_MULTIPLAYER_BUSY);
		if (!hotspot_available()) return T(S_XFER_HOTSPOT_FAILED);
	} else if (!webway_net_addr(ip, sizeof ip)) return T(S_MULTIPLAYER_NETWORK);
	return NULL;
}

static void connection_problem(app *a, gm_ctx *menu, const char *text)
{
	if (menu) result_message_over(a, T(S_MULTIPLAYER_ROW), text, &menu->st, menu);
	else result_message(a, T(S_MULTIPLAYER_ROW), text);
}

static bool session(app *a, gm_ctx *menu, mp_room *keep, bool host, int way, const char *tag, const char *rom, const char *title, const mp_route *route, bool *power)
{
	SDL_Texture *bg = menu ? menu->bg : NULL;
	mp_session s = { .host = host, .fd = -1, .phone = route->web != NULL,
	                 .internet = route->relay != NULL, .nearby = route->nearby };
	webway cable_web = {0};
	bool phone = s.phone, network = phone && way == 2, numeric = false;
	unsigned claim = 0;
	const char *iface = way == 1 ? "usb0" : "wlan0";
	sharecable cable = {0};
	char self[16] = "", peer[16] = "";
	bool launched = false, started = false, shown = false;
	float k;
	int lv = panel_open(), result = 0;
	mp_consent consent = { .needed = keep != NULL };

	bool usb = way == 1, hot = way == 2;
	if (hot && !hotspot_acquire(HOT_MULTIPLAYER)) {
		panel_close(a, lv, true);
		connection_problem(a, menu, T(S_XFER_HOTSPOT_FAILED));
		return false;
	}
	if (usb && phone) webway_open(&cable_web, HOT_MULTIPLAYER, WEBWAY_CABLE);
	else if (usb) sharecable_use(&cable, &sharecable_port_ops);
	multiplayer_panel_fresh();
	flush_buttons(a);
	while (input(a, power, s.stage == MP_TRANSFER)) {
		if (!panel_frame(a, lv, &k)) continue;
		tick_theme(a);
		mp_stage before = s.stage;
		uint8_t cursor = s.count ? s.rooms[s.selected].id : 0;
		if (usb && phone) {
			if (!shareusb_address(plat_cable_addr(), self, sizeof self)) {
				*self = 0;
				if (started) { s.stage = MP_ERROR; s.error = MP_NETWORK; }
			}
		} else if (usb) {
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
				s.way = usb ? MP_CABLE_WAY : hot ? MP_HOTSPOT_WAY : MP_NETWORK_WAY;
				if (phone) claim = mdns_take_idle_on(iface, self, !usb);
				if (phone && s.way == MP_NETWORK_WAY) mp_page_ask(s.dir);
			}
		}
		mp_poll(&s);
		if (s.stage > MP_SCAN) mp_page_end();
		else if (mp_page_there()) s.there = true;
		if (s.again[0]) {
			if (hot) hotspot_again(s.again);
			s.again[0] = 0;
		}
		/* Only a live peer can reach this question. Keep processing link
		 * loss and cancellation while the player reads it. Never apply
		 * the same A press to the following Pair or Send prompt. */
		if (mp_ask_restart(&consent, s.stage, phone, shown, a->in.pressed[IN_ACCEPT])) {
			if (!consent.needed) uisound_play(DS_SOUND_ACCEPT);
			fresh_draw(a, bg, true, phone ? MP_WEB : MP_HANDHELDS, title, tag, k);
			show(a);
			shown = consent.needed && snap_shown() == lv;
			continue;
		}
		const char *name = NULL;
		if (phone) {
			mdns_poll(plat_now_ms());
			name = mdns_ready_name_on(iface, self);
			if (shown && before == MP_SCAN && s.stage == MP_SCAN && !network && s.pin[0] && name &&
			    a->in.pressed[IN_Y]) {
				numeric = !numeric;
				uisound_play(DS_SOUND_MOVE);
			}
		}
		if (network && s.stage == MP_SCAN &&
		    (hotspot_phones() > 0 || (before == MP_SCAN && shown && a->in.pressed[IN_ACCEPT]))) {
			network = false;
			uisound_play(DS_SOUND_ACCEPT);
		}
		if (before == MP_ROOMS && s.stage == MP_ROOMS) {
			int step = in_repeat_axis(&a->in, IN_UP, IN_DOWN);
			if (step) {
				int next = (int)s.selected + step;
				if (a->in.pressed[step < 0 ? IN_UP : IN_DOWN]) next = (next + (int)s.count) % (int)s.count;
				else if (next < 0 || next >= (int)s.count) next = (int)s.selected;
				step_sound(a, step < 0 ? IN_UP : IN_DOWN, s.selected, next);
				s.selected = (unsigned)next;
			} else if (shown && cursor == s.rooms[s.selected].id && a->in.pressed[IN_ACCEPT] && mp_pick(&s)) uisound_play(DS_SOUND_ACCEPT);
		}
		/* Only a fresh press on a question the player saw can accept it.
		 * Comparing codes never accepts the following game transfer. */
		if (shown && before == s.stage && a->in.pressed[IN_ACCEPT] &&
		    (s.stage == MP_PAIR || s.stage == MP_SEND || s.stage == MP_TAKE)) {
			if (mp_accept(&s)) uisound_play(DS_SOUND_ACCEPT);
		}
		/* Input has already handled B, POWER and HOME. Start timing only
		 * after the verified lobby, never on a transfer or pairing prompt. */
		if (mp_countdown(&s, plat_now_ms(), shown && before == MP_LOBBY, a->in.pressed[IN_ACCEPT]))
			uisound_play(DS_SOUND_ACCEPT);
		status(a, bg, &s, !started, hot, network, name, numeric, k);
		show(a);
		shown = snap_shown() == lv;
		if (s.stage == MP_READY) {
			/* Even a malformed broker sequence cannot stop a solo game
			 * without explicit consent and a verified session. */
			if (consent.needed) break;
			mp_poll(&s);
			if (s.stage != MP_READY) continue;
			launched = true;
			if (!keep) result = play(a, &s);
			break;
		}
	}
	mp_page_end();
	mp_room room = { .session = s, .claim = claim, .cable = cable, .web = cable_web, .hot = hot };
	if (launched && keep) *keep = room;  /* move the open session across STOP */
	else room_close(&room);
	panel_close(a, lv, !a->running || launched);
	if (launched) play_result(a, result);
	return launched;
}

static bool handhelds(app *a, gm_ctx *menu, mp_room *keep, const system_cfg *system, const game_entry *game, bool phone)
{
	SDL_Texture *bg = menu ? menu->bg : NULL;
	char rom[LIB_PATH * 3];
	bool launched = false, power = false;
	int role = game ? 0 : 1, way = 0;
	const char *tag = game ? system->tag : NULL;
	if (game) {
		int n = snprintf(rom, sizeof rom, "%s/%s/%s", game_roms_root(system, game),
		                 game_folder(system, game), game->file);
		if (n < 1 || (size_t)n >= sizeof rom || !mp_supported(tag, game->file)) return false;
	}
	if (share_busy() || g_xs.on) {
		connection_problem(a, menu, g_xs.on ? T(S_SHARE_BUSY_TRANSFER) : share_busy_text());
		return false;
	}
	/* Connections opens Join directly so a guest needs no library entry. */
	bool select_role = game && !phone;
	while (a->running && !g_menu_closing && !want_quit) {
		if (select_role) {
			role = choose(a, bg, false, true, false, role, &power);
			if (role < 0) break;
		}
		select_role = false;
		int pick = choose(a, bg, true, !role, phone, role && way == 2 ? 0 : role && way == 3 ? 2 : way, &power);
		if (pick < 0) {
			if (!game || phone || power) break;
			select_role = true;
			continue;
		}
		way = role && pick == 2 ? 3 : pick;
		const char *reason = link_error(way, phone);
		if (reason) {
			connection_problem(a, menu, reason);
			if (plat_run_power_pressed()) break;
			continue;
		}
		char endpoint[22] = {0}, invite[9] = {0};
		mp_route route = { .nearby = !phone && (way == 0 || way == 2),
		                   .label = game ? game->title : NULL,
		                   .web = phone ? P_WEB : NULL, .lang = lang_code(i18n_lang()), .hotspot = way == 2 };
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
		launched = session(a, menu, keep, !role, way, tag, game ? rom : NULL, game ? game->title : NULL, &route, &power);
		wipe(invite, sizeof invite);
		if (launched || power || keep) break;
	}
	if (plat_run_power_pressed()) power = true;
	flush_buttons(a);
	if (a->running && power) {
		if (keep) plat_note_power_pressed();
		else power_off(a);
	}
	return launched;
}

/* A multiplayer action on an existing game cannot replace the core under
 * it. Keep the full game identity until normal STOP/EXIT returns the display
 * and commits the old game's saves. Never use a moved shelf cursor. */
static struct {
	mp_action mode;
	mp_room room;
	webway stream;
	char tag[CFG_STR];
	game_entry game;
} next_game;

static bool shared_console(const char *tag)
{
	const mp_profile *p = mp_system(tag);
	return p && p->transport == MP_SHARED;
}

static bool wireless(const char *tag)
{
	const mp_profile *p = mp_system(tag);
	return p && p->transport == MP_RADIO;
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
	rows[n++] = (menu_row){ T(S_MULTIPLAYER_PHONE), T(wireless(tag) ? S_MULTIPLAYER_REMOTE_DS : S_MULTIPLAYER_BROWSER), true };
	if (!wireless(tag)) rows[n++] = (menu_row){ T(S_MULTIPLAYER_CONTROLLER), T(together ? S_PLAYER2_USB_HOW : S_MULTIPLAYER_SPLIT), true };
	if (link)
		rows[n++] = (menu_row){ T(S_LINK_ROW), T(S_MULTIPLAYER_LINK_NOTE), true };
	else if (together && p2_same_offered(tag))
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
	int lv = panel_open(), n = wireless(tag) ? 2 : (link || (shared_console(tag) && p2_same_offered(tag))) ? 4 : 3;
	mp_action picked = MP_BACK;
	if (g_in_game_menu) multiplayer_hint_dismiss();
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

static void fresh_draw(app *a, SDL_Texture *bg, bool restart, mp_action mode,
                       const char *title, const char *tag, float k)
{
	menu_row rows[MP_FIRST] = {0};
	key_hint h[] = { { "A", T(restart ? S_MULTIPLAYER_PROCEED : S_KEYHINT_START) }, { "B", T(S_PANEL_CANCEL) } };
	const char *question = T(restart ? S_MULTIPLAYER_RESTART : S_MULTIPLAYER_FRESH);
	const char *mark = mode == MP_PASS ? "take-turns" : "pad";
	unsigned look = mode == MP_HANDHELDS ? 0 : mode == MP_WEB ? MP_PAGE_PHONE : MP_PAGE_SINGLE;
	rows[MP_HEAD] = (menu_row){ question, keyhints_legend(h, 2), false };
	rows[MP_GAME] = (menu_row){ title, tag, false };
	rows[MP_ART].label = mark;
	rows[MP_NOTE] = (menu_row){ T(restart ? S_MULTIPLAYER_SOLO : S_MULTIPLAYER_GAMES), T(S_MULTIPLAYER_TEMPORARY), false };
	over(a, bg, k);
	panel_show(a, PANEL_MULTIPLAYER, T(S_MULTIPLAYER_ROW), rows, MP_FIRST, 0, 0, look, NULL, false, 0, NULL);
#ifdef ZYPEROS_DESK
	desk_note_focus(T(S_MULTIPLAYER_ROW), -1, question);
#endif
}

static bool fresh(app *a, SDL_Texture *bg, bool restart, mp_action mode, const system_cfg *s, const game_entry *g, bool *power)
{
	int lv = panel_open();
	bool ok = false, shown = false;
	float k;

	flush_buttons(a);
	while (input(a, power, false)) {
		if (shown && a->in.pressed[IN_ACCEPT]) {
			uisound_play(DS_SOUND_ACCEPT);
			ok = true;
			break;
		}
		if (!panel_frame(a, lv, &k)) continue;
		tick_theme(a);
		fresh_draw(a, bg, restart, mode, g->title, s->tag, k);
		show(a);
		shown = snap_shown() == lv;
	}
	panel_close(a, lv, !a->running);
	return ok;
}

static bool installed(const char *root, const char *name, int mode)
{
	char file[LIB_PATH * 2];
	int n = snprintf(file, sizeof file, "%s/%s", root, name);
	return n > 0 && (size_t)n < sizeof file && access(file, mode) == 0;
}

/* The resident must remain the owner of the solo game. Check resources
 * here without loading another core, creating a save or changing a port. */
static const char *resources(const system_cfg *sys, mp_action action)
{
	const mp_profile *p = mp_system(sys->tag);
	bool radio = p && p->transport == MP_RADIO;
	bool network = action == MP_HANDHELDS || radio;
	if (action == MP_PAD && plat_usb_pad() <= 0) return T(S_PLAYER2_USB_NONE);
	if (!p || !core_ready(sys, p->core) || (network && !installed(P_ROOT, "zypernet", X_OK)) ||
	    ((!network || radio) && !plat_resident_temporary()) || (radio && !plat_resident_radio()))
		return T(S_MULTIPLAYER_UNAVAILABLE);
	if (action == MP_WEB) {
		if (!installed(P_WEB, "play/index.html", R_OK)) return T(S_MULTIPLAYER_UNAVAILABLE);
		if (radio) {
			if (!installed(P_WEB, "ds/ds.js", R_OK) || !installed(P_WEB, "ds/ds.wasm", R_OK))
				return T(S_MULTIPLAYER_UNAVAILABLE);
		} else if (!plat_player2() || !installed(P_ROOT, "p2d", X_OK)) return T(S_MULTIPLAYER_UNAVAILABLE);
	}
	if (link_medium_now() != LINK_NONE || p2_link_on() != P2_NO_LINK) return T(S_MULTIPLAYER_BUSY);
	return NULL;
}

/* A streamed guest cannot attach until the linked core starts. Hold
 * the selected network (including a real USB data link) across the
 * question and the save. The Player 2 page takes its own reference. */
static bool stream_ready(webway *w)
{
	char ip[16];
	if (w->kind == WEBWAY_CABLE) return shareusb_address(plat_cable_addr(), ip, sizeof ip);
	if (!webway_hot(w)) return webway_net_addr(ip, sizeof ip);
	webway_poll(w);
	return w->hs == HOTSPOT_UP;
}

static bool prepare_stream(app *a, SDL_Texture *bg, webway *w, bool *power)
{
	if (w->kind == WEBWAY_WIFI) return true;
	int lv = panel_open();
	mp_session s = { .host = true, .phone = true, .fd = -1 };
	bool ready = false;
	float k;
	flush_buttons(a);
	while (input(a, power, false)) {
		if (!panel_frame(a, lv, &k)) continue;
		if (stream_ready(w)) { ready = true; break; }
		if (w->failed) { s.stage = MP_ERROR; s.error = MP_NETWORK; }
		status(a, bg, &s, !w->failed, webway_hot(w), false, NULL, false, k);
		show(a);
	}
	panel_close(a, lv, !a->running);
	return ready;
}

mp_action multiplayer_ingame(app *a, gm_ctx *menu, const system_cfg *sys,
                              const game_entry *g, bool link)
{
	bool power = false;
	int at = 0;
	SDL_Texture *bg = menu->bg;
	mp_action mode = hub(a, bg, sys->tag, link, &at, &power);
	if (power) { plat_note_power_pressed(); return MP_QUIT; }
	if (mode == MP_BACK || mode == MP_QUIT || mode == MP_LINK) return mode;
	/* Adding a second controller to a shared console never closes play. */
	if (shared_console(sys->tag) && mode != MP_HANDHELDS) {
		if ((mode == MP_WEB && !p2_offered(sys->core, plat_player2())) ||
		    (mode == MP_PAD && plat_usb_pad() < 0)) {
			connection_problem(a, menu, T(S_MULTIPLAYER_UNAVAILABLE));
			return MP_BACK;
		}
		return mode;
	}

	const char *problem = resources(sys, mode);
	if (problem) {
		connection_problem(a, menu, problem);
		return MP_BACK;
	}
	webway *stream = &next_game.stream;
	if (mode == MP_HANDHELDS || wireless(sys->tag)) {
		if (!handhelds(a, menu, &next_game.room, sys, g, mode == MP_WEB))
			return plat_run_power_pressed() ? MP_QUIT : MP_BACK;
	} else {
		/* A linked game with a streamed second view needs a fresh core
		 * before it can send pictures. Check the chosen path on both
		 * sides of the question and use that same path at launch. */
		int way = -1;
		if (mode == MP_WEB) {
			way = choose(a, bg, true, true, true, 0, &power);
			if (way < 0) goto back;
			problem = link_error(way, true);
			if (problem) goto back;
			webway_kind kind = way == 0 ? WEBWAY_WIFI : way == 1 ? WEBWAY_CABLE : WEBWAY_HOTSPOT;
			if (!webway_open(stream, HOT_MULTIPLAYER, kind)) {
				problem = T(S_XFER_HOTSPOT_FAILED);
				goto back;
			}
			if (!prepare_stream(a, bg, stream, &power)) goto back;
		}
		if (!fresh(a, bg, true, mode, sys, g, &power)) goto back;
		problem = resources(sys, mode);
		if (!problem && way >= 0 && !stream_ready(stream)) problem = T(S_MULTIPLAYER_FAILED);
		if (problem) goto back;
	}
	next_game.game = *g;
	snprintf(next_game.tag, sizeof next_game.tag, "%s", sys->tag);
	next_game.mode = mode;
	return MP_QUIT;

back:
	webway_close(stream);
	if (power) { plat_note_power_pressed(); return MP_QUIT; }
	if (problem) connection_problem(a, menu, problem);
	return MP_BACK;
}

static bool open_mode(app *a, const system_cfg *s, const game_entry *g, mp_action action, webway *ready)
{
	if (action == MP_HANDHELDS || (action == MP_WEB && wireless(s->tag)))
		return handhelds(a, NULL, NULL, s, g, action == MP_WEB);
	return multiplayer_local(a, s, g, action == MP_WEB ? MP_PHONE : action == MP_PAD ? MP_USB : MP_TURNS, ready);
}

void multiplayer_after_game(app *a, bool clean_stop)
{
	mp_action mode = next_game.mode;
	next_game.mode = MP_BACK;
	if (mode == MP_BACK) return;
	mp_room *room = &next_game.room;
	bool connected = room->session.stage == MP_READY;
	int result = 0;
	if (!clean_stop || !a->running || want_quit || plat_run_power_pressed()) goto done;
	int owner = sys_at_tag(a, next_game.tag);
	if (owner < 0) goto done;
	const system_cfg *s = &a->sys.systems[owner];
	if (strcmp(s->tag, next_game.tag) || card2_shelf_deny(&next_game.game)) goto done;
	g_menu_closing = false;
	if (connected) {
		mp_poll(&room->session);
		if (room->session.stage == MP_READY) result = play(a, &room->session);
		else result_message(a, T(S_MULTIPLAYER_ROW), T(S_MULTIPLAYER_CLOSED));
	} else if (mode == MP_WEB && !stream_ready(&next_game.stream))
		result_message(a, T(S_MULTIPLAYER_ROW), T(S_MULTIPLAYER_FAILED));
	else open_mode(a, s, &next_game.game, mode, mode == MP_WEB ? &next_game.stream : NULL);
done:
	webway_close(&next_game.stream);
	if (connected) room_close(room);
	play_result(a, result);
}

bool multiplayer_page(app *a, const system_cfg *system, const game_entry *game)
{
	if (!game) return handhelds(a, NULL, NULL, NULL, NULL, false);
	bool power = false;
	int at = 0;
	while (a->running && !want_quit && !g_menu_closing && !power) {
		mp_action mode = hub(a, NULL, system->tag, false, &at, &power);
		if (mode == MP_BACK) break;
		if (mode != MP_HANDHELDS && !wireless(system->tag)) {
			if (mode == MP_PAD && plat_usb_pad() <= 0) {
				result_message(a, T(S_MULTIPLAYER_ROW), T(S_PLAYER2_USB_NONE));
				continue;
			}
			if (!fresh(a, NULL, false, mode, system, game, &power)) continue;
		}
		if (open_mode(a, system, game, mode, NULL)) return true;
	}
	flush_buttons(a);
	if (a->running && power) power_off(a);
	return false;
}

void multiplayer_shot(app *a, const char *kind)
{
	mp_session s = { .host = true, .profile = mp_system("NDS"), .title = "Sky Racers", .bytes = 4194304 };
	snprintf(s.code, sizeof s.code, "%.4s %.4s", pose_code("4268"), pose_code("1093"));
	/* Match the result panels from play_result, connection_problem and
	 * the in-game Link Cable path, without starting a connection. */
	static const struct { const char *kind; str_id title, reason; } results[] = {
		{ "sync",        S_MULTIPLAYER_ROW, S_MULTIPLAYER_SYNC },
		{ "no-usb",      S_MULTIPLAYER_ROW, S_MULTIPLAYER_NO_USB },
		{ "busy",        S_MULTIPLAYER_ROW, S_MULTIPLAYER_BUSY },
		{ "unavailable", S_MULTIPLAYER_ROW, S_MULTIPLAYER_UNAVAILABLE },
		{ "no-link",     S_LINK_ROW,        S_MULTIPLAYER_NO_LINK },
	};
	for (size_t i = 0; i < sizeof results / sizeof *results; i++)
		if (!strcmp(kind, results[i].kind)) {
			result_preview(a, T(results[i].title), T(results[i].reason));
			return;
		}
	if (!strcmp(kind, "server")) {
		backdrop(a, 1);
		kb_preview(a->r, T(S_MULTIPLAYER_SERVER), "", 0, 0, 0);
		return;
	}
	if (!strncmp(kind, "hub", 3)) {
		const char *tag = strstr(kind, "n64") ? "N64" : strstr(kind, "ds") ? "NDS" : strstr(kind, "gba") ? "GBA" : strstr(kind, "gb") ? "GBC" : "NES";
		int item = strstr(kind, "phone") ? 1 : strstr(kind, "pad") ? 2 : strstr(kind, "link") ? 3 : 0;
		hub_draw(a, NULL, tag, !strcmp(kind, "hub-gb") || !strcmp(kind, "hub-gblink"), item, 1);
		return;
	}
	if (!strcmp(kind, "host") || !strcmp(kind, "join")) {
		choices(a, NULL, false, true, false, !strcmp(kind, "join"), 1);
		return;
	}
	if (!strcmp(kind, "wifi") || !strcmp(kind, "usb")) {
		choices(a, NULL, true, true, false, !strcmp(kind, "usb"), 1);
		return;
	}
#ifdef ZYPEROS_DESK
	if (!strcmp(kind, "paused")) { multiplayer_local_shot(a); return; }
#endif
	if (!strncmp(kind, "restart", 7) || !strcmp(kind, "fresh")) {
		mp_action action = strstr(kind, "phone") ? MP_WEB : strstr(kind, "pad") ? MP_PAD : MP_HANDHELDS;
		fresh_draw(a, NULL, strcmp(kind, "fresh") != 0, action, s.title, action == MP_PAD ? "GBA" : "NDS", 1);
		return;
	}
	if (!strcmp(kind, "webcable")) { choices(a, NULL, true, true, true, 1, 1); return; }
	if (!strcmp(kind, "guest")) { choices(a, NULL, true, false, false, 0, 1); return; }
	if (!strcmp(kind, "internet")) { choices(a, NULL, true, true, false, 3, 1); return; }
	if (!strcmp(kind, "webway")) { choices(a, NULL, true, true, true, 0, 1); return; }
	if (!strcmp(kind, "rooms") || !strcmp(kind, "full")) {
		s.stage = MP_ROOMS;
		s.count = !strcmp(kind, "full") ? 4 : 3;
		strcpy(s.rooms[0].title, "Sky Racers");
		strcpy(s.rooms[1].title, "Pocket Rally");
		strcpy(s.rooms[2].title, "Star Quest");
		strcpy(s.rooms[3].title, "River Run and the Lost Lighthouse: Special Edition");
		s.rooms[0].profile = mp_system("NDS");
		s.rooms[1].profile = mp_system("GBA");
		s.rooms[2].profile = mp_system("SFC");
		s.rooms[3].profile = mp_system("GB");
		const char *numbers[] = { pose_code("4268"), pose_code("7180"), pose_code("9136"), pose_code("1067") };
		for (unsigned i = 0; i < s.count; i++)
			snprintf(s.rooms[i].number, sizeof s.rooms[i].number, "%.4s", numbers[i]);
	}
	if (!strcmp(kind, "lobby")) s.stage = MP_LOBBY;
	if (!strcmp(kind, "online")) { s.stage = MP_LOBBY; s.internet = true; }
	if (!strcmp(kind, "invite")) s.internet = true;
	if (!strcmp(kind, "pair")) s.stage = MP_PAIR;
	if (!strcmp(kind, "internet-pair")) { s.stage = MP_PAIR; s.internet = true; }
	if (!strcmp(kind, "send")) s.stage = MP_SEND;
	if (!strcmp(kind, "take")) s.stage = MP_TAKE;
	if (!strcmp(kind, "transfer")) s.stage = MP_TRANSFER;
	if (!strcmp(kind, "closed")) { s.stage = MP_ERROR; s.error = MP_DECLINED; }
	if (!strcmp(kind, "content")) { s.stage = MP_ERROR; s.error = MP_CONTENT; }
	if (!strcmp(kind, "core")) { s.stage = MP_ERROR; s.error = MP_INCOMPATIBLE; }
	if (!strcmp(kind, "ready")) { s.stage = MP_READY; s.profile = mp_system("NES"); }
	if (!strcmp(kind, "hot")) s.code[4] = 0;
	if (!strcmp(kind, "lost")) { s.stage = MP_ERROR; s.error = MP_NETWORK; }
	if (!strcmp(kind, "looking")) s.host = false;
	if (!strcmp(kind, "waiting")) s.code[0] = 0;
	if (!strcmp(kind, "nearby")) { s.nearby = true; s.code[4] = 0; }
	if (!strcmp(kind, "scan") || !strcmp(kind, "manual") || !strcmp(kind, "iphone")) {
		s.phone = true; s.stage = MP_SCAN;
		s.asked = !strcmp(kind, "iphone");
		s.there = true;
		s.port = 80;
		snprintf(s.ip, sizeof s.ip, "%.15s", pose_name("192.168.1.42"));
		snprintf(s.url, sizeof s.url, "%s", pose_name("http://192.168.1.42/ds/#0123456789abcdef0123456789abcdef"));
		snprintf(s.secure, sizeof s.secure, "%s", pose_name(MP_PAGE "AQYAwKgBKgBQ3EwBI0VniavN7wEjRWeJq83vASNFZ4mrze8BI0VniavN7wEjRWeJq83vASNFZ4mrze8"));
		snprintf(s.pin, sizeof s.pin, "%.4s%.4s", pose_code("4015"), pose_code("8247"));
	}
	if (!strcmp(kind, "webready")) { s.phone = true; s.stage = MP_LOBBY; }
	if (!strcmp(kind, "websend")) { s.phone = true; s.stage = MP_SEND; }
	if (s.stage == MP_LOBBY) { s.counting = true; s.since = plat_now_ms() - 1240u; }
	status(a, NULL, &s, !strcmp(kind, "cable"), !strcmp(kind, "hot"), false, "zyperos.local", !strcmp(kind, "manual"), 1);
}

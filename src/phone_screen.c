/* SPDX-License-Identifier: GPL-3.0-only */
/* See phone_screen.h. */
#include "phone_screen.h"

#include <stdio.h>
#include <string.h>

#include "aout_route.h"
#include "codepage.h"
#include "device/desk.h"
#include "i18n.h"
#include "keyhints.h"
#include "levels.h"
#include "panel.h"
#include "filelink.h"
#include "platform.h"
#include "posename.h"
#include "private.h"
#include "taskhold.h"
#include "uisound.h"
#include "webway.h"
#include "zyperdraw.h"

typedef struct {
	app *a;
	char addr[48], url[160];
	bool video, sending;
	int sent;
} phone_page;

bool phone_takes(const char *path)
{
	bool video;

	return filelink_type(path, &video) != NULL;
}

static void draw(const phone_page *p)
{
	const bool net = p->addr[0] != '\0';
	codepage c = { .title = T(S_ALBUM_TO_PHONE), .qr = p->url };
	key_hint key[2];
	int n = 0;

	if (!net) {
		c.sub = T(S_ALBUM_PHONE_NO_WIFI);
		c.state = CODEPAGE_WARN;
		c.part[c.n++] = (codepage_part){ CODEPAGE_WORDS, NULL, T(S_ALBUM_PHONE_NO_WIFI_DO), NULL };
	} else {
		c.sub = T(p->sending ? S_ALBUM_PHONE_SENDING : p->sent ? S_ALBUM_PHONE_SENT : S_ALBUM_PHONE_WAITS);
		c.state = p->sending || !p->sent ? CODEPAGE_WAITS : CODEPAGE_HERE;
		c.part[c.n++] = (codepage_part){ CODEPAGE_STEP, NULL, T(S_ALBUM_PHONE_SCAN), NULL };
		c.part[c.n++] = (codepage_part){ CODEPAGE_STEP, NULL, T(S_ALBUM_PHONE_OPEN), NULL };
		c.part[c.n++] = (codepage_part){ CODEPAGE_STEP, NULL, T(p->video ? S_ALBUM_PHONE_KEEP_VIDEO : S_ALBUM_PHONE_KEEP_PICTURE), NULL };
		c.part[c.n++] = (codepage_part){ CODEPAGE_WORDS, NULL, T(S_ALBUM_PHONE_WHILE), NULL };
	}
	key[n++] = (key_hint){ "B", T(S_GAMES_BACK) };
	if (!net) key[n++] = (key_hint){ "A", T(S_MENU_WIFI) };
	c.legend = keyhints_legend(key, n);
	private_mark();         /* the link is the picture's for whoever has it */
	codepage_draw(p->a, &c, anim_now());
}

static void base(app *a, void *ctx)
{
	(void)a;
	draw(ctx);
}

/* The network came, went, or is another: the code is of the address there is */
static void look(phone_page *p)
{
	char now[sizeof p->addr];

	if (!webway_net_addr(now, sizeof now)) now[0] = '\0';
	if (!strcmp(now, p->addr)) return;
	snprintf(p->addr, sizeof p->addr, "%s", now);
	p->url[0] = '\0';
	if (now[0]) filelink_url(now, p->url, sizeof p->url);
	redraw_now();
}

void phone_screen(app *a, const char *path)
{
	phone_page p = { .a = a };
	void (*was_page)(app *, void *) = g_base_page;
	void *was_ctx = g_base_ctx;
	int lv;

	/* One server: File Transfer's makes way, or the player keeps it */
	if (!xs_make_way(a)) return;
	(void)filelink_type(path, &p.video);
	if (!filelink_open(path)) {
		uisound_play(DS_SOUND_DENY);
		result_message(a, T(S_ALBUM_TO_PHONE), T(S_ALBUM_PHONE_FAILED));
		return;
	}
	uisound_play(DS_SOUND_ACCEPT);
	lv = panel_base();
	g_base_page = base;
	g_base_ctx = &p;
	while (!want_quit && a->running) {
		plat_input_poll(&a->in);
		mp4_poll();
		aout_apply(false);
		if (a->in.quit_requested) { a->running = false; break; }
		if (plat_display_changed()) { display_handoff(a); break; }
		if (a->in.pressed[IN_POWER] || idle_due(a)) { power_off(a); break; }
		page_select(a, NULL);
		if (!filelink_on()) break;              /* File Transfer was opened there, and has the server */
		levels_keys(&a->in, BOOST_HIDE);
		if (menu_leaving(a) && menu_closing()) break;
		if (a->in.pressed[IN_BACK]) { uisound_play(DS_SOUND_BACK); break; }
		if (a->in.pressed[IN_ACCEPT] && !p.addr[0]) {
			uisound_play(DS_SOUND_ACCEPT);
			wifi_screen(a);
			if (g_menu_closing || !a->running) break;
		}
		look(&p);
		p.sending = filelink_poll();
		p.sent = filelink_sent();
		if (p.sending) task_note(TASK_TRANSFER, plat_now_ms());
		tick_tint(a);
		tick_theme(a);
		draw(&p);
#ifdef ZYPEROS_DESK
		desk_note_focus("Send to Phone", p.sent, !p.addr[0] ? "no wifi" : p.sending ? "sending" : p.sent ? "sent" : p.url);
#endif
		panel_leave_draw(a, 0);
		plat_draw_osd(a->r);
		plat_present();
		ui_frame_rest(p.sending ? 4 : 16);
	}
	filelink_close();
	mm_close(lv, anim_now(), 0, g_menu_closing);
	g_base_page = was_page;
	g_base_ctx = was_ctx;
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
}

void phone_preview(app *a, int state)
{
	phone_page p = { .a = a, .sending = state == 1, .sent = state == 2, .video = state == 4 };

	if (state == 5) {
		result_preview(a, T(S_ALBUM_TO_PHONE), T(S_ALBUM_PHONE_FAILED));
		return;
	}

	if (state != 3) {
		snprintf(p.addr, sizeof p.addr, "%s", pose_name("192.168.1.42"));
		snprintf(p.url, sizeof p.url, "%s", pose_name("http://192.168.1.42:8180/to-phone/k7m2qx9dt4hw8pzn"));
	}
	draw(&p);
}

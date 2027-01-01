/* SPDX-License-Identifier: GPL-3.0-only */
#include "player2.h"

#include "aout_route.h"
#include "card2io.h"
#include "app.h"
#include "hare.h"
#include "ingame_screen.h"
#include "keyhints.h"
#include "look.h"
#include "localaddress.h"
#include "mdns.h"
#include "notice.h"
#include "noticeq.h"
#include "sha1.h"
#include "p2.h"
#include "link.h"
#include "multiplayer.h"
#include "zypernet/hint.h"
#include "p2share.h"
#include "panel.h"
#include "hotspotuse.h"
#include "sharefront.h"
#include "shareusb.h"
#include "shareview_screen.h"
#include "spawn.h"
#include "sshlink.h"
#include "uisound.h"
#include "usblink.h"
#include "usbport.h"
#include "webtheme.h"
#include "wipe.h"
#include "zyperdraw.h"
#include "levels.h"
#include "linebreak.h"
#include "p2d/door.h"
#include "private.h"
#ifdef ZYPEROS_DESK
#include "device/desk.h"
#endif

#include <SDL.h>
#include <SDL_image.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

/* The way last started on each network (p2.h's p2_way_of), on this handheld */
#define P2_WAY_KEY  "p2.way"
#define P2_WAYS_BUF 512                 /* 8 lines of a letter, 32 bytes and a break */
#define P2_LOOK_MS  200

bool g_shot_p2;
static struct { p2_choice who; p2_state st; } shot;

bool player2_shot_parse(const char *kind)
{
	static const struct { const char *kind; p2_choice who; p2_state st; } KINDS[] = {
		{ "off",       P2_CHOICE_OFF,   P2_OFF },
		{ "waiting",   P2_CHOICE_PHONE, P2_WAITING },
		{ "connected", P2_CHOICE_PHONE, P2_CONNECTED },
		{ "turns",     P2_CHOICE_SAME,  P2_OFF },
		{ "usb",       P2_CHOICE_USB,   P2_OFF },
	};
	size_t i;

	for (i = 0; i < sizeof KINDS / sizeof KINDS[0]; i++)
		if (!strcmp(kind, KINDS[i].kind)) {
			g_shot_p2 = true;
			shot.who = KINDS[i].who;
			shot.st = KINDS[i].st;
			return true;
		}
	return false;
}

/* What the in-game menu's row says */
p2_state p2_row_state(void)
{
	return g_shot_p2 ? shot.st : p2_state_now();
}

p2_choice p2_row_choice(void)
{
	return g_shot_p2 ? shot.who : p2_choice_now();
}

/* One ordinary RUN. The menu can dismiss this run's suggestion
 * without forgetting what its core reports later. */
static struct {
	mp_hint state;
	char key[80], identity[112];
} hint;

void multiplayer_hint_dismiss(void)
{
	hint.state.armed = hint.state.visible = false;
	hint.state.last_hint = false;
}

void player2_row_step(void)
{
	multiplayer_hint_dismiss();
	if (p2_choice_now() == P2_CHOICE_PHONE) {
		uisound_play(DS_SOUND_DENY);
		return;
	}
	/* Off, Same Buttons, and the USB pad while one is plugged in */
	uisound_play((p2_usb_on() ? p2_usb_set(false) :
	              !p2_same_on() ? p2_same_set(true) :
	              plat_usb_pad() > 0 ? p2_usb_set(true) : p2_same_set(false)) ? DS_SOUND_MOVE : DS_SOUND_DENY);
}

/* The Wi-Fi network the handheld has joined: its name by Wi-Fi's look, asked
 * when a new address comes and taken from an answer to that question alone,
 * never while Player 2 is on, so it stays for the way back from the hotspot,
 * whose start took the network away; its address then; the way last started
 * there (p2.way); and whether the hotspot took it away. */
static struct {
	char     name[WIFI_SSID_MAX], addr[48];
	p2_link  way;
	bool     joined, asking, returns;
	unsigned asked, looked;
} net = { .way = P2_NETWORK };

/* The network's name now, and the way last started on it */
static void net_read(void)
{
	const wifi_held *w = wifi_look_since(net.asked);
	char list[P2_WAYS_BUF];

	if (!w) return;
	net.asking = false;
	net.name[0] = '\0';
	if (w->state == WIFI_CONNECTED && w->ssid[0]) snprintf(net.name, sizeof net.name, "%s", w->ssid);
	if (!db_dev() || !db_get_str(db_dev(), P2_WAY_KEY, list, sizeof list, "")) list[0] = '\0';
	net.way = p2_way_of(list, net.name);
}

void player2_way_look(void)
{
	const unsigned now = plat_now_ms();
	char ip[48];
	bool addr;

	if (p2_link_on() != P2_NO_LINK || (!net.asking && net.looked && now - net.looked < P2_LOOK_MS)) return;
	net.looked = now ? now : 1;
	addr = webway_net_addr(ip, sizeof ip);
	/* A new address is a network joined, or another one */
	if (addr && strcmp(ip, net.addr)) {
		net.asking = true;
		net.asked = wifi_now_ms();
		net.name[0] = '\0';
	}
	if (addr) net.returns = false;
	else if (!net.returns) {
		net.asking = false;
		net.name[0] = '\0';
	}
	snprintf(net.addr, sizeof net.addr, "%s", addr ? ip : "");
	if (net.asking) net_read();
	net.joined = addr && net.name[0];
}

p2_link player2_way(void)
{
	const bool adapter = hotspot_available() && !screenshare_uses_network();
	p2_link way;

	player2_way_look();
	way = p2_link_choose(p2_link_now(adapter, plat_usb_peer() == USB_PEER_COMPUTER, net.addr[0] != '\0'), net.way, adapter);
	return way == P2_NO_LINK && shareusb_available() ? P2_CABLE : way;
}

/* Written only when that changes it, for a network that has a name */
void player2_way_keep(p2_link way)
{
	char list[P2_WAYS_BUF], out[P2_WAYS_BUF];

	net.returns = way == P2_HOTSPOT && net.joined;
	if (!net.joined || !db_dev() || (way != P2_NETWORK && way != P2_HOTSPOT)) return;
	net.way = way;
	if (!db_get_str(db_dev(), P2_WAY_KEY, list, sizeof list, "")) list[0] = '\0';
	if (p2_way_put(list, net.name, way, out, sizeof out) && strcmp(out, list))
		db_set_str(db_dev(), P2_WAY_KEY, out);
}

const char *player2_way_net(void)
{
	return private_name(net.name);
}

bool player2_wifi_returns(void)
{
	return net.returns && !hotspot_in_use() && wifi_to_be_on();
}

/* This is a local UI hint, never a pairing or cartridge check. Scope
 * observations to one system and path. Use the file version and a
 * bounded sample to reject a replacement, including a same-size game
 * on a coarse-clock card. Never unpack an archive or hash a whole ROM.
 * Keep game names and paths out of settings. */
static void hint_identity(const char *tag, const char *path)
{
	unsigned char data[512], digest[20];
	char hex[41], old[sizeof hint.identity];
	struct stat st;
	sha1_ctx sample;
	int fd = card2io_open(path, O_RDONLY | O_CLOEXEC, 0);
	if (fd < 0) return;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0) goto done;
	size_t n = st.st_size < (off_t)sizeof data ? (size_t)st.st_size : sizeof data;
	if (pread(fd, data, n, 0) != (ssize_t)n) goto done;
	sha1_begin(&sample);
	sha1_add(&sample, data, n);
	/* The end of a ZIP includes its directory and entry checksums. */
	const char *ext = strrchr(path, '.');
	if (st.st_size > (off_t)n && ext && !strcasecmp(ext, ".zip")) {
		if (pread(fd, data, n, st.st_size - (off_t)n) != (ssize_t)n) goto done;
		sha1_add(&sample, data, n);
	}
	sha1_end(&sample, digest);
	sha1_hex(digest, hex);
#ifdef __APPLE__
	const struct timespec mt = st.st_mtimespec;
#else
	const struct timespec mt = st.st_mtim;
#endif
	snprintf(hint.identity, sizeof hint.identity, "%lld %lld.%09ld %s",
	         (long long)st.st_size, (long long)mt.tv_sec, mt.tv_nsec, hex);
	sha1(path, strlen(path), digest);
	sha1_hex(digest, hex);
	snprintf(hint.key, sizeof hint.key, "mp.seen.v1.%s.%s", tag, hex);
	if (db_get_str(db_lib(), hint.key, old, sizeof old, "") && !strcmp(old, hint.identity)) {
		hint.state.known = true;
		hint.key[0] = 0;   /* no repeated writes */
	}
done:
	close(fd);
}

void multiplayer_hint_end(void)
{
	/* The resident latches MULTIPLAYER until the next RUN. Write only
	 * after play, even when the menu was opened before the request. */
	if (hint.key[0] && plat_resident_started() && plat_resident_multiplayer() &&
	    !db_set_str(db_lib(), hint.key, hint.identity))
		fprintf(stderr, "multiplayer: could not remember the game request\n");
	memset(&hint, 0, sizeof hint);
}

void multiplayer_hint_begin(const system_cfg *q, const char *folder, const char *file, const char *path)
{
	memset(&hint, 0, sizeof hint);
	if (!mp_supported(q->tag, file)) return;
	if (!plat_player2() && !plat_link_wifi() && !plat_link_cable() && !p2_usb_offered(q->tag)) return;
	hint.state.armed = true;
	char players[sizeof ((game_meta *)0)->players];
	hint.state.known = db_game_players(db_lib(), folder, file, players, sizeof players) && mp_two_players(players);
	if (!strcmp(q->tag, "GBA") || !strcmp(q->tag, "NDS")) {
		if (db_lib()) hint_identity(q->tag, path);
	} else if (!hint.state.known && p2_hint_for(q->tag, file, q->core, plat_player2())) {
		char name[P2_HINT_NAME];
		int fd = card2io_open(path, O_RDONLY | O_CLOEXEC, 0);
		if (fd < 0) return;
		hint.state.known = pread(fd, name, sizeof name, P2_HINT_AT) == (ssize_t)sizeof name && p2_hint_is(name);
		close(fd);
	}
}

void multiplayer_hint_tick(void)
{
	if (!hint.state.armed || !plat_resident_has_picture() || plat_resident_stop_asked()) return;
	bool together = p2_choice_now() != P2_CHOICE_OFF || link_state_now() != LINK_OFF;
	bool busy = g_nq.n || (int32_t)(plat_now_ms() - g_nq.busy_until) < 0;
	if (!mp_hint_due(&hint.state, plat_resident_started(), plat_resident_multiplayer(), together, busy)) return;
	nq_item it = { .kind = NQ_MULTIPLAYER, .art = TOASTART_PAD, .ms = MP_HINT_MS };
	snprintf(it.key, sizeof it.key, "MENU");
	snprintf(it.head, sizeof it.head, "%s", T(S_MULTIPLAYER_ROW));
	snprintf(it.body, sizeof it.body, "%s", T(S_PLAYER2_HINT));
	nq_push(&g_nq, &it);
}

/* A successful overlay submission is not yet a visible suggestion. */
void multiplayer_hint_submit(bool is_hint)
{
	if (hint.state.armed || hint.state.overlays || hint.state.visible || is_hint)
		mp_hint_submit(&hint.state, is_hint);
}

void multiplayer_hint_ack(bool ok)
{
	if (!hint.state.overlays) return;
	if (!mp_hint_ack(&hint.state, ok, plat_now_ms())) return;
#ifdef ZYPEROS_DESK
	desk_note_multiplayer_hint();
#endif
}

bool multiplayer_hint_focus(void)
{
	return mp_hint_take_focus(&hint.state, plat_now_ms());
}

/* ---- what Player 2 is done with (p2_ops) ---------------------------------- */

static bool p2op_resident(const char *line) { return plat_resident_line("%s", line); }

static bool p2op_answer(const char *prefix, char *out, unsigned n, unsigned ms)
{
	return plat_resident_sync_line(prefix, out, n, (int)ms);
}

/* The accent the handheld shows now and its corners (src/webtheme.h): the
 * friend's page is light or dark by the friend's own phone */
static bool p2op_theme(void)
{
	return webtheme_write(WEBTHEME_FILE, theme()->accent, look_square());
}

static webway g_p2_via;         /* the hotspot or the cable while Player 2 is on it (webway.h) */
static unsigned g_p2_name;

static bool p2op_hotspot_start(void)
{
	return !screenshare_uses_network() && webway_open(&g_p2_via, HOT_PLAYER, WEBWAY_HOTSPOT);
}
static int p2op_hotspot_poll(void)
{
	const bool was = g_p2_via.came_up;

	webway_poll(&g_p2_via);
	if (!was && g_p2_via.came_up) g_p2_name = mdns_take_idle(P2_HOTSPOT_ADDR);
	if (g_p2_name) mdns_poll(plat_now_ms());
	return (int)g_p2_via.hs;
}

static void p2op_hotspot_stop(void)
{
	mdns_drop_idle(g_p2_name);
	g_p2_name = 0;
	webway_close(&g_p2_via);
}
static void p2op_cable_up(void)      { webway_open(&g_p2_via, HOT_PLAYER, WEBWAY_CABLE); }
static void p2op_cable_down(void)    { webway_close(&g_p2_via); }

/* The cable's address for p2d (p2.h's cable_ready). The link's bind ends in
 * hwput's child, and only a look at the cable sees that end and hands usb0
 * to its bring-up (gadget.h's gadget_pump, then after_bind): the Pixel 2's
 * page looks five times a second (p2_cable_ready), but a port that is a host
 * by default is looked at by nothing while this page or the game is up, so
 * my R36S brought usb0 up only at the next look, Player 2's stop, and took
 * it down again at once. So the look is made here, at each tick until the
 * address is there; then usb0's address, up, which p2d binds (as USB File
 * Transfer waits for it before its SSH, xs_tick) */
static bool p2op_cable_ready(void)
{
	char ip[64];

	(void)plat_usb_peer();
	return sshlink_if_addr("usb0", ip, sizeof ip) && !strcmp(ip, plat_cable_addr());
}

static const char *p2op_cable_name(const char *addr) { return mdns_ready_name_on("usb0", addr); }
static bool p2op_mdns_start(void)    { return mdns_start("usb0", plat_cable_addr(), false); }
static void p2op_mdns_poll(unsigned now) { mdns_poll(now); }

/* Developer Mode's SSH has the name on the cable too (dev_ssh_tick), and
 * keeps it for as long as the cable is in; on Wi-Fi as long as it is on */
static void p2op_mdns_stop(void)     { if (!g_dv.run) mdns_stop(); }

/* p2d takes port 80 and no other: Share Screen's door on it shuts first */
static long p2op_spawn(char *const argv[])
{
	sharefront_let_go();
	return spawn_child(argv);
}
static void p2op_signal(long pid, int sig)     { kill((pid_t)pid, sig); }
static bool p2op_ended(long pid, int *status)  { return spawn_ended(pid, status); }
static unsigned p2op_now(void)                 { return plat_now_ms(); }
static void p2op_sleep(unsigned ms)            { SDL_Delay(ms); }

/* The share's guests, read from the file rather than mapped: a hundred
 * bytes ten times a second, and nothing held from one game to the next,
 * whose share is a new file. No file, or its magic cleared, is no share. */
static int p2op_guests(void)
{
	p2s_head h;
	int fd = open(P2S_PATH, O_RDONLY | O_CLOEXEC);
	ssize_t got;

	if (fd < 0) return -1;
	got = pread(fd, &h, sizeof h, 0);
	close(fd);
	if (got != (ssize_t)sizeof h || h.magic != P2S_MAGIC) return -1;
	return (int)(h.guests & 0x7FFFFFFFu);
}

static void p2op_unshare(void) { unlink(P2S_PATH); }

/* "Player 2" over "Joined the game" over the game, in the queue with the
 * other pop-ups: the player's own name over what happened *(the confusing
 * points of the Player 2 Row lab, 2026-12-10)*, and the row's name once it
 * stopped for all of them */
static void p2op_notice(p2_news what, int player)
{
	char head[48];

	if (what == P2_STOPPED) {
		snprintf(head, sizeof head, "%s", T(S_MULTIPLAYER_ROW));
		fprintf(stderr, "player 2: said it stopped\n");
	} else {
		snprintf(head, sizeof head, T(S_PLAYER2_PLAYER), player);
		fprintf(stderr, "player 2: player %d %s\n", player, what == P2_JOINED ? "joined" : "left");
	}
	notice_queue_art(NQ_SET, 3000, TOASTART_PAD, what == P2_JOINED ? TOAST_DONE : TOAST_PLAIN, head,
	                 T(what == P2_STOPPED ? S_PLAYER2_STOPPED : what == P2_JOINED ? S_PLAYER2_JOINED
	                                                                            : S_PLAYER2_LEFT));
}

/* The page's words in the language the handheld is in, as hare's /i18n.js */
static const char *p2op_lang(void) { return lang_code(i18n_lang()); }

/* The Wi-Fi network's address: wlan0's, up (getifaddrs, no fork), as
 * Developer Mode's SSH over Wi-Fi reads it; never the hotspot's own, which
 * is wlan0's while the hotspot is up, and none while hotspot_stop has left
 * it empty and DHCP has not answered yet */
static bool p2op_net_addr(char *addr, unsigned n)
{
	return webway_net_addr(addr, n);
}

/* zyperos.local on the network, probed for first as Wi-Fi File Transfer's
 * is (another ZyperOS may be on it); Developer Mode's SSH over Wi-Fi has the
 * same name on the same address, which goes on as it is (mdns.h), and keeps
 * it after (p2op_mdns_stop) */
static bool p2op_net_mdns_start(const char *addr) { return mdns_start("wlan0", addr, true); }

/* The game's PIN from the kernel's randomness, as File Transfer's
 * (hare.c's make_pin, its note on the modulo's bias included); none when
 * that cannot be read: a lock that is sometimes not a lock is worse than
 * Player 2 not starting */
static bool p2op_pin(char *out, unsigned n)
{
	unsigned char b[P2_PIN_LEN];
	FILE *f;
	size_t got;
	int i;

	if (n < P2_PIN_LEN + 1) return false;
	f = fopen("/dev/urandom", "rb");
	if (!f) return false;
	/* No buffer: stdio's would keep a copy of the bytes */
	setvbuf(f, NULL, _IONBF, 0);
	got = fread(b, 1, sizeof b, f);
	fclose(f);
	if (got != sizeof b) return false;
	for (i = 0; i < P2_PIN_LEN; i++) out[i] = (char)('0' + b[i] % 10);
	out[P2_PIN_LEN] = '\0';
	wipe(b, sizeof b);
	return true;
}

/* p2d's count of wrong PINs for the game's PIN (src/p2d/door.h), and that
 * count gone with the PIN it was for */
static int p2op_pin_wrong(void) { return p2_wrong_read(P2_WRONG_FILE); }
static bool p2op_pin_wrong_clear(void)
{
	if (unlink(P2_WRONG_FILE) == 0 || errno == ENOENT) return true;
	fprintf(stderr, "player 2: %s stays: %s\n", P2_WRONG_FILE, strerror(errno));
	return false;
}

static bool p2op_net_turning(void) { return wifi_turn_now(NULL) == WIFI_TURN_UP; }

static char   g_p2_bin[CFG_STR * 2];
static p2_ops g_p2_ops = {
	p2op_resident, p2op_answer, p2op_theme,
	p2op_hotspot_start, p2op_hotspot_poll, p2op_hotspot_stop,
	p2op_cable_up, p2op_cable_down, p2op_cable_ready,
	p2op_mdns_start, p2op_mdns_poll, p2op_mdns_stop,
	p2op_spawn, p2op_signal, p2op_ended,
	p2op_now, p2op_sleep, p2op_guests, p2op_unshare, p2op_notice, p2op_lang,
	p2op_net_addr, p2op_net_mdns_start, p2op_pin, p2op_pin_wrong, p2op_pin_wrong_clear,
	p2op_net_turning,
	plat_usb_pad,
	NULL, NULL, NULL, p2op_cable_name,
};

/* Once, as the launcher starts: p2d beside it on the card, the page in its
 * res/web (mk/payload.sh lays both out) */
void p2_setup(void)
{
	snprintf(g_p2_bin, sizeof g_p2_bin, "%s/p2d", P_ROOT);
	g_p2_ops.p2d = g_p2_bin;
	g_p2_ops.root = P_WEB;
	g_p2_ops.cable_addr = plat_cable_addr();
	p2_use(&g_p2_ops);
}

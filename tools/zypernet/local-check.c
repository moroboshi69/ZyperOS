/* SPDX-License-Identifier: GPL-3.0-only */
/* The real match launcher, on one handheld and with another one, with a fake
 * resident and no display.
 * Use real private save directories, including a battery file at exit. */
#include "multiplayer_local.h"
#include "multiplayer_screen.h"
#include "zypernet/n64.h"
#include "aout_route.h"
#include "bgm.h"
#include "card2_shelf.h"
#include "ctl_channel.h"
#include "dlq.h"
#include "levels.h"
#include "lidrun.h"
#include "mp4c.h"
#include "panel.h"
#include "platform.h"
#include "zypernet/launcher/device.h"
#include "uisound.h"
#include "zyperdraw.h"

#include <stdio.h>
#include <stdarg.h>
#include "game_menu.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "local:%d: %s\n", __LINE__, #c); exit(1); } } while (0)

const char *P_ROOT = "/fake";
static const uint32_t offsets[S_COUNT] = {
	[S_MULTIPLAYER_PROGRESS] = 5, [S_MULTIPLAYER_RADIO_TIP] = 11, [S_MULTIPLAYER_TEMPORARY] = 15,
	[S_LINK_LOST] = 25, [S_MULTIPLAYER_SYNC] = 30, [S_MULTIPLAYER_CORE] = 35, [S_MULTIPLAYER_CONTENT] = 40
};
const uint32_t *i18n_off = offsets;
const char *i18n_blob = "text\0radio\0tip\0temporary\0lost\0sync\0core\0content";
noticeq g_nq;
volatile sig_atomic_t want_quit;
ctl_game_state g_ctl_game;
bool g_ctl_close_menu;

enum scenario { OK, NO_PAD, NO_SUPPORT, SEND_FAIL, CANCEL, POWER, CONTINUE, QUIT, CORE_LOST, CRASH_EXIT, DS_CONTROLS, DS_EARLY_EXIT };
/* A match with another handheld: what each wait of the launcher's comes back
 * with, the keys of each look at them (one letter: . none, M MENU, B, A, X,
 * P POWER, v DOWN; b and o are no key: after the look before it the other one
 * goes on, or the match is over), and what has to come of it: the lines sent, what is said, which
 * panels were shown. */
typedef struct {
	const char *name;
	struct { int result; const char *why; } wait[6];
	const char *keys, *error;
	bool crashed, lost, differs;
	const char *sent;
	int said, menus, held;
} pair_case;

static struct {
	const pair_case *pair;
	const mp_profile *system;
	char sent[64];
	const char *body;
	int helds;
	enum scenario test;
	mp_local_mode mode;
	int run, pause, resume, stop, waits, end, released, errors, setup;
	bool cleared, idle, power, off, busy, held, paused, swapped, stylus;
	bool host, picture;
	int input, changes, tips, menus, levels;
	char keys[256], dir[128];
} t;

/* The session's way: it is moved along for as long as the match has the
 * screen, and nobody has it after */
static zn_path way, *moved;
void zn_match_way(zn_path *p) { moved = p; }

bool plat_resident_await(unsigned ms, unsigned *waited) { *waited = 0; return true; }
bool plat_resident_start(void) { return false; }
bool plat_resident_linklost(void) { return t.pair ? t.pair->lost : t.test == CORE_LOST; }
bool plat_resident_differs(void) { return t.pair && t.pair->differs; }
const char *plat_resident_error(void) { return t.pair && t.pair->error ? t.pair->error : ""; }
bool plat_resident_match(void) { return t.test != NO_SUPPORT; }
match_word plat_resident_match_word(void)
{
	const char key = t.pair ? t.pair->keys[t.input] : 0;
	return key == 'o' ? MATCH_OVER : key == 'b' ? MATCH_BACK : MATCH_STANDS;
}
void link_held_match(app *a) { CHECK(t.pair && t.paused); t.helds++; }
bool plat_resident_radio(void) { return t.test != NO_SUPPORT; }
bool plat_resident_temporary(void) { return t.test != NO_SUPPORT; }
void plat_resident_run_keys(const char *keys) { snprintf(t.keys, sizeof t.keys, "%s", keys); }
static bool mapped;
void plat_resident_map(const char *map)
{
	mapped = !strcmp(map, ZN_N64_MAP);
	CHECK(mapped || !*map);
}
void plat_resident_quiet(bool on) {}
bool plat_resident_send(const plat_game_run *r)
{
	struct stat st;
	const char *prefix = mapped ? "paused=1\ttemporary=1\tstick=dpad\tsaves=" : "paused=1\ttemporary=1\tsaves=";
	CHECK(mapped == !strcmp(r->tag, "N64"));
	const mp_profile *p = mp_system(r->tag);
	char name[128];
	t.run++;
	CHECK(p && t.cleared && t.held && !r->resume && !r->exit_state && !r->preview && !r->card);
	CHECK(!r->console && !r->cheevos && !r->option_key && !r->option_value);
	snprintf(name, sizeof name, "/fake/cores/%s_libretro.so", p->core);
	CHECK(!strcmp(name, r->core));
	if (t.pair && strcmp(r->tag, "NDS")) {
		char base[200];
		snprintf(base, sizeof base, "paused=1\ttemporary=1%s\tmatch=/tmp/zn-test/play.sock\tsystem=%s\tseat=%d\tsaves=",
		         mapped ? "\tstick=dpad" : "", p->system, t.host ? 0 : 1);
		CHECK(p == t.system && !strncmp(t.keys, base, strlen(base)));
		snprintf(name, sizeof name, "/tmp/zn-test/%s", p->game);
		CHECK(!strcmp(r->rom, name));
		strcpy(t.dir, t.keys + strlen(base));
	} else if (t.mode == MP_WIRELESS) {
		char base[128];
		snprintf(base, sizeof base, "paused=1\ttemporary=1\tscreens=2\tradio=/tmp/zn-test/play.sock\tseat=%d\tsaves=",
		         t.host ? 0 : 1);
		CHECK(!strncmp(t.keys, base, strlen(base)));
		CHECK(!strcmp(r->rom, "/tmp/zn-test/game.nds"));
		strcpy(t.dir, t.keys + strlen(base));
	} else {
		CHECK(!strncmp(t.keys, prefix, strlen(prefix)));
		strcpy(t.dir, t.keys + strlen(prefix));
	}
	CHECK(!strncmp(t.dir, "/tmp/zypernet-local.", strlen("/tmp/zypernet-local.")));
	CHECK(!stat(t.dir, &st) && S_ISDIR(st.st_mode) && (st.st_mode & 0777) == 0700);
	if (t.test == SEND_FAIL) return false;
	char file[160];
	snprintf(file, sizeof file, "%s/game.srm", t.dir);
	FILE *f = fopen(file, "wb");
	CHECK(f && fputs("test", f) >= 0 && !fclose(f));
	return true;
}

const char *const gm_layout_names[] = { "stacked", "focus", "single" };
const char *gm_layout_label(int i) { return gm_layout_names[i]; }
void screens_get(const char *tag, int *layout, bool *swap)
{
	CHECK(!strcmp(tag, "NDS"));
	*layout = 0;
	*swap = false;
}
void uisound_play(ds_sound s) { CHECK(s == (t.pair ? DS_SOUND_ACCEPT : DS_SOUND_MOVE)); }
bool plat_resident_sync_screens(int timeout) { CHECK(timeout == 300); return true; }
bool plat_resident_swap(void) { return t.swapped; }
bool plat_resident_stylus(void) { return t.stylus; }
bool plat_resident_line(const char *fmt, ...)
{
	if (t.pair && (!strcmp(fmt, "PAUSE") || !strcmp(fmt, "STOP") || !strcmp(fmt, "RESUME"))) {
		CHECK(t.run && strlen(t.sent) + strlen(fmt) + 2 < sizeof t.sent);
		strcat(strcat(t.sent, *t.sent ? " " : ""), fmt);
		t.stop += !strcmp(fmt, "STOP");
	}
	else if (!strcmp(fmt, "PAUSE")) { CHECK(t.idle && !t.waits); t.pause++; }
	else if (!strcmp(fmt, "STOP")) t.stop++;
	else if (!strcmp(fmt, "RESUME")) { CHECK((t.setup || t.mode == MP_WIRELESS) && t.pause && !t.stop); t.resume++; }
	else if (!strncmp(fmt, "SETSCREENS", 10) || !strncmp(fmt, "SETSTYLUS", 9)) {
		static const char *commands[] = {
			"SETSCREENS\tlayout=stacked\tswap=0", "SETSCREENS\tlayout=focus\tswap=0",
			"SETSCREENS\tlayout=focus\tswap=1", "SETSTYLUS\ton=1"
		};
		char out[120];
		va_list args;
		va_start(args, fmt);
		vsnprintf(out, sizeof out, fmt, args);
		va_end(args);
		CHECK(t.mode == MP_WIRELESS && t.changes < 4 && !strcmp(commands[t.changes++], out));
		if (strstr(out, "swap=1")) t.swapped = true;
		if (strstr(out, "on=1")) t.stylus = true;
	}
	else CHECK(!strncmp(fmt, "SETMUTE", 7) || !strncmp(fmt, "SETSPEAKERQUIET", 15) || !strncmp(fmt, "SETLEVEL", 8));
	return true;
}
unsigned plat_now_ms(void) { return 100; }
bool plat_resident_has_picture(void) { return t.picture; }
void notice_queue_art(nq_kind kind, int ms, toastart_id art, toast_tone tone, const char *head, const char *body)
{
	CHECK(t.mode == MP_WIRELESS && t.resume == 1 && !t.tips && t.picture && !g_ctl_game.paused);
	CHECK(!g_nq.n && !g_nq.busy_until && kind == NQ_SET && ms == 4000);
	CHECK(art == TOASTART_WIFI_3 && tone == TOAST_PLAIN && head == T(S_MULTIPLAYER_ROW));
	CHECK(body == T(S_MULTIPLAYER_RADIO_TIP));
	t.tips++;
}

int plat_resident_wait(void)
{
	CHECK(moved == (t.mode == MP_WIRELESS ? &way : NULL));
	if (t.pair) {
		CHECK(t.busy && t.run == 1 && !t.paused && g_ctl_game.on && !g_ctl_game.paused && t.waits < 6);
		return t.pair->wait[t.waits++].result;
	}
	CHECK(t.busy && t.run == 1 && t.pause == 1 && !t.paused && g_ctl_game.on);
	CHECK(t.waits < 3);
	t.waits++;
	/* No toast on a blank screen, in a pause, or over an alert. */
	t.picture = false;
	multiplayer_local_tick();
	t.picture = true;
	g_ctl_game.paused = true;
	multiplayer_local_tick();
	g_ctl_game.paused = false;
	g_nq.n = 1;
	multiplayer_local_tick();
	g_nq.n = 0;
	g_nq.busy_until = 200;
	multiplayer_local_tick();
	g_nq.busy_until = 0;
	if (t.resume && t.test == DS_EARLY_EXIT) return RES_EXIT;
	multiplayer_local_tick();
	multiplayer_local_tick();
	if (t.test == CORE_LOST) return RES_DEAD;
	if (t.waits == 1 || (t.waits == 2 && (t.test == POWER || t.test == CONTINUE || t.test == QUIT || t.test == DS_CONTROLS)))
		return RES_PAUSED;
	return RES_EXIT;
}
const char *plat_resident_paused_for(void) { return t.pair ? t.pair->wait[t.waits - 1].why : ""; }
bool plat_resident_crashed(void) { return t.pair ? t.pair->crashed : t.test == CRASH_EXIT; }
bool plat_resident_stop_asked(void) { return t.stop != 0; }
void multiplayer_quick_clear(void) { t.cleared = true; }
void game_idle_say(const app *a) { t.idle = true; }
bool multiplayer_stream(app *a, const system_cfg *s, const game_entry *g, const char *core, zn_path *ready)
{
	CHECK(t.mode == MP_PHONE && t.paused && !strcmp(core, mp_system(s->tag)->core));
	t.setup++;
	return t.test != CANCEL;
}
bool zn_same_set(bool on) { CHECK(t.mode == MP_TURNS && on && t.paused); t.setup++; return true; }
bool zn_usb_set(bool on) { CHECK(t.mode == MP_USB && on && t.paused); t.setup++; return true; }
void zn_game_over(void) { t.end++; }
void zn_browser_stop(void) { CHECK(t.end); t.released++; }
bool plat_guests(void) { return true; }
int plat_usb_pad(void) { return t.test == NO_PAD ? 0 : 1; }
const char *game_folder(const system_cfg *s, const game_entry *g) { return s->tag; }
const char *game_roms_root(const system_cfg *s, const game_entry *g) { return "/fake/Roms"; }

void dlq_game(bool on) { t.busy = on; }
void bgm_hold(unsigned why, bool on) { t.held = on; }
void aout_before_launch(void) {}
void aout_on_shelf(void) {}
bool aout_game_quiet(bool playing) { return false; }
void mp4_poll(void) {}
bool mp4c_playing(void) { return false; }
void screen_shader_apply(void) {}
void present_ground(app *a) {}
void plat_input_flush(void) {}
void plat_input_poll(in_state *in)
{
	if (t.pair) {
		const char key = t.pair->keys[t.input++];
		CHECK(key && t.paused);
		memset(in, 0, sizeof *in);
		in->pressed[IN_MENU] = key == 'M';
		in->pressed[IN_BACK] = key == 'B';
		in->pressed[IN_ACCEPT] = key == 'A';
		in->pressed[IN_X] = key == 'X';
		in->pressed[IN_POWER] = key == 'P';
		in->pressed[IN_DOWN] = key == 'v';
	} else if (t.test == DS_CONTROLS) {
		static const in_button sequence[] = { IN_DOWN, IN_RIGHT, IN_DOWN, IN_ACCEPT, IN_DOWN, IN_ACCEPT, IN_BACK };
		CHECK(t.input < 7);
		memset(in, 0, sizeof *in);
		in->pressed[sequence[t.input++]] = true;
	} else if (t.test == POWER) in->pressed[IN_POWER] = true;
	else if (t.test == CONTINUE) in->pressed[IN_BACK] = t.input++ != 0;
	else if (t.test == QUIT) in->pressed[IN_X] = true;
	else CHECK(false);
}
void plat_note_power_pressed(void) { t.power = true; }
bool plat_run_power_pressed(void) { return t.power; }
void power_off(app *a) { CHECK(!t.busy && t.end && access(t.dir, F_OK) != 0); t.off = true; }
bool result_message(app *a, const char *h, const char *body) { t.body = body; t.errors++; return true; }
bool idle_due(app *a) { return false; }
void levels_game_paused(bool on) { t.paused = on; }
int levels_boost(int kind) { return 0; }
bool levels_keys(in_state *in, int where) { CHECK(moved == (t.mode == MP_WIRELESS ? &way : NULL)); t.levels++; return false; }
void lid_game_held(bool on) {}
bool plat_lid_shut(void) { return false; }
bool plat_muted(void) { return false; }
bool plat_speaker_quiet_on(void) { return false; }
int plat_volume_get(void) { return 2; }
int plat_brightness_get(void) { return 3; }
void uisound_release(void) {}
void ui_sounds_follow(void) {}
int panel_open(void) { return 1; }
void panel_close(app *a, int lv, bool cut) {}
int snap_shown(void) { return 1; }
static menu_snap snap;
menu_snap *g_snap = &snap;
bool panel_frame(app *a, int lv, float *scrim) { *scrim = 1; return t.pair || t.test == DS_CONTROLS || t.test == CONTINUE; }
int in_repeat_axis(in_state *in, in_button a, in_button b) { return in->pressed[b] - in->pressed[a]; }
void step_sound(app *a, in_button b, int from, int to) {}
bool tick_theme(app *a) { return true; }
void tick_tint(app *a) {}
void draw_shelf(app *a) {}
void ui_scrim_k(SDL_Renderer *r, int game, float k) {}
void plat_draw_osd(SDL_Renderer *r) {}
void plat_present(void) {}
int menu_std_width(app *a) { return 320; }
void menu_draw_styled(app *a, const menu_style *st, const char *h, const menu_row *rows, int n, int sel)
{
	const bool ds = t.mode == MP_WIRELESS && (!t.pair || t.system == mp_system("NDS"));
	CHECK(n == (ds ? 7 : 3) && st->close == ds && rows[sel].live);
	CHECK(ROW_IS_NOTE(rows[n - 1]) && rows[n - 1].label == T(S_MULTIPLAYER_PROGRESS));
	if (ds) {
		CHECK(ROW_IS_NOTE(rows[5]) && rows[5].label == T(S_MULTIPLAYER_RADIO_TIP));
		for (int i = 0; i <= 4; i++) CHECK(rows[i].live);
	}
	t.menus++;
}
void ui_frame_rest(Uint32 ms) {}

static void exercise(const char *tag, mp_local_mode mode, enum scenario test)
{
	static app a;
	system_cfg s = {0};
	game_entry g = {0};
	a.running = true;
	memset(&t, 0, sizeof t);
	t.test = test;
	t.mode = mode;
	snprintf(s.tag, sizeof s.tag, "%s", tag);
	snprintf(g.file, sizeof g.file, "test.%s", mp_system(tag)->ext);
	bool supported = mode != MP_TURNS || !strcmp(tag, "NES") || !strcmp(tag, "SFC");
	bool sent = supported && test != NO_PAD && test != NO_SUPPORT;
	bool running = sent && test != SEND_FAIL;
	bool played = running && test != CANCEL && test != CORE_LOST;
	CHECK(multiplayer_local(&a, &s, &g, mode, NULL) == played);
	CHECK(t.run == sent && t.pause == running && t.end == running && t.released == running);
	CHECK(!t.busy && !t.held && !t.paused && !g_ctl_game.on);
	CHECK(t.resume == (test == CONTINUE ? 2 : played));
	CHECK(t.stop == (test == CANCEL || test == POWER || test == QUIT));
	CHECK(t.off == (test == POWER));
	CHECK(!t.dir[0] || access(t.dir, F_OK) != 0);
	CHECK(t.errors == ((!played && test != CANCEL) || test == CRASH_EXIT));
	if (test == SEND_FAIL) CHECK(!t.keys[0]);
	if (test == CONTINUE) CHECK(t.menus == 1);
	CHECK(!t.tips);
}

#define START { RES_PAUSED, "" }
#define END   { RES_EXIT, "" }
static const pair_case pairs[] = {
	{ "played", { START, END }, "", NULL, .sent = "PAUSE RESUME" },
	{ "MENU, Resume", { START, { RES_PAUSED, "" }, END }, ".B", NULL, .sent = "PAUSE RESUME RESUME", .menus = 1 },
	{ "MENU, Quit's row", { START, { RES_PAUSED, "" }, END }, "..vA", NULL, .sent = "PAUSE RESUME STOP", .menus = 3 },
	{ "MENU, X", { START, { RES_PAUSED, "" }, END }, ".X", NULL, .sent = "PAUSE RESUME STOP", .menus = 1 },
	/* The other one's menu: held, its levels answering, until it goes on */
	{ "held", { START, { RES_PAUSED, "link" }, END }, "....b", NULL, .sent = "PAUSE RESUME RESUME", .held = 3 },
	{ "held, MENU, Resume", { START, { RES_PAUSED, "link" }, { RES_PAUSED, "link" }, END }, "..M.B.b", NULL,
	  .sent = "PAUSE RESUME PAUSE RESUME RESUME", .menus = 1, .held = 2 },
	{ "held, MENU, Quit", { START, { RES_PAUSED, "link" }, END }, ".M.X", NULL,
	  .sent = "PAUSE RESUME PAUSE STOP", .menus = 1, .held = 1 },
	{ "held, X", { START, { RES_PAUSED, "link" }, END }, "..X", NULL, .sent = "PAUSE RESUME STOP", .held = 2 },
	{ "held, POWER", { START, { RES_PAUSED, "link" }, END }, ".P", NULL, .sent = "PAUSE RESUME STOP", .held = 1 },
	/* The other one leaves, under each panel: no press is waited for, and
	 * nothing is said to a Diatom whose game is over */
	{ "gone in play", { START, END }, "", NULL, .lost = true, .sent = "PAUSE RESUME", .said = S_LINK_LOST },
	{ "gone under the menu", { START, { RES_PAUSED, "" }, END }, "..o", NULL, .lost = true,
	  .sent = "PAUSE RESUME", .said = S_LINK_LOST, .menus = 2 },
	{ "gone while held", { START, { RES_PAUSED, "link" }, END }, "..o", NULL, .lost = true,
	  .sent = "PAUSE RESUME", .said = S_LINK_LOST, .held = 1 },
	{ "apart", { START, END }, "", NULL, .differs = true, .sent = "PAUSE RESUME", .said = S_MULTIPLAYER_SYNC },
	{ "a crash", { START, END }, "", NULL, .crashed = true, .sent = "PAUSE RESUME", .said = S_MULTIPLAYER_CONTENT },
	/* No match came of it */
	{ "another core", { { RES_DEAD, "" } }, "", "differs", .sent = "PAUSE", .said = S_MULTIPLAYER_CORE },
	{ "gone before it", { { RES_DEAD, "" } }, "", "linklost", .sent = "PAUSE", .said = S_LINK_LOST },
	{ "left before it", { { RES_DEAD, "" } }, "", "left", .sent = "PAUSE" },
	{ "a core that does not load", { { RES_DEAD, "" } }, "", "core_load", .sent = "PAUSE", .said = S_MULTIPLAYER_CONTENT },
};

static void with_another(const pair_case *c, const char *tag, bool host)
{
	static app a;
	const mp_session s = { .stage = MP_READY, .host = host, .profile = mp_system(tag), .dir = "/tmp/zn-test" };

	a.running = true;
	memset(&t, 0, sizeof t);
	t.pair = c;
	t.system = s.profile;
	t.mode = MP_WIRELESS;
	t.host = host;
	const bool played = multiplayer_wireless(&a, &s, &way);
	const bool ok = played == !c->error && !strcmp(t.sent, c->sent) && !c->keys[t.input + (c->keys[t.input] == 'b' || c->keys[t.input] == 'o')] &&
	                t.menus == c->menus && t.helds == c->held && t.errors == (c->said != 0) &&
	                (!c->said || t.body == T(c->said));
	if (!ok)
		fprintf(stderr, "%s, %s, seat %d: played %d, sent \"%s\", menus %d, held %d, said \"%s\"\n",
		        c->name, tag, host ? 0 : 1, played, t.sent, t.menus, t.helds, t.body ? t.body : "");
	CHECK(ok);
	/* Each look at the keys is a look at the levels, and everything that the
	 * game took is given back */
	CHECK(t.levels == t.input && !t.setup && !t.end && !t.released && !t.off && (!t.tips || !strcmp(tag, "NDS")));
	CHECK(!moved && !t.busy && !t.held && !t.paused && !g_ctl_game.on && !g_ctl_game.paused);
	CHECK(*t.dir && access(t.dir, F_OK) != 0);
}

int main(void)
{
	static const char *const two[] = { "GB", "GBC", "GBA", "NES", "SFC", "N64" };
	for (unsigned i = 0; i < sizeof two / sizeof two[0]; i++)
		for (unsigned k = 0; k < sizeof pairs / sizeof pairs[0]; k++) {
			with_another(&pairs[k], two[i], true);
			with_another(&pairs[k], two[i], false);
		}
	/* A DS stands still for the other one's radio: the same panel */
	for (unsigned k = 0; k < sizeof pairs / sizeof pairs[0]; k++)
		if (pairs[k].held) {
			with_another(&pairs[k], "NDS", true);
			with_another(&pairs[k], "NDS", false);
		}
	static const char *const tags[] = { "GB", "GBC", "GBA", "NES", "SFC", "N64" };
	for (unsigned i = 0; i < sizeof tags / sizeof tags[0]; i++) {
		exercise(tags[i], MP_PHONE, OK);
		exercise(tags[i], MP_USB, OK);
		exercise(tags[i], MP_TURNS, OK);
	}
	exercise("GBA", MP_USB, NO_PAD);
	exercise("GBC", MP_PHONE, NO_SUPPORT);
	exercise("GB", MP_USB, SEND_FAIL);
	exercise("NES", MP_PHONE, CANCEL);
	exercise("SFC", MP_PHONE, CORE_LOST);
	exercise("GBC", MP_USB, CRASH_EXIT);
	exercise("GBA", MP_USB, POWER);
	exercise("NES", MP_TURNS, CONTINUE);
	exercise("SFC", MP_USB, QUIT);
	static app a;
	a.running = true;
	mp_session match = { .stage = MP_READY, .profile = mp_system("NDS"), .dir = "/tmp/zn-test" };
	memset(&t, 0, sizeof t);
	t.mode = MP_WIRELESS;
	CHECK(multiplayer_wireless(&a, &match, &way));
	CHECK(!t.setup && !t.errors && t.resume == 1 && t.waits == 2 && t.tips == 1);
	CHECK(!t.busy && !t.held && !g_ctl_game.on && access(t.dir, F_OK));
	memset(&t, 0, sizeof t);
	t.mode = MP_WIRELESS;
	match.host = t.host = true;
	t.test = DS_CONTROLS;
	CHECK(multiplayer_wireless(&a, &match, &way));
	CHECK(t.changes == 4 && t.stylus && t.swapped && t.resume == 2 && !t.errors);
	CHECK(t.tips == 1 && t.menus == 6);
	memset(&t, 0, sizeof t);
	match.phone = match.host = t.host = true;
	t.mode = MP_WIRELESS;
	t.test = DS_EARLY_EXIT;
	CHECK(multiplayer_wireless(&a, &match, &way) && !t.tips);
	/* A Diatom from before the match is no start at all */
	memset(&t, 0, sizeof t);
	t.mode = MP_WIRELESS;
	t.test = NO_SUPPORT;
	match.phone = false;
	match.profile = mp_system("NES");
	CHECK(!multiplayer_wireless(&a, &match, &way) && !t.run && t.errors == 1 && t.body == T(S_MULTIPLAYER_CORE));
	exercise("NES", MP_PHONE, OK); /* no leftover tip from the DS */
	puts("zypernet local: ok");
	return 0;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* check-syncstart: a game's start with Sync on, its wait (src/syncstart.c) as
 * the launcher runs it, over the look at Wi-Fi (src/wifinow.c) and a stand-in
 * wpa_cli that says what the supplicant says now. The case it is for: Wi-Fi
 * drops just before A. The shelf still holds Connected and the way out is
 * still there as last read, Sync has heard of nothing on its way, and a start
 * then loaded the older save. No window, no network. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../src/i18n.h"
#include "../src/levels.h"
#include "../src/loadstate.h"
#include "../src/panel.h"
#include "../src/platform.h"
#include "../src/sync_screen.h"
#include "../src/syncd.h"
#include "../src/syncstart.h"
#include "../src/ui.h"
#include "../src/uisound.h"
#include "../src/wifinow.h"

static char dir[128];
static int fails;

static void ck(bool ok, const char *what)
{
	printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

static const char *in(const char *name)
{
	static char at[4][256];
	static int k;

	k = (k + 1) % 4;
	snprintf(at[k], sizeof at[k], "%s/%s", dir, name);
	return at[k];
}

static void put(const char *name, const char *text)
{
	FILE *f = fopen(in(name), "w");

	if (!f) { perror(in(name)); exit(1); }
	fputs(text, f);
	fclose(f);
}

/* ---- the launcher's, as the wait finds it ----------------------------- */

volatile sig_atomic_t want_quit;

static bool radio, beside, coming_back, press_b;
static bool back_no_address;  /* back since the look, its address not in yet */
static int  save_calls;      /* how often Sync was asked for a save on its way */
static int  save_for;        /* ...and for how many of them one is */
static int  drawn_wifi, drawn_save, drawn;
static int  rejoined_at;     /* the frame at which the supplicant is back, 0 never */
static int  thinks;          /* so many looks go by before its answer to a drop */
static int  anews;           /* starts that gave up an answer still on its way */
static bool saw_wifi_first;  /* Sync asked only after the join */
static int  levels, osds;    /* the volume and brightness keys looked at, and their level drawn */

/* The clock of all that is built into this check (-Dclock_gettime=held_clock
 * in its .mk): it stands still, and wifi_now_later alone moves the look's, a frame
 * the wait's in the row that counts them. A busy
 * computer can take a second to start the stand-in; no row goes by that. */
int held_clock(clockid_t id, struct timespec *t)
{
	(void)id;
	t->tv_sec = 1000;
	t->tv_nsec = 0;
	return 0;
}

static unsigned frames_ms;   /* the wait's clock */
static bool     ticks;       /* a frame moves it */
static bool     stuck;       /* a frame is a second, and the join never comes */
static int      drops_at;    /* the save's picture at which Wi-Fi drops, a second each up to it; 0 never */
static int      lost_at;     /* the save's picture at which the link goes, and does not come back */
static int      drop_wifi;   /* the join's pictures since: at the third Wi-Fi and the save are there */
static unsigned first_drawn; /* where it was at the first picture */

unsigned plat_now_ms(void) { return 1000 + frames_ms; }

bool plat_has_wifi(void) { return radio; }
bool net_beside_wifi(void) { return beside; }
/* As last read: up to half a second old, from before the drop */
bool net_internet(bool *metered) { if (metered) *metered = false; return true; }
void sync_tick(app *a, bool home) { (void)a; (void)home; }
void plat_present(void) { }
bool levels_keys(in_state *st, int where) { (void)st; (void)where; levels++; return false; }
void plat_draw_osd(SDL_Renderer *r) { (void)r; osds++; }
void plat_input_flush(void) { }
void uisound_play(ds_sound s) { (void)s; }
void ui_frame_rest(Uint32 ms)
{
	struct timespec t = { 0, (long)ms * 1000000L };

	nanosleep(&t, NULL);
	if (ticks) frames_ms += (stuck && drawn) || (drawn_save && drawn_save < drops_at) ? 1000 : ms;
}

void plat_input_poll(in_state *st)
{
	memset(st, 0, sizeof *st);
	/* A drop that is not waited for would show the save without an end */
	st->pressed[IN_BACK] = (press_b && drawn > 2) || drawn > 4000;
}

bool loadstate_draw_waiting(app *a, const char *line, float fill, const char *legend, unsigned at_ms)
{
	(void)a; (void)fill; (void)legend; (void)at_ms;
	if (!drawn++) first_drawn = frames_ms;
	if (ticks && !stuck && drawn == 3) put("gate", "");   /* the answer comes at this frame */
	if (strcmp(line, T(S_SYNC_LOADING_WIFI))) {
		if (drawn_save + 1 == lost_at) {
			put("says", "SCANNING");
			wifi_now_later(2500);
			thinks = 10;
		}
		if (++drawn_save == drops_at) {
			put("says", "ASSOCIATING");
			wifi_now_later(2500);
		}
	} else {
		drawn_wifi++;
		if (drops_at && drawn_save >= drops_at && ++drop_wifi == 3) {
			put("says", "COMPLETED");
			wifi_now_later(2500);
			save_for = 0;
		}
	}
	/* A look under way at a change has read what was before it, so another */
	if (ticks && drawn % 50 == 0) wifi_now_later(2500);
	if (rejoined_at && drawn == rejoined_at) {
		put("says", "COMPLETED");
		wifi_now_later(2500);
	}
	return true;
}

int syncd_fetching(const char *folder, const char *stem, const char *state_base, const char *bios, char *from,
                   size_t n, int *pct)
{
	(void)folder; (void)stem; (void)state_base; (void)bios;
	snprintf(from, n, "Brick 0C11");
	*pct = 40;
	if (!save_calls++) saw_wifi_first = drawn_wifi > 0;
	return save_calls <= save_for ? 1 : 0;
}

/* src/wifi.c's, whose Linux part has the device's own paths */
int wifi_rejoining(void)
{
	if (thinks) { thinks--; return -1; }
	if (back_no_address) wifi_heard(wifi_now_ms(), WIFI_CONNECTING, "Home", "");
	return coming_back;
}

void wifi_rejoining_anew(void) { anews++; }
void wifi_scan_tend(void) { }
wifi_state wifi_status_read(const char *text, char *ssid, int ssid_cap, char *ip, int ip_cap)
{
	if (ssid && ssid_cap) snprintf(ssid, (size_t)ssid_cap, "Home");
	if (ip && ip_cap) snprintf(ip, (size_t)ip_cap, "192.168.1.7");
	return strstr(text, "COMPLETED") ? WIFI_CONNECTED : strstr(text, "ASSOCIATING") ? WIFI_CONNECTING : WIFI_IDLE;
}

/* ---- the starts ------------------------------------------------------- */

/* The shelf's look has just said Connected, and then `now` is what is */
static void shelf(const char *now)
{
	unsigned t;

	wifi_now_later(1);
	t = wifi_now_ms();
	put("gate", "");
	put("says", "COMPLETED");
	while (!wifi_look_since(t)) ui_frame_rest(2);
	put("says", now);
	wifi_now_later(1);
	frames_ms = first_drawn = 0;
	ticks = stuck = false;
	drops_at = drop_wifi = lost_at = 0;
	thinks = anews = 0;
	save_calls = save_for = drawn_wifi = drawn_save = drawn = rejoined_at = 0;
	levels = osds = 0;
	beside = coming_back = back_no_address = press_b = saw_wifi_first = false;
	radio = true;
}

static void start(void)
{
	static app a;

	sync_start_wait(&a, "saves", "Game", "Game.gba", "", plat_now_ms());
}

int main(int argc, char *argv[])
{
	char *full;
	char self[512], text[1200], say[64] = "";

	(void)argc;
	/* A last stop alone: a busy computer takes its time to start the stand-ins,
	 * and tools/check-run.py knows a hang from that. What went before it is said. */
	alarm(600);
	setvbuf(stdout, NULL, _IOLBF, 0);
	i18n_set(LANG_EN);
	/* A buffer of its own: a path can be PATH_MAX long */
	if (!(full = realpath(argv[0], NULL)) || strlen(full) >= sizeof self) return 1;
	strcpy(self, full);
	free(full);
	snprintf(dir, sizeof dir, "/tmp/zyperos-syncstart-XXXXXX");
	if (!mkdtemp(dir)) return 1;
	mkdir(in("sock"), 0755);
	put("sock/wlan0", "");
	snprintf(text, sizeof text, "#!/bin/sh\nwhile [ ! -e '%s/gate' ]; do sleep 0.02; done\ncat '%s/says'\n", dir, dir);
	put("wpa_cli", text);
	chmod(in("wpa_cli"), 0755);
	{
		static char s[256], l[256], k[256], c[256];

		snprintf(s, sizeof s, "%s", in("no-script"));
		snprintf(l, sizeof l, "%s", in("lock"));
		snprintf(k, sizeof k, "%s", in("sock"));
		snprintf(c, sizeof c, "%s", in("wpa_cli"));
		wifi_now_paths(s, l, k, c);
	}

	printf("a game's start with Sync on:\n");
	shelf("COMPLETED");
	start();
	ck(save_calls == 1 && !drawn, "connected, nothing on its way: it starts, no picture");

	shelf("SCANNING");
	coming_back = true;
	rejoined_at = 3;
	save_for = 2;
	start();
	ck(drawn_wifi >= 3, "a drop just before A: the start waits for Wi-Fi, whatever the shelf held");
	ck(saw_wifi_first && drawn_save == 2, "and for the newer save that it brings, not the older one's start");
	ck(levels >= drawn && osds == drawn, "the volume and brightness keys answer all the while, their level on each picture");

	shelf("SCANNING");
	coming_back = true;
	press_b = true;
	start();
	ck(drawn_wifi && !save_calls, "B plays without it");

	shelf("SCANNING");
	start();
	ck(save_calls == 1 && !drawn, "a drop it does not come back from: no wait");

	shelf("SCANNING");
	coming_back = true;
	thinks = 40;
	rejoined_at = 3;
	start();
	ck(!thinks && drawn_wifi >= 3 && save_calls == 1 && saw_wifi_first,
	   "whether it does takes a while to know: nothing started before it is, then waited for");
	ck(anews == 1, "and an older start's question is not this one's answer");

	shelf("SCANNING");
	coming_back = beside = true;
	start();
	ck(save_calls == 1 && !drawn, "a phone's or a wired network there: no wait for Wi-Fi");

	shelf("SCANNING");
	back_no_address = true;
	rejoined_at = 2;
	start();
	ck(drawn_wifi >= 2 && save_calls == 1, "back since it was asked, with no address yet: waited for");

	shelf("ASSOCIATING");
	rejoined_at = 2;
	start();
	ck(drawn_wifi >= 2 && save_calls == 1, "a join on its way is waited for");

	shelf("ASSOCIATING");
	ticks = stuck = true;
	save_for = 2;
	start();
	ck(drawn_wifi >= 20 && drawn_wifi <= 21 && drawn_save == 2 && save_calls == 3,
	   "a join that does not come: given up after 20 s, once, and what Sync has on its way still waited for");

	shelf("COMPLETED");
	unlink(in("gate"));
	ticks = true;
	start();
	ck(drawn == drawn_wifi && drawn >= 3 && first_drawn >= 300 && first_drawn < 316 && save_calls == 1,
	   "an answer that does not come: the shelf for 300 ms, then the picture until it does");

	shelf("COMPLETED");
	unlink(in("gate"));
	ticks = true;
	save_for = 100000;
	drops_at = 25;
	start();
	ck(drawn_save >= 25 && drop_wifi >= 3 && !save_for,
	   "such an answer is no join: a drop 25 s later, with a save on its way, is waited for");

	shelf("ASSOCIATING");
	ticks = true;
	rejoined_at = 3;
	save_for = 100000;
	drops_at = 25;
	start();
	ck(drawn_save >= 25 && drop_wifi >= 3 && !save_for,
	   "a join that came is over: a drop 25 s after it has 20 s of its own");

	shelf("COMPLETED");
	ticks = true;
	save_for = 100000;
	lost_at = 5;
	drops_at = 30;
	start();
	ck(!thinks && drawn_save >= 30 && drop_wifi >= 3 && !save_for,
	   "asked whether it comes back, and it does not: no join either, one 25 s later is waited for");

	shelf("COMPLETED");
	radio = false;
	start();
	ck(save_calls == 1 && !drawn, "no radio: nothing asked of one");

	snprintf(text, sizeof text, "rm -rf '%s'", dir);
	if (system(text) != 0) fails++;
	snprintf(say, sizeof say, fails ? "%d FAILED" : "all of it", fails);
	printf("check-syncstart: %s\n", say);
	return fails != 0;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* A share to a TV beside one to browsers (src/sharetv.c, src/screenshare.c),
 * both of the real code, on a pretend handheld: whatever becomes of the TV,
 * the browsers' share goes on with its code, its PIN, its viewer and its
 * pipe, and its sender is sent no signal. No TV answers, a TV refuses, a TV
 * goes away in the middle, a zycast that hangs is ended; and the player's
 * Stop on the TV's page ends the TV's alone. */
#include <signal.h>
#include <stdio.h>
#include <string.h>

#include "../src/screenshare.h"
#include "../src/sharetie.h"
#include "../src/sharetv.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static struct { char path[64], text[256]; } F[8];
static long g_next = 100, g_web, g_tv, g_web_signals, g_tv_signals;
static bool g_web_lives, g_tv_lives, g_stubborn;
static int g_fd = 10, g_stopped;
static bool g_open[256];

static int slot(const char *path, bool make)
{
	int none = -1;

	for (int i = 0; i < 8; i++) {
		if (!strcmp(F[i].path, path)) return i;
		if (!F[i].path[0] && none < 0) none = i;
	}
	if (make && none >= 0) snprintf(F[none].path, sizeof F[none].path, "%s", path);
	return make ? none : -1;
}
static bool f_write(const char *path, const char *text)
{
	const int i = slot(path, true);

	if (i >= 0) snprintf(F[i].text, sizeof F[i].text, "%s", text);
	return i >= 0;
}
static bool f_read(const char *path, char *out, unsigned n)
{
	const int i = slot(path, false);

	if (i < 0) return false;
	snprintf(out, n, "%s", F[i].text);
	return true;
}
static void f_remove(const char *path) { const int i = slot(path, false); if (i >= 0) F[i].path[0] = 0; }

/* zycast's file, as src/zycast/main.c writes it */
static void tv_says(const char *state, const char *why)
{
	char t[256];

	snprintf(t, sizeof t, "pid %ld\nstate %s\nwhy %s\nslow 0\nrtt 12\nwaiting 2\nsound 1\nbeat 7\ncapture 1\n", g_tv, state, why);
	f_write(SHARETV_STATE, t);
}
/* zystream's, with one browser that watches */
static void web_says(int port)
{
	char t[256];

	snprintf(t, sizeof t, "pid %ld\nport %d\nviewers 1\npin open\nsize whole\n", g_web, port);
	f_write(SCREENSHARE_STATE, t);
}
static long f_spawn(char *const argv[], int keep)
{
	int port = 0;

	CHECK(g_open[keep]);
	if (strstr(argv[0], "zycast")) { g_tv = ++g_next; g_tv_lives = true; tv_says("connecting", "-"); return g_tv; }
	for (int i = 0; argv[i] && argv[i + 1]; i++)
		if (!strcmp(argv[i], "--port")) sscanf(argv[i + 1], "%d", &port);
	g_web = ++g_next;
	g_web_lives = true;
	web_says(port);
	return g_web;
}
static bool f_capture(void) { return true; }
static bool f_pipe(int fd[2]) { fd[0] = g_fd++; fd[1] = g_fd++; g_open[fd[0]] = g_open[fd[1]] = true; return true; }
static void f_close(int fd) { CHECK(g_open[fd]); g_open[fd] = false; }
static void f_signal(long pid, int sig)
{
	if (pid == g_web) { g_web_signals++; if (sig != SIGHUP) g_web_lives = false; }
	if (pid == g_tv) { g_tv_signals++; if (sig == SIGKILL || !g_stubborn) g_tv_lives = false; }
}
static bool f_alive(long pid) { return (pid == g_web && g_web_lives) || (pid == g_tv && g_tv_lives); }
static void f_sleep(unsigned ms) { (void)ms; }
static bool f_net(char *addr, unsigned n) { snprintf(addr, n, "192.168.1.45"); return true; }
static bool f_random(unsigned char *out, unsigned n) { for (unsigned i = 0; i < n; i++) out[i] = (unsigned char)(i * 37 + 11); return true; }
static void f_notice(screenshare_news what, int count) { (void)count; if (what == SCREENSHARE_STOPPED) g_stopped++; }
static bool f_say(int fd, char what) { (void)fd; (void)what; return true; }
static int  f_hold(void) { return SHARETIE_NONE; }
static bool f_held(int fd) { return g_open[fd]; }
static const screenshare_ops OPS = { f_spawn, f_capture, f_pipe, f_close, f_signal, f_alive, f_sleep, f_net, f_random, f_read, f_write, f_remove, f_notice, f_say, f_hold, f_held };

static unsigned g_now;
static void ticks(int n) { while (n--) { g_now += 300; screenshare_tick(g_now); sharetv_tick(g_now); } }

int main(void)
{
	static const screenshare_places P = { "/card/zystream", "/card/web", "/run/capture.sock", "Pixel 2", "en", NULL };
	static const struct { const char *what, *why; bool played; } WAYS[] = {
		{ "no TV answers", "no-tv", false }, { "a TV that says nothing", "no-answer", false }, { "a TV without the app", "cannot", false },
		{ "a TV that refuses the picture", "refused", false }, { "a TV that goes away while it plays", "closed", true },
		{ "a TV that freezes while it plays", "silent", true }, { "somebody uses its remote", "taken", true }, { "zycast crashes", NULL, true },
		{ "Stop on the TV's page", "stop", true }, { "Stop, and zycast hangs", "hangs", true },
	};
	char code[128], pin[16];

	screenshare_use(&OPS, &P);
	sharetv_use(&OPS, "/card/zycast", "/run/capture.sock", "wlan0");
	CHECK(screenshare_start(false) == SCREENSHARE_OK);
	ticks(2);
	CHECK(screenshare_on() && screenshare_viewers() == 1);
	snprintf(code, sizeof code, "%s", screenshare_code());
	snprintf(pin, sizeof pin, "%s", screenshare_pin());
	CHECK(code[0] && pin[0]);
	for (unsigned i = 0; i < sizeof WAYS / sizeof WAYS[0]; i++) {
		const long web = g_web;
		const int was = fails;

		g_stubborn = false;
		CHECK(sharetv_start("TV", "192.168.1.50", 8009, false));
		ticks(2);
		if (WAYS[i].played) { tv_says("watching", "-"); ticks(2); CHECK(sharetv_state() == TV_ON); }
		if (!WAYS[i].why) g_tv_lives = false;
		else if (!strcmp(WAYS[i].why, "stop")) sharetv_stop();
		else if (!strcmp(WAYS[i].why, "hangs")) { g_stubborn = true; sharetv_stop_now(); ticks(8); }
		else { g_tv_lives = false; tv_says("ended", WAYS[i].why); }
		ticks(4);
		CHECK(!g_tv_lives && sharetv_state() != TV_ON && sharetv_state() != TV_ASKING);
		sharetv_seen();
		CHECK(sharetv_state() == TV_OFF);
		CHECK(screenshare_on() && screenshare_viewers() == 1 && g_web == web && g_web_lives && !g_web_signals && !g_stopped);
		CHECK(!strcmp(code, screenshare_code()) && !strcmp(pin, screenshare_pin()));
		if (fails != was) printf("     ^ %s\n", WAYS[i].what);
	}
	/* One pipe is left open, the browsers' */
	{
		int n = 0;

		for (int i = 0; i < 256; i++) n += g_open[i];
		CHECK(n == 1);
	}
	screenshare_stop();
	CHECK(!screenshare_on() && !g_web_lives);
	printf("sharebeside-check: %s\n", fails ? "FAILED" : "ok");
	return fails != 0;
}

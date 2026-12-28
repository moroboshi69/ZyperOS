/* SPDX-License-Identifier: GPL-3.0-only */
/* src/sharetv.c with a pretend handheld: a file, a zycast that is a flag
 * and the state it would write, and what was told. No process, no socket. */
#include <signal.h>
#include <stdio.h>
#include <string.h>

#include "../src/sharetv.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char g_state[256], g_argv[512], g_told[256], g_net[48] = "192.168.1.45";
static bool g_has_state, g_alive, g_writes_state = true, g_stubborn;
static long g_pid = 100, g_kills, g_terms;

static int g_sound = 1, g_reads;

static void zycast(long pid, const char *state, const char *why, int slow)
{
	snprintf(g_state, sizeof g_state, "pid %ld\nstate %s\nwhy %s\nslow %d\nrtt 12\nwaiting 2\nsound %d\nbeat 7\ncapture %d\n", pid, state, why, slow, g_sound, g_reads);
	g_has_state = true;
}
/* A pipe is two numbers, and which of them are open here */
static int g_next_fd, g_kept;
static bool g_open[64], g_no_pipe;
static bool f_pipe(int fd[2])
{
	if (g_no_pipe) return false;
	fd[0] = g_next_fd++;
	fd[1] = g_next_fd++;
	g_open[fd[0]] = g_open[fd[1]] = true;
	return true;
}
/* The capture: a sender with none to read shows nothing, so each start has it
 * asked for before its zycast */
static bool g_no_capture;
static int g_captures;
static bool f_capture(void) { g_captures++; return !g_no_capture; }
static void f_close(int fd) { CHECK(fd > 2 && fd < 64 && g_open[fd]); g_open[fd] = false; }
static int fds_open(void) { int n = 0; for (int i = 0; i < 64; i++) n += g_open[i]; return n; }

static long f_spawn(char *const argv[], int keep)
{
	CHECK(keep > 2 && g_open[keep]);
	CHECK(g_captures > 0 && !g_no_capture);
	g_kept = keep;
	g_argv[0] = 0;
	for (int i = 0; argv[i]; i++) { strncat(g_argv, argv[i], sizeof g_argv - strlen(g_argv) - 1); strncat(g_argv, " ", sizeof g_argv - strlen(g_argv) - 1); }
	g_alive = true;
	g_pid++;
	if (g_writes_state) zycast(g_pid, "connecting", "-", 0);
	return g_pid;
}
static void f_signal(long pid, int sig)
{
	if (pid != g_pid) return;
	if (sig == SIGTERM) { g_terms++; if (!g_stubborn) g_alive = false; }
	if (sig == SIGKILL) { g_kills++; g_alive = false; }
}
static bool f_alive(long pid) { return pid == g_pid && g_alive; }
static void f_sleep(unsigned ms) { (void)ms; }
static bool f_net(char *addr, unsigned n) { snprintf(addr, n, "%s", g_net); return g_net[0] != 0; }
static bool f_random(unsigned char *out, unsigned n) { memset(out, 7, n); return true; }
static bool f_read(const char *path, char *out, unsigned n)
{
	if (strcmp(path, SHARETV_STATE) || !g_has_state) return false;
	snprintf(out, n, "%s", g_state);
	return true;
}
static bool f_write(const char *path, const char *text) { (void)path; (void)text; CHECK(!"a file written: none is kept but zycast's own"); return false; }
static void f_remove(const char *path) { if (!strcmp(path, SHARETV_STATE)) g_has_state = false; }
static void f_notice(screenshare_news what, int count)
{
	char b[32];
	snprintf(b, sizeof b, "%s:%d ", what == SCREENSHARE_TV_ON ? "on" : what == SCREENSHARE_TV_STOPPED ? "stopped" : what == SCREENSHARE_TV_SLOW ? "slow" : "other", count);
	strncat(g_told, b, sizeof g_told - strlen(g_told) - 1);
}
static const screenshare_ops OPS = { f_spawn, f_capture, f_pipe, f_close, f_signal, f_alive, f_sleep, f_net, f_random, f_read, f_write, f_remove, f_notice, NULL, NULL, NULL };

static unsigned g_now;
static void tick(void) { g_now += 300; sharetv_tick(g_now); }
static void fresh(void)
{
	g_has_state = g_alive = g_stubborn = g_no_pipe = g_no_capture = false;
	g_captures = 0;
	memset(g_open, 0, sizeof g_open);
	g_next_fd = 10;
	g_kept = -1;
	g_writes_state = true;
	g_told[0] = 0;
	g_terms = g_kills = 0;
	snprintf(g_net, sizeof g_net, "192.168.1.45");
	sharetv_use(&OPS, "/bin/zycast", "/run/zyperos/capture.sock", "wlan0");
}

int main(void)
{
	/* An image with no zycast: this is never set up (src/shareview_screen.c,
	 * screenshare_tv_here). Nothing is started, looked at or ended, though a
	 * share's file is there. */
	g_pid = 4000;
	g_alive = true;
	zycast(g_pid, "watching", "-", 0);
	CHECK(!sharetv_start("Living Room TV", "192.168.1.50", 8009, false));
	sharetv_tick(1000);
	sharetv_stop();
	sharetv_stop_now();
	sharetv_settle();
	sharetv_seen();
	CHECK(sharetv_state() == TV_OFF && !sharetv_name()[0] && !g_argv[0] && !g_captures && !g_told[0] && !g_terms && !g_kills && g_has_state);
	/* and set up with no program to start, no share either */
	fresh();
	sharetv_use(&OPS, NULL, "/run/zyperos/capture.sock", "wlan0");
	CHECK(!sharetv_start("Living Room TV", "192.168.1.50", 8009, false) && !g_argv[0] && !g_captures && fds_open() == 0);

	/* a start, the TV takes it, slow and well again, the player stops it */
	fresh();
	CHECK(sharetv_state() == TV_OFF && !sharetv_name()[0]);
	CHECK(sharetv_start("Living Room TV", "192.168.1.50", 8009, false));
	CHECK(!strcmp(g_argv, "/bin/zycast --tv 192.168.1.50 --port 8009 --if wlan0 --cap /run/zyperos/capture.sock --state " SHARETV_STATE " --launcher-fd 10 --fps 30 "));
	CHECK(sharetv_state() == TV_ASKING && !strcmp(sharetv_name(), "Living Room TV"));
	/* zycast has the read end, and this process holds the other alone for as long as the share is on */
	CHECK(g_kept == 10 && !g_open[10] && g_open[11] && fds_open() == 1);
	tick();
	CHECK(sharetv_state() == TV_ASKING && !g_told[0]);
	zycast(g_pid, "watching", "-", 0);
	tick();
	CHECK(sharetv_state() == TV_ON && !strcmp(g_told, "on:0 ") && !sharetv_slow());
	zycast(g_pid, "watching", "-", 1);
	tick();
	CHECK(sharetv_slow() && !strcmp(g_told, "on:0 slow:0 "));
	tick();
	CHECK(!strcmp(g_told, "on:0 slow:0 "));                   /* told as it begins, once */
	zycast(g_pid, "watching", "-", 0);
	tick();
	CHECK(!sharetv_slow());
	/* the TV's sound: only while zycast says that it goes out */
	CHECK(sharetv_sound());
	g_sound = 0;
	zycast(g_pid, "watching", "-", 0);
	tick();
	CHECK(sharetv_state() == TV_ON && !sharetv_sound());
	g_sound = 1;
	zycast(g_pid, "watching", "-", 0);
	tick();
	CHECK(sharetv_sound());
	sharetv_stop();
	CHECK(!sharetv_sound());
	CHECK(sharetv_state() == TV_OFF && g_terms == 1 && !g_alive && !g_has_state && !sharetv_name()[0] && fds_open() == 0);
	CHECK(!strcmp(g_told, "on:0 slow:0 "));                   /* the player's own stop is not news */

	/* a stop that may not wait: told to end, not waited for, and nothing left of it here */
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	g_stubborn = true;
	sharetv_stop_now();
	CHECK(g_terms == 1 && g_kills == 0 && sharetv_state() == TV_OFF && !g_has_state && fds_open() == 0);
	/* ...and one that still lives later is ended for good, told once, whatever it writes meanwhile */
	tick();
	zycast(g_pid, "watching", "-", 0);
	tick();
	CHECK(g_alive && g_terms == 1 && !g_has_state);
	for (int i = 0; i < 6; i++) tick();
	CHECK(!g_alive && g_kills == 1 && sharetv_state() == TV_OFF && !g_told[0]);
	/* ...or before the next start, which has a pipe of its own */
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	g_stubborn = true;
	sharetv_stop_now();
	CHECK(sharetv_start("TV", "192.168.1.50", 8009, false) && g_kills == 1 && strstr(g_argv, "--launcher-fd 12 ") && g_open[13] && fds_open() == 1);
	/* ...or when the launcher leaves */
	sharetv_stop_now();
	sharetv_settle();
	CHECK(!g_alive && g_kills == 2);
	/* no pipe to know by that the launcher lives: no share */
	fresh();
	g_no_pipe = true;
	CHECK(!sharetv_start("TV", "192.168.1.50", 8009, false) && !g_alive && sharetv_state() == TV_OFF);

	/* no capture to read: no share, zycast not started, and nothing left behind */
	fresh();
	g_no_capture = true;
	CHECK(!sharetv_start("TV", "192.168.1.50", 8009, false) && g_captures == 1 && !g_alive && sharetv_state() == TV_OFF && fds_open() == 0);
	/* the TV answers after the capture ended for want of a reader: started again
	 * as zycast says that it reads it, once a share */
	fresh();
	CHECK(sharetv_start("TV", "192.168.1.50", 8009, false) && g_captures == 1);
	tick();
	CHECK(g_captures == 1);
	g_reads = 1;
	zycast(g_pid, "connecting", "-", 0);
	tick();
	tick();
	zycast(g_pid, "watching", "-", 0);
	tick();
	CHECK(g_captures == 2 && sharetv_state() == TV_ON);
	sharetv_stop();
	CHECK(sharetv_start("TV", "192.168.1.50", 8009, false) && g_captures == 3);
	tick();
	CHECK(g_captures == 4);
	sharetv_stop();
	g_reads = 0;

	/* a heavy game: the smaller picture from the start; a zycast that does not end is killed */
	fresh();
	CHECK(sharetv_start("TV", "192.168.1.50", 8009, true) && strstr(g_argv, "--fps 20 --half "));
	g_stubborn = true;
	sharetv_stop();
	CHECK(g_terms == 1 && g_kills == 1 && !g_alive);

	/* no start: a bad port, no address, a zycast that writes no state */
	fresh();
	CHECK(!sharetv_start("TV", "192.168.1.50", 0, false) && !sharetv_start("TV", "", 8009, false) && !g_alive);
	g_writes_state = false;
	CHECK(!sharetv_start("TV", "192.168.1.50", 8009, false) && g_kills == 1 && sharetv_state() == TV_OFF);

	/* a name with a line's end in it is one line */
	fresh();
	CHECK(sharetv_start("TV\naddr 10.0.0.1", "192.168.1.50", 8009, false) && !strcmp(sharetv_name(), "TVaddr 10.0.0.1"));
	sharetv_stop();

	/* its ends, each with its reason; a failure stays until it was shown */
	{
		static const struct { const char *word; tv_why why; } E[] = {
			{ "cannot", TV_WHY_CANNOT }, { "refused", TV_WHY_CANNOT }, { "sound-only", TV_WHY_CANNOT }, { "taken", TV_WHY_TAKEN },
			{ "closed", TV_WHY_GONE }, { "silent", TV_WHY_GONE }, { "no-tv", TV_WHY_GONE }, { "no-answer", TV_WHY_GONE }, { "a-new-word", TV_WHY_GONE },
		};

		for (unsigned i = 0; i < sizeof E / sizeof E[0]; i++) {
			fresh();
			CHECK(sharetv_start("TV", "192.168.1.50", 8009, false));
			g_alive = false;
			zycast(g_pid, "ended", E[i].word, 0);
			tick();
			CHECK(sharetv_state() == TV_FAILED && sharetv_why() == E[i].why && !strcmp(sharetv_name(), "TV") && !g_has_state);
			tick();
			CHECK(sharetv_state() == TV_FAILED);
			sharetv_seen();
			CHECK(sharetv_state() == TV_OFF && !sharetv_name()[0]);
		}
	}
	/* the screen went off: an end, and no failure to show */
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	g_alive = false;
	zycast(g_pid, "ended", "screen-off", 0);
	tick();
	CHECK(sharetv_state() == TV_OFF && !strcmp(g_told, "stopped:0 "));
	/* the capture had no picture: nothing of the TV's to show, and its own reason told */
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	g_alive = false;
	zycast(g_pid, "ended", "no-source", 0);
	tick();
	{
		char want[24];

		snprintf(want, sizeof want, "stopped:%d ", TV_WHY_NO_PICTURE);
		CHECK(sharetv_state() == TV_OFF && !strcmp(g_told, want));
	}
	/* zycast gone with no word */
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	g_alive = false;
	tick();
	CHECK(sharetv_state() == TV_FAILED && sharetv_why() == TV_WHY_GONE);
	/* the Wi-Fi gone: ended at once, and said */
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	zycast(g_pid, "watching", "-", 0);
	tick();
	g_net[0] = 0;
	tick();
	CHECK(sharetv_state() == TV_FAILED && sharetv_why() == TV_WHY_GONE && !g_alive && strstr(g_told, "stopped:2"));

	/* another network, with an address of its own: ended as well */
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	zycast(g_pid, "watching", "-", 0);
	tick();
	snprintf(g_net, sizeof g_net, "10.0.0.7");
	tick();
	CHECK(sharetv_state() == TV_FAILED && sharetv_why() == TV_WHY_GONE && !g_alive && strstr(g_told, "stopped:2"));
	/* no address at the start: no start */
	fresh();
	g_net[0] = 0;
	CHECK(!sharetv_start("TV", "192.168.1.50", 8009, false) && !g_alive);
	/* a launcher that starts and finds a share that runs: never taken back, whatever its file says. Ended, its file gone, and nothing told */
	fresh();
	sharetv_start("Bedroom TV", "192.168.1.51", 8009, false);
	zycast(g_pid, "watching", "-", 0);
	sharetv_use(&OPS, "/bin/zycast", "/run/zyperos/capture.sock", "wlan0");
	CHECK(sharetv_state() == TV_OFF);
	tick();
	CHECK(sharetv_state() == TV_OFF && !sharetv_name()[0] && !g_alive && g_terms == 1 && !g_has_state && !g_told[0]);
	/* one that ended with the launcher that started it: its last word is taken away */
	fresh();
	zycast(g_pid, "ended", "launcher", 0);
	tick();
	CHECK(sharetv_state() == TV_OFF && !g_has_state && !g_told[0]);
	/* and a stop or a start that comes before the first look ends it first */
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	sharetv_use(&OPS, "/bin/zycast", "/run/zyperos/capture.sock", "wlan0");
	sharetv_stop();
	CHECK(!g_alive && !g_has_state);
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	sharetv_use(&OPS, "/bin/zycast", "/run/zyperos/capture.sock", "wlan0");
	CHECK(sharetv_start("TV", "192.168.1.50", 8009, false) && g_terms == 1);
	/* a second start ends the first: never two */
	fresh();
	sharetv_start("TV", "192.168.1.50", 8009, false);
	{
		const long first = g_pid;

		g_terms = 0;
		CHECK(sharetv_start("Bedroom TV", "192.168.1.51", 8009, false) && g_terms == 1 && g_pid != first && !strcmp(sharetv_name(), "Bedroom TV"));
	}

	if (fails) { printf("sharetv-check: %d failed\n", fails); return 1; }
	printf("sharetv-check: ok\n");
	return 0;
}

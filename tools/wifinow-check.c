/* SPDX-License-Identifier: GPL-3.0-only */
/* check-wifi-now: Wi-Fi's one state and its look (src/wifinow.c) against
 * stand-ins for /etc/init.d/wpa_supplicant and wpa_cli, both this program
 * again. Each waits for a file of the check's, a gate, so nothing here goes
 * by a guessed time: a stand-in is where the check says until it opens it.
 * The scripts' own words are tools/wifi-start-check.sh's. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../src/i18n.h"
#include "../src/spawnread.h"
#include "../src/wifinow.h"

#define LONG 10000   /* naps, 20 s and more: only a row that is to fail waits so long */

static char dir[128];
static int  fails;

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

static bool there(const char *name) { return access(in(name), F_OK) == 0; }

static void put(const char *name, const char *text)
{
	FILE *f = fopen(in(name), "w");

	if (!f) { perror(in(name)); exit(1); }
	fputs(text, f);
	fclose(f);
}

static void get(const char *name, char *out, size_t cap)
{
	FILE *f = fopen(in(name), "r");
	size_t n = f ? fread(out, 1, cap - 1, f) : 0;

	out[n] = '\0';
	if (f) fclose(f);
}

static void nap(void)
{
	struct timespec t = { 0, 2000000 };

	nanosleep(&t, NULL);
}

static void wait_for(const char *name) { while (!there(name)) nap(); }

/* The clock of all that is built into this check (-Dclock_gettime=held_clock
 * in its .mk): it stands still, and wifi_now_later alone moves the look's. A
 * busy computer can take a second to start a stand-in; no row goes by that. */
int held_clock(clockid_t id, struct timespec *t)
{
	(void)id;
	t->tv_sec = 1000;
	t->tv_nsec = 0;
	return 0;
}

/* ---- the stand-ins ---------------------------------------------------- */

/* The script: the lock, its word, the gate, then what "how" says comes of it */
static int script(const char *verb)
{
	char how[32], pid[32];
	const bool on = strcmp(verb, "stop") != 0;
	int fd = open(in("lock"), O_WRONLY | O_CREAT | O_APPEND, 0644);

	snprintf(pid, sizeof pid, "%ld", (long)getpid());
	put("asked", pid);
	flock(fd, LOCK_EX);
	get("how", how, sizeof how);
	put("lock", strstr(how, "mute") ? "" : verb);
	put("pid", pid);
	wait_for(on ? "gate-on" : "gate-off");
	if (strstr(how, "fail")) {
		if (!strstr(how, "mute")) put("lock", "failed\n");
		return 1;
	}
	if (on) put("sock/wlan0", ""); else unlink(in("sock/wlan0"));
	if (!strstr(how, "mute")) put("lock", on ? "up\n" : "down\n");
	return 0;
}

static int cli(const char *what)
{
	char text[2048], pid[32];

	snprintf(pid, sizeof pid, "%ld", (long)getpid());
	put(what, pid);
	wait_for("gate-cli");
	get(!strcmp(what, "status") ? "says-status" : !strcmp(what, "signal_poll") ? "says-signal" :
	    !strcmp(what, "scan_results") ? "says-scan" : !strcmp(what, "freq_list") ? "says-band" : "says-list",
	    text, sizeof text);
	fputs(text, stdout);
	return 0;
}

/* ---- the turn --------------------------------------------------------- */

static void clean(const char *how)
{
	static const char *const all[] = { "gate-on", "gate-off", "pid", "asked", "lock", "sock/wlan0" };
	size_t i;

	for (i = 0; i < sizeof all / sizeof all[0]; i++) unlink(in(all[i]));
	put("how", how);
	wifi_now_paths(NULL, NULL, NULL, NULL);
}

/* The turn asked for has the lock and says so */
static long at_work(void)
{
	char pid[32];

	do { nap(); get("pid", pid, sizeof pid); } while (!pid[0]);
	return atol(pid);
}

static wifi_turn_state settled(str_id *why)
{
	wifi_turn_state s;

	while ((s = wifi_turn_now(why)) == WIFI_TURN_UP || s == WIFI_TURN_DOWN) nap();
	return s;
}

static void turns(void)
{
	str_id why;
	long pid;
	int i;

	printf("a turn, by its script's end:\n");
	clean("ok");
	ck(wifi_turn_now(NULL) == WIFI_TURN_OFF, "off");
	wifi_turn(true);
	ck(wifi_turn_now(NULL) == WIFI_TURN_UP, "on its way from the press on");
	at_work();
	for (i = 0; i < 50; i++) nap();
	ck(wifi_turn_now(NULL) == WIFI_TURN_UP, "and for as long as its script works");
	put("gate-on", "");
	ck(settled(NULL) == WIFI_TURN_ON, "then on");
	unlink(in("pid"));
	wifi_turn(true);
	ck(!there("pid") && wifi_turn_now(NULL) == WIFI_TURN_ON, "On again starts nothing");
	wifi_turn(false);
	ck(wifi_turn_now(NULL) == WIFI_TURN_DOWN, "off again: on its way");
	put("gate-off", "");
	ck(settled(NULL) == WIFI_TURN_OFF, "then off");

	printf("a script that fails, the adapter pulled in the middle too:\n");
	clean("fail");
	wifi_turn(true);
	put("gate-on", "");
	ck(settled(&why) == WIFI_TURN_FAILED && why == S_WIFI_DID_NOT_COME_UP, "failed, with its line");
	wifi_now_paths(NULL, NULL, NULL, NULL);
	ck(wifi_turn_now(&why) == WIFI_TURN_FAILED, "a new launcher still has it to tell");
	wifi_turn_told();
	ck(wifi_turn_now(NULL) == WIFI_TURN_OFF, "told, it is off");
	wifi_now_paths(NULL, NULL, NULL, NULL);
	ck(wifi_turn_now(NULL) == WIFI_TURN_OFF, "for a new launcher too");

	printf("a script that hangs, then dies:\n");
	clean("ok");
	wifi_turn(true);
	pid = at_work();
	for (i = 0; i < 100; i++) nap();
	ck(wifi_turn_now(NULL) == WIFI_TURN_UP, "still on its way: no time ends it");
	kill((pid_t)pid, SIGKILL);
	ck(settled(&why) == WIFI_TURN_FAILED && why == S_WIFI_DID_NOT_COME_UP, "its death does, as a failure");
	clean("ok");
	put("sock/wlan0", "");
	wifi_turn(false);
	pid = at_work();
	kill((pid_t)pid, SIGKILL);
	ck(settled(&why) == WIFI_TURN_FAILED && why == S_WIFI_NOT_OFF, "an Off that dies has its own line");
	wifi_turn_told();
	ck(wifi_turn_now(NULL) == WIFI_TURN_ON, "told, it is what the supplicant says: on");

	clean("ok");
	put("lock", "start\n");
	put("sock/wlan0", "");
	ck(wifi_turn_now(&why) == WIFI_TURN_FAILED && why == S_WIFI_DID_NOT_COME_UP,
	   "a start that died with its supplicant up, which joins nothing");
	clean("ok");
	put("lock", "kept\n");
	ck(wifi_turn_now(&why) == WIFI_TURN_FAILED && why == S_WIFI_NOT_OFF, "an Off with a step that hung too");
	wifi_turn_told();
	ck(wifi_turn_now(NULL) == WIFI_TURN_OFF, "told, it is off");

	printf("asked for again while it works:\n");
	clean("ok");
	put("sock/wlan0", "");
	wifi_turn(false);
	at_work();
	unlink(in("asked"));
	unlink(in("pid"));
	wifi_turn(true);
	ck(wifi_turn_now(NULL) == WIFI_TURN_UP, "Off, On: on its way on");
	wifi_turn(false);
	for (i = 0; i < 50; i++) { wifi_look_tend(); nap(); }
	ck(wifi_turn_now(NULL) == WIFI_TURN_DOWN && !there("asked"), "Off, On, Off: no second script waits beside the first");
	put("gate-off", "");
	ck(settled(NULL) == WIFI_TURN_OFF && !there("asked"), "off, and the On between never ran");
	clean("ok");
	put("sock/wlan0", "");
	wifi_turn(false);
	at_work();
	wifi_turn(true);
	put("gate-off", "");
	put("gate-on", "");
	while (there("sock/wlan0")) nap();
	while (!there("sock/wlan0")) { wifi_look_tend(); nap(); }
	ck(settled(NULL) == WIFI_TURN_ON, "Off, On: on, with only the loop's tending");

	printf("others that turn it:\n");
	clean("ok");
	wifi_turn(true);
	at_work();
	wifi_now_paths(NULL, NULL, NULL, NULL);
	ck(wifi_turn_now(NULL) == WIFI_TURN_UP, "a start this launcher did not make: the boot's, a page's");
	unlink(in("asked"));
	wifi_turn(true);
	ck(!there("asked"), "On beside it starts no second");
	unlink(in("pid"));
	wifi_turn(false);
	wait_for("asked");
	ck(wifi_turn_now(NULL) == WIFI_TURN_DOWN, "Off beside it is taken");
	ck(!there("pid"), "and waits for it");
	put("gate-on", "");
	at_work();
	put("gate-off", "");
	ck(settled(NULL) == WIFI_TURN_OFF, "so the last one asked for is what comes of it");
	clean("ok");
	put("sock/wlan0", "");
	wifi_turn(false);
	at_work();
	wifi_now_paths(NULL, NULL, NULL, NULL);
	wifi_turn(true);
	put("gate-off", "");
	put("gate-on", "");
	ck(settled(NULL) == WIFI_TURN_ON, "an On during another's Off too");

	printf("the hotspot's radio, and a system from before the words:\n");
	clean("ok");
	put("lock", "radio\n");
	{
		int fd = open(in("lock"), O_RDONLY);

		flock(fd, LOCK_EX);
		ck(wifi_turn_now(NULL) == WIFI_TURN_OFF, "the hotspot's chip on its way is not Wi-Fi's");
		put("lock", "down\n");
		ck(wifi_turn_now(NULL) == WIFI_TURN_DOWN, "a stop that has said its end and still has the lock is one");
		close(fd);
	}
	clean("mute");
	wifi_turn(true);
	at_work();
	ck(wifi_turn_now(NULL) == WIFI_TURN_UP, "no word: on its way by its process");
	put("gate-on", "");
	ck(settled(NULL) == WIFI_TURN_ON, "and on");
	unlink(in("sock/wlan0"));
	ck(wifi_turn_now(NULL) == WIFI_TURN_OFF, "a page's Off after it is no failure");
	clean("ok");
	put("sock/wlan0", "");
	put("lock", "failed\n");
	ck(wifi_turn_now(NULL) == WIFI_TURN_ON, "a start that failed beside a supplicant that answers: on");
	clean("mute fail");
	wifi_turn(true);
	put("gate-on", "");
	ck(settled(&why) == WIFI_TURN_FAILED && why == S_WIFI_DID_NOT_COME_UP, "a failure is one there too");
}

/* ---- the look --------------------------------------------------------- */

/* Asked as frames do, until an answer newer than `count` */
static const wifi_held *past(unsigned count)
{
	const wifi_held *w;

	while ((w = wifi_look())->count == count) nap();
	return w;
}

static const wifi_held *since(unsigned asked)
{
	const wifi_held *w;

	while (!(w = wifi_look_since(asked))) nap();
	return w;
}

/* The question on its way, by its process */
static long asking(void)
{
	char pid[32];

	do { nap(); get("status", pid, sizeof pid); } while (!pid[0]);
	return atol(pid);
}

static int  back;           /* what the supplicant says of a drop */
static int  backs, thinks;  /* asked so often, and answered after so many */

static int rejoining(void)
{
	backs++;
	if (thinks) { thinks--; return -1; }
	return back;
}

static bool coming(bool other)
{
	unsigned asked;
	bool known, c;

	wifi_now_later(1);
	asked = wifi_now_ms();
	while (c = wifi_coming(asked, other, rejoining, &known), !known) nap();
	return c;
}

static void looks(void)
{
	static const char home[] = "bssid=02:00:00:00:00:01\nssid=Home\nwpa_state=COMPLETED\nip_address=192.168.1.7\n";
	const wifi_held *w;
	unsigned t0, c;
	long pid;
	int i;

	printf("the look, with nothing waited on:\n");
	clean("ok");
	unlink(in("status"));
	put("says-status", home);
	put("says-signal", "RSSI=-60\nLINKSPEED=72\n");
	w = wifi_look();
	ck(w->state == WIFI_OFF && !there("status"), "no supplicant: off, and nobody asked");
	ck(wifi_look_since(wifi_now_ms()) != NULL, "which is an answer at once");
	put("sock/wlan0", "");
	c = w->count;
	for (i = 0; i < 100; i++) w = wifi_look();   /* one that waited would never end: the gate is shut */
	ck(w->count == c, "a hundred frames go by while wpa_cli thinks");
	ck(w->state == WIFI_CONNECTING, "until its first answer it is connecting");
	put("gate-cli", "");
	w = past(c);
	ck(w->state == WIFI_CONNECTED && !strcmp(w->ssid, "Home") && !strcmp(w->ip, "192.168.1.7") &&
	   strstr(w->signal, "RSSI=-60"), "then the network, the address and the signal together");
	unlink(in("status"));
	wifi_now_later(1999);
	for (i = 0; i < 50; i++) { wifi_look(); nap(); }
	ck(!there("status"), "not asked again before two seconds");

	printf("an answer's age:\n");
	/* Sync before a game: Wi-Fi dropped a moment after the shelf's answer */
	put("says-status", "wpa_state=SCANNING\n");
	unlink(in("gate-cli"));
	t0 = wifi_now_ms();
	ck(wifi_look()->state == WIFI_CONNECTED && !wifi_look_since(t0),
	   "a drop in those two seconds: the shelf's answer is not one to a start's question");
	put("gate-cli", "");
	ck(since(t0)->state != WIFI_CONNECTED, "and the one that is says so");
	put("says-status", home);
	wifi_now_later(5000);
	past(wifi_look()->count);
	put("says-status", "wpa_state=SCANNING\n");
	back = 1;
	backs = 0;
	ck(wifi_look()->state == WIFI_CONNECTED && coming(false) && backs == 1,
	   "Sync's start after that drop waits, as the supplicant comes back from it");
	ck(!coming(true), "not with another way out there");
	thinks = 5;
	backs = 0;
	ck(coming(false) && backs == 6, "what it says of the drop takes a while: not known until then");
	back = 0;
	ck(!coming(false), "nor when it does not come back");
	put("says-status", "wpa_state=ASSOCIATING\n");
	backs = 0;
	ck(coming(true) && !backs, "a join on its way is waited for");
	put("says-status", home);
	ck(!coming(false) && !backs, "connected: nothing more asked, no wait");
	/* A question already on its way when the start asks */
	put("says-status", home);
	wifi_now_later(5000);
	unlink(in("gate-cli"));
	unlink(in("status"));
	wifi_look();
	asking();
	wifi_now_later(10);
	t0 = wifi_now_ms();
	wifi_look_since(t0);
	put("says-status", "wpa_state=SCANNING\n");
	unlink(in("status"));
	put("gate-cli", "");
	w = since(t0);
	ck(there("status") && w->state != WIFI_CONNECTED, "one asked before the start's question does not answer it");
	/* The Link Cable's network, heard long ago */
	put("says-status", home);
	wifi_heard(wifi_now_ms(), WIFI_CONNECTED, "Link", "10.0.0.2");
	wifi_now_later(3600000);
	unlink(in("status"));
	c = wifi_look()->count;
	for (i = 0; i < LONG && !there("status"); i++) nap();
	ck(there("status"), "heard an hour ago: asked again at the first look");
	ck(!strcmp(past(c)->ssid, "Home"), "and the answer is today's");
	/* One that ended with nobody looking */
	wifi_now_later(5000);
	unlink(in("status"));
	c = wifi_look()->count;
	pid = asking();
	while (spawn_alive(pid)) { wifi_look_tend(); nap(); }
	for (i = 0; i < 20; i++) { wifi_look_tend(); nap(); }
	put("says-status", "wpa_state=SCANNING\n");
	wifi_now_later(3600000);
	w = past(c);
	ck(w->state != WIFI_CONNECTED, "an answer nobody took for an hour is not taken");

	printf("beside what others wait for:\n");
	put("says-status", home);
	wifi_now_later(5000);
	past(wifi_look()->count);
	wifi_now_later(5000);
	unlink(in("gate-cli"));
	unlink(in("status"));
	wifi_look();
	asking();
	put("says-status", "wpa_state=INACTIVE\n");
	wifi_heard(wifi_now_ms(), WIFI_IDLE, "", "");
	unlink(in("status"));
	put("gate-cli", "");
	c = wifi_look()->count;
	w = past(c);
	ck(there("status") && w->state == WIFI_IDLE, "an older question's answer never goes over what was heard");
	put("says-status", home);
	put("says-signal", "RSSI=-80\n");
	for (i = 0; i < 2; i++) {
		wifi_heard(wifi_now_ms(), WIFI_CONNECTED, "Home", "192.168.1.7");
		wifi_now_later(1900);
		wifi_look();
	}
	for (i = 0; i < LONG && !strstr(wifi_look()->signal, "RSSI=-80"); i++) nap();
	ck(strstr(wifi_look()->signal, "RSSI=-80") != NULL, "the signal goes on while another asks every two seconds");

	put("says-status", "wpa_state=COMPLETED\nssid=Home\n");
	wifi_now_later(5000);
	w = past(wifi_look()->count);
	ck(w->state == WIFI_CONNECTING && !w->signal[0], "joined with no address yet: connecting");

	unlink(in("gate-cli"));
	unlink(in("status"));
	wifi_now_later(5000);
	wifi_look();
	pid = asking();
	unlink(in("sock/wlan0"));
	ck(wifi_look()->state == WIFI_OFF, "the supplicant gone: off at once");
	for (i = 0; i < LONG && spawn_alive(pid); i++) { wifi_look_tend(); nap(); }
	ck(!spawn_alive(pid), "and the question to it ended and reaped, with nobody looking");
	put("gate-cli", "");
	/* A start in the seconds after the hotspot closed */
	clean("ok");
	wifi_turn(true);
	backs = 0;
	ck(coming(false) && !backs, "off and being turned on: a game's start waits for it");
	ck(!coming(true), "not with another way out there");
	put("gate-on", "");
	settled(NULL);
}

#ifdef __linux__   /* src/wifi.c's own, the handhelds' */
static int rejoined(void)
{
	int is;

	while ((is = wifi_rejoining()) < 0) nap();
	return is;
}

static void drops(void)
{
	int i, n = 0;

	printf("a drop, and whether it comes back:\n");
	clean("ok");
	ck(wifi_rejoining() == 0, "no supplicant: no, and nobody asked");
	put("sock/wlan0", "");
	put("says-status", "wpa_state=SCANNING\n");
	put("says-scan", "bssid / frequency / signal level / flags / ssid\n"
	                 "02:00:00:00:00:01\t2412\t-45\t[WPA2-PSK-CCMP][ESS]\tHome\n");
	put("says-list", "network id / ssid / bssid / flags\n0\tHome\tany\t\n");
	unlink(in("gate-cli"));
	for (i = 0; i < 100; i++) n += wifi_rejoining() == -1;
	ck(n == 100, "a hundred frames go by while wpa_cli thinks");
	put("gate-cli", "");
	ck(rejoined() == 1, "its network is in the air: it comes back");
	put("says-band", "5180 5240\n");
	ck(rejoined() == 0, "kept to 5 GHz and heard on 2.4 alone: it does not");
	put("says-band", "2412 2437\n");
	ck(rejoined() == 1, "kept to the band it is heard on: it does");
	unlink(in("says-band"));
	put("says-scan", "bssid / frequency / signal level / flags / ssid\n");
	ck(rejoined() == 0, "its network is away: it does not");
	/* A start that was left, its question still on its way */
	unlink(in("gate-cli"));
	unlink(in("status"));
	wifi_rejoining();
	asking();
	put("says-status", "wpa_state=ASSOCIATING\n");
	unlink(in("status"));
	wifi_rejoining_anew();
	put("gate-cli", "");
	ck(rejoined() == 1 && there("status"), "given up: the next answer is to a new question");
}
#endif

int main(int argc, char *argv[])
{
	char *full;
	char self[512], text[1200];

	if (argc > 3) {
		snprintf(dir, sizeof dir, "%s", argv[2]);
		return !strcmp(argv[1], "--script") ? script(argv[3]) : cli(argv[argc - 1]);
	}
	/* A last stop alone: a busy computer takes its time to start the stand-ins,
	 * and tools/check-run.py knows a hang from that. What went before it is said. */
	alarm(600);
	setvbuf(stdout, NULL, _IOLBF, 0);
	i18n_set(LANG_EN);
	/* A buffer of its own: a path can be PATH_MAX long */
	if (!(full = realpath(argv[0], NULL)) || strlen(full) >= sizeof self) return 1;
	strcpy(self, full);
	free(full);
	snprintf(dir, sizeof dir, "/tmp/zyperos-wifinow-XXXXXX");
	if (!mkdtemp(dir)) return 1;
	mkdir(in("sock"), 0755);
	snprintf(text, sizeof text, "#!/bin/sh\nexec '%s' --script '%s' \"$1\"\n", self, dir);
	put("script", text);
	snprintf(text, sizeof text, "#!/bin/sh\nexec '%s' --cli '%s' \"$@\"\n", self, dir);
	put("wpa_cli", text);
	chmod(in("script"), 0755);
	chmod(in("wpa_cli"), 0755);
	{
		static char s[256], l[256], k[256], c[256];

		snprintf(s, sizeof s, "%s", in("script"));
		snprintf(l, sizeof l, "%s", in("lock"));
		snprintf(k, sizeof k, "%s", in("sock"));
		snprintf(c, sizeof c, "%s", in("wpa_cli"));
		wifi_now_paths(s, l, k, c);
	}
	turns();
	looks();
#ifdef __linux__
	drops();
#else
	puts("  skipped: a network that drops, no netlink here");
#endif
	snprintf(text, sizeof text, "rm -rf '%s'", dir);
	if (system(text) != 0) fails++;
	if (fails) printf("%d FAILED\n", fails);
	else printf("check-wifi-now: all of it\n");
	return fails != 0;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* check-hotend: the hotspot's end (src/hotend.c), as the launcher hands it
 * over, against stand-ins for hostapd, udhcpd and /etc/init.d/wpa_supplicant,
 * all this program again. Each writes what it did to one log, in order, and
 * the script waits for a file of the check's, a gate: nothing goes by a
 * guessed time. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../src/hotend.h"
#include "../src/i18n.h"
#include "../src/spawn.h"
#include "../src/spawnread.h"
#include "../src/wifinow.h"

static char dir[128], self[512];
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

static const char *get(const char *name)
{
	static char out[1024];
	FILE *f = fopen(in(name), "r");
	size_t n = f ? fread(out, 1, sizeof out - 1, f) : 0;

	out[n] = '\0';
	if (f) fclose(f);
	return out;
}

/* One write to a file opened for appending: whole, whoever else writes */
static void say(const char *what)
{
	char line[64];
	int fd = open(in("log"), O_WRONLY | O_CREAT | O_APPEND, 0644);
	int n = snprintf(line, sizeof line, "%s;", what);

	if (fd < 0 || write(fd, line, (size_t)n) != n) _exit(9);
	close(fd);
}

static void nap(void)
{
	struct timespec t = { 0, 2000000 };

	nanosleep(&t, NULL);
}

static void wait_for(const char *name) { while (!there(name)) nap(); }

/* ---- the stand-ins ---------------------------------------------------- */

static volatile sig_atomic_t g_term;
static void on_term(int s) { (void)s; g_term = 1; }

/* A server that goes at TERM, or one that does not hear it ("deaf") */
static int server(const char *name, const char *how)
{
	char up[64];

	signal(SIGTERM, !strcmp(how, "deaf") ? SIG_IGN : on_term);
	snprintf(up, sizeof up, "up-%s", name);
	put(up, "");
	while (!g_term) nap();
	say(name);
	return 0;
}

static int script(const char *verb)
{
	const bool on = strcmp(verb, "stop") != 0;
	int fd = open(in("lock"), O_WRONLY | O_CREAT | O_APPEND, 0644);

	flock(fd, LOCK_EX);
	put("lock", verb);
	say(verb);
	wait_for(on ? "gate-on" : "gate-off");
	if (on && there("no-adapter")) {
		put("lock", "failed\n");
		return 1;
	}
	if (on) put("sock/wlan0", ""); else unlink(in("sock/wlan0"));
	put("lock", on ? "up\n" : "down\n");
	return 0;
}

/* ---- the rows --------------------------------------------------------- */

static void clean(void)
{
	static const char *const all[] = { "gate-on", "gate-off", "lock", "lock.job", "log", "sock/wlan0", "no-adapter",
	                                   "up-hostapd", "up-udhcpd", "up-other" };
	size_t i;

	for (i = 0; i < sizeof all / sizeof all[0]; i++) unlink(in(all[i]));
	wifi_now_paths(NULL, NULL, NULL, NULL);
}

/* A server up, by its own name in /proc as the real one has it */
static long up(const char *name, const char *how)
{
	char path[256], ready[64];
	char *argv[] = { path, (char *)"--server", dir, (char *)name, (char *)how, NULL };
	long pid;

	snprintf(path, sizeof path, "%s", in(name));
	pid = spawn_detached(argv, NULL, NULL);
	snprintf(ready, sizeof ready, "up-%s", name);
	if (pid <= 0) { perror(path); exit(1); }
	wait_for(ready);
	return pid;
}

static wifi_turn_state settled(str_id *why)
{
	while (wifi_turn_pid()) nap();
	return wifi_turn_now(why);
}

static hotend both(bool off, bool wifi)
{
	hotend h = { .script = in("script"), .iface = "", .off = off, .wifi = wifi };

	h.udhcpd = up("udhcpd", "");
	h.hostapd = up("hostapd", "");
	return h;
}

static void gates(void)
{
	put("gate-on", "");
	put("gate-off", "");
}

static void ends(void)
{
	static char path[256];
	str_id why;
	hotend h;
	long other;
	int i, n = 0;

	snprintf(path, sizeof path, "%s", in("script"));
	printf("the hotspot closed, Wi-Fi on before it:\n");
	clean();
	h = both(true, true);
	h.script = path;
	ck(hotend_start(&h), "handed over");
	for (i = 0; i < 100; i++) {
		n += wifi_turn_now(NULL) == WIFI_TURN_UP;
		wifi_look_tend();
	}
	ck(n == 100, "a hundred frames go by, Wi-Fi turning on in each");
	wait_for("log");
	while (!strstr(get("log"), "stop;")) nap();
	ck(!strcmp(get("log"), "udhcpd;hostapd;stop;"), "its servers gone, then the radio off");
	ck(!spawn_alive(h.hostapd) && !spawn_alive(h.udhcpd), "both of them ended");
	for (i = 0; i < 50; i++) nap();
	ck(!strstr(get("log"), "start"), "Wi-Fi not before the radio is off");
	gates();
	ck(settled(NULL) == WIFI_TURN_ON, "then on");
	ck(!strcmp(get("log"), "udhcpd;hostapd;stop;start;"), "in that order, each once");

	printf("an adapter, whose radio has no off:\n");
	clean();
	h = both(false, true);
	h.script = path;
	gates();
	ck(hotend_start(&h) && settled(NULL) == WIFI_TURN_ON && !strcmp(get("log"), "udhcpd;hostapd;start;"),
	   "Wi-Fi back on after the servers");

	printf("Wi-Fi off before it:\n");
	clean();
	h = both(true, false);
	h.script = path;
	ck(hotend_start(&h) && wifi_turn_now(NULL) == WIFI_TURN_OFF && wifi_turn_pid() && !wifi_to_be_on(),
	   "off all through it, and the next hotspot can see it is at work");
	gates();
	ck(settled(NULL) == WIFI_TURN_OFF && !strcmp(get("log"), "udhcpd;hostapd;stop;"), "the radio off, nothing on");

	printf("the switch pressed meanwhile:\n");
	clean();
	h = both(false, true);
	h.script = path;
	ck(hotend_start(&h) && wifi_to_be_on(), "Wi-Fi coming back");
	wifi_turn(false);
	ck(wifi_turn_now(NULL) == WIFI_TURN_DOWN && !wifi_to_be_on(), "Off: on its way off");
	gates();
	ck(settled(NULL) == WIFI_TURN_OFF && !strcmp(get("log"), "udhcpd;hostapd;start;stop;"), "off, after the end's own on");
	clean();
	h = both(true, false);
	h.script = path;
	hotend_start(&h);
	wifi_turn(true);
	ck(wifi_turn_now(NULL) == WIFI_TURN_UP, "On after a hotspot with no Wi-Fi before it: on its way");
	gates();
	ck(settled(NULL) == WIFI_TURN_ON && !strcmp(get("log"), "udhcpd;hostapd;stop;start;"), "on, after the radio's off");

	printf("what was still at work as it closed:\n");
	clean();
	other = up("other", "");
	h = both(true, true);
	h.script = path;
	h.first[0] = other;
	gates();
	hotend_start(&h);
	for (i = 0; i < 100; i++) nap();
	ck(!there("log"), "the supplicant's own stop is waited for: nothing is touched");
	kill((pid_t)other, SIGTERM);
	ck(settled(NULL) == WIFI_TURN_ON && !strcmp(get("log"), "other;udhcpd;hostapd;stop;start;"), "then the rest");

	printf("servers that do not go:\n");
	clean();
	h = both(false, true);
	h.script = path;
	kill((pid_t)h.hostapd, SIGKILL);
	while (spawn_alive(h.hostapd)) nap();
	unlink(in("up-hostapd"));
	h.hostapd = up("hostapd", "deaf");
	gates();
	hotend_start(&h);
	ck(settled(NULL) == WIFI_TURN_ON && !spawn_alive(h.hostapd) && !strcmp(get("log"), "udhcpd;start;"),
	   "a hostapd that does not hear TERM is killed, and Wi-Fi comes back");

#ifdef __linux__   /* by /proc */
	clean();
	other = up("other", "");
	h = (hotend){ .script = path, .iface = "", .wifi = true, .hostapd = other };
	gates();
	hotend_start(&h);
	ck(settled(NULL) == WIFI_TURN_ON && spawn_alive(other), "a number that is another program's by now is left alone");
	kill((pid_t)other, SIGKILL);
	/* The launcher's own child, which nobody reaps until the next start */
	clean();
	other = fork();
	if (!other) _exit(0);
	h = (hotend){ .script = path, .iface = "", .wifi = true, .first = { other, 0, 0 } };
	gates();
	hotend_start(&h);
	ck(settled(NULL) == WIFI_TURN_ON, "one that ended and was not reaped is not waited for");
	waitpid((pid_t)other, NULL, 0);
#else
	puts("  skipped: the programs by their names, no /proc here");
#endif

	printf("Wi-Fi that does not come back, and a launcher that goes:\n");
	clean();
	h = both(false, true);
	h.script = path;
	put("no-adapter", "");
	gates();
	hotend_start(&h);
	ck(settled(&why) == WIFI_TURN_FAILED && why == S_WIFI_DID_NOT_COME_UP, "said as any turn's failure is");
	clean();
	h = both(true, true);
	h.script = path;
	other = fork();
	if (!other) _exit(hotend_start(&h) ? 0 : 1);
	waitpid((pid_t)other, &i, 0);
	ck(wifi_turn_now(NULL) == WIFI_TURN_UP && wifi_turn_pid() && wifi_to_be_on(),
	   "the next launcher has Wi-Fi turning on, before the script has said a word");
	gates();
	while (!there("sock/wlan0")) nap();
	ck(i == 0 && !strcmp(get("log"), "udhcpd;hostapd;stop;start;"), "the launcher gone right after it: all of it still");
	ck(settled(NULL) == WIFI_TURN_ON, "and has it on after");
	wifi_now_paths(NULL, NULL, NULL, NULL);
	ck(!wifi_turn_pid() && wifi_turn_now(NULL) == WIFI_TURN_ON, "an end that is over is no turn for the one after");
	clean();
	h = both(true, false);
	h.script = path;
	hotend_start(&h);
	wifi_now_paths(NULL, NULL, NULL, NULL);
	ck(wifi_turn_now(NULL) == WIFI_TURN_OFF && wifi_turn_pid(),
	   "a new launcher with Wi-Fi off before: off, and its next hotspot sees the end at work");
	wifi_turn(true);
	ck(wifi_turn_now(NULL) == WIFI_TURN_UP, "its press on the switch is kept");
	gates();
	ck(settled(NULL) == WIFI_TURN_ON && !strcmp(get("log"), "udhcpd;hostapd;stop;start;"), "and comes after that end");
	clean();
	h = both(false, true);
	h.script = path;
	hotend_start(&h);
	wifi_turn(false);
	wifi_now_paths(NULL, NULL, NULL, NULL);
	ck(wifi_turn_now(NULL) == WIFI_TURN_DOWN && !wifi_to_be_on(), "Off pressed, then a launcher anew: still on its way off");
	gates();
	ck(settled(NULL) == WIFI_TURN_OFF && !strcmp(get("log"), "udhcpd;hostapd;start;stop;"), "and off after that end");
	clean();
	h = both(false, true);
	h.script = path;
	hotend_start(&h);
	other = wifi_turn_pid();
	wifi_turn(false);
	gates();
	while (spawn_alive(other)) nap();
	ck(there("sock/wlan0"), "Off pressed, and the end over with no launcher there: Wi-Fi is on");
	wifi_now_paths(NULL, NULL, NULL, NULL);
	ck(settled(NULL) == WIFI_TURN_OFF && !strcmp(get("log"), "udhcpd;hostapd;start;stop;"), "the next launcher turns it off");
	wifi_turn(true);
	ck(settled(NULL) == WIFI_TURN_ON, "On, pressed after that");
	wifi_now_paths(NULL, NULL, NULL, NULL);
	ck(!wifi_turn_pid() && wifi_turn_now(NULL) == WIFI_TURN_ON, "and no launcher after it turns it off again");
#ifdef __linux__   /* by /proc */
	clean();
	other = up("other", "");
	{
		char text[64];

		snprintf(text, sizeof text, "%ld 1 1 1\n", other);
		put("lock.job", text);
	}
	ck(!wifi_turn_pid() && wifi_turn_now(NULL) == WIFI_TURN_OFF, "its number, another program's by now: no turn");
	kill((pid_t)other, SIGKILL);
#else
	puts("  skipped: the programs by their names, no /proc here");
#endif

	printf("what waits for it:\n");
	clean();
	h = both(false, true);
	h.script = path;
	hotend_start(&h);
	other = fork();
	if (!other) {
		for (i = 0; i < 100; i++) nap();
		gates();
		_exit(0);
	}
	wifi_turn_wait();
	ck(there("sock/wlan0") && wifi_turn_now(NULL) == WIFI_TURN_ON, "a page's own turn starts after its end");
	waitpid((pid_t)other, NULL, 0);
	clean();
	hotend_program(in("away"));
	h = (hotend){ .script = path, .iface = "", .wifi = true };
	ck(!hotend_start(&h) && !wifi_turn_pid(), "no program to start for it: said, and no turn");
}

int main(int argc, char *argv[])
{
	static char s[256], l[256], k[256];
	static const char *const names[] = { "hostapd", "udhcpd", "other" };
	char text[1200], *full;
	size_t i;

	if (argc > 1 && !strcmp(argv[1], HOTEND_ARG)) return hotend_main(argc, argv);
	if (argc > 3) {
		snprintf(dir, sizeof dir, "%s", argv[2]);
		return !strcmp(argv[1], "--script") ? script(argv[3]) : server(argv[3], argc > 4 ? argv[4] : "");
	}
	alarm(600);
	i18n_set(LANG_EN);
	/* A buffer of its own: a path can be PATH_MAX long */
	if (!(full = realpath(argv[0], NULL)) || strlen(full) >= sizeof self) return 1;
	strcpy(self, full);
	free(full);
	hotend_program(self);
	snprintf(dir, sizeof dir, "/tmp/zyperos-hotend-XXXXXX");
	if (!mkdtemp(dir)) return 1;
	mkdir(in("sock"), 0755);
	for (i = 0; i < sizeof names / sizeof names[0]; i++)
		if (symlink(self, in(names[i])) != 0) return 1;
	snprintf(text, sizeof text, "#!/bin/sh\nexec '%s' --script '%s' \"$1\"\n", self, dir);
	put("script", text);
	chmod(in("script"), 0755);
	snprintf(s, sizeof s, "%s", in("script"));
	snprintf(l, sizeof l, "%s", in("lock"));
	snprintf(k, sizeof k, "%s", in("sock"));
	wifi_now_paths(s, l, k, NULL);
	ends();
	snprintf(text, sizeof text, "rm -rf '%s'", dir);
	if (system(text) != 0) fails++;
	if (fails) printf("%d FAILED\n", fails);
	else printf("check-hotend: all of it\n");
	return fails != 0;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* See wifinow.h. */
#include "wifinow.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <time.h>
#include <unistd.h>

#include "spawn.h"
#include "spawnread.h"

#define ASK_S    10            /* wpa_cli's own bound for an answer */
#define EVERY_MS 2000u

static const char *g_script = "/etc/init.d/wpa_supplicant";
static const char *g_lock   = "/var/run/wpa_supplicant.lock";
static const char *g_sock   = "/var/run/wpa_supplicant";
static const char *g_cli    = "/usr/sbin/wpa_cli";

/* This launcher's own turns, one at a time: its script is the turn from the
 * moment it is asked for, also while it waits for the lock. One asked for
 * meanwhile is remembered, the last one, and begins when this one has ended:
 * two scripts that wait for a lock are not let in by turn on every kernel
 * (the TrimUIs' 4.9 wakes them all). */
static struct {
	long pid;            /* its script; 0 from the moment it was seen ended, as
	                      * the number is another program's one day */
	bool on, wish;
	bool job;            /* not the script alone (wifi_turn_job) */
	bool had;            /* it ended, and what came of it was not looked at yet */
} g_own;
static bool g_found;     /* job_find has looked */

static bool answering(void)
{
	char at[256];

	snprintf(at, sizeof at, "%s/wlan0", g_sock);
	return access(at, F_OK) == 0;
}

/* The script's word, and whether it is at work. The lock is given back at
 * once: a script that comes in between waits that long. */
static bool script_word(char *word, size_t cap)
{
	int fd = open(g_lock, O_RDONLY | O_CLOEXEC);
	bool held;
	ssize_t n;

	word[0] = '\0';
	if (fd < 0) return false;
	held = flock(fd, LOCK_SH | LOCK_NB) != 0 && errno == EWOULDBLOCK;
	n = read(fd, word, cap - 1);
	close(fd);
	word[n > 0 ? n : 0] = '\0';
	word[strcspn(word, "\n")] = '\0';
	return held;
}

static void begin(bool on)
{
	char *argv[] = { (char *)g_script, (char *)(on ? "start" : "stop"), NULL };

	g_own.on = g_own.wish = on;
	g_own.had = g_own.job = false;
	g_own.pid = spawn_detached(argv, NULL, NULL);
	if (g_own.pid > 0) return;
	g_own.pid = 0;
	fprintf(stderr, "wifi: could not %s the service\n", on ? "start" : "stop");
}

/* A job (wifi_turn_job) outlives the launcher that started it: after a port,
 * a restart or a crash the next one finds it here, beside the script's lock,
 * and has it as its own. Its number alone could be another program's by then,
 * so the moment it started is with it, and what is to come after it (a press
 * on the switch meanwhile) too. The file goes as its end is seen: one that is
 * still here has not been followed by what it was to be. */
static const char *job_file(void)
{
	static char at[256];

	snprintf(at, sizeof at, "%s.job", g_lock);
	return at;
}

/* When process `pid` started, in the kernel's ticks since boot; 0 with no
 * /proc to say */
static unsigned long long started(long pid)
{
	char path[64], stat[512], *p;
	unsigned long long t = 0;
	size_t n;
	FILE *f;
	int i;

	snprintf(path, sizeof path, "/proc/%ld/stat", pid);
	if (!(f = fopen(path, "r"))) return 0;
	n = fread(stat, 1, sizeof stat - 1, f);
	fclose(f);
	stat[n] = '\0';
	/* The 22nd word, counted from after the name, the second, which can hold
	 * spaces and brackets of its own */
	p = strrchr(stat, ')');
	for (i = 2; p && i < 22; i++) p = strchr(p + 1, ' ');
	return p && sscanf(p, " %llu", &t) == 1 ? t : 0;
}

static void job_write(void)
{
	FILE *f = fopen(job_file(), "we");
	bool ok = f && fprintf(f, "%ld %llu %d %d\n", g_own.pid, started(g_own.pid), g_own.on, g_own.wish) > 0;

	if (f && fclose(f) != 0) ok = false;
	if (!ok) fprintf(stderr, "wifi: %s: %s\n", job_file(), strerror(errno));
}

/* Once, before anything else is asked: one the launcher before this left at
 * work */
static void job_find(void)
{
	unsigned long long at;
	long pid;
	int on, wish, n;
	FILE *f;

	if (g_found) return;
	g_found = true;
	if (!(f = fopen(job_file(), "re"))) return;
	n = fscanf(f, "%ld %llu %d %d", &pid, &at, &on, &wish);
	fclose(f);
	if (n != 4 || !spawn_alive(pid) || started(pid) != at) {
		unlink(job_file());
		/* It ended with no launcher there to begin what was to come after it */
		if (n == 4 && !wish != !on) begin(wish != 0);
		return;
	}
	g_own.pid = pid;
	g_own.on = on != 0;
	g_own.wish = wish != 0;
	g_own.job = true;
	fprintf(stderr, "wifi: a hotspot's end from before this start still at work\n");
}

static void own_tend(void)
{
	job_find();
	if (!g_own.pid || spawn_alive(g_own.pid)) return;
	g_own.pid = 0;
	g_own.had = true;
	if (g_own.job) unlink(job_file());
	if (g_own.wish != g_own.on) begin(g_own.wish);
}

long wifi_turn_pid(void)
{
	own_tend();
	return g_own.pid;
}

bool wifi_turn_job(char *const argv[], bool on)
{
	const long pid = spawn_detached(argv, NULL, NULL);

	if (pid <= 0) return false;
	g_own.pid = pid;
	g_own.on = g_own.wish = on;
	g_own.job = true;
	g_own.had = false;
	g_found = true;
	job_write();
	return true;
}

void wifi_turn_wait(void)
{
	const struct timespec t = { 0, 20 * 1000000L };

	while (wifi_turn_pid()) nanosleep(&t, NULL);
}

const char *wifi_script(void) { return g_script; }
const char *wifi_cli(void) { return g_cli; }
const char *wifi_sock(void) { return g_sock; }

bool wifi_running(void) { return answering(); }

bool wifi_to_be_on(void)
{
	const wifi_turn_state s = wifi_turn_now(NULL);

	return s == WIFI_TURN_UP || s == WIFI_TURN_ON || (s == WIFI_TURN_FAILED && answering());
}

wifi_turn_state wifi_turn_now(str_id *why)
{
	char word[16];
	bool held, on;

	own_tend();
	/* A hotspot's end with no Wi-Fi to give back: off, as it was */
	if (g_own.pid) return g_own.wish ? WIFI_TURN_UP : g_own.job && !g_own.on ? WIFI_TURN_OFF : WIFI_TURN_DOWN;
	held = script_word(word, sizeof word);
	/* Its end written and the lock still held: a moment, and a stop's */
	if (held && (!strcmp(word, "stop") || !strcmp(word, "down") || !strcmp(word, "kept"))) return WIFI_TURN_DOWN;
	/* The hotspot's: the chip on, and Wi-Fi itself off */
	if (held && !strcmp(word, "radio")) return WIFI_TURN_OFF;
	if (held) return WIFI_TURN_UP;
	on = answering();
	/* It ended: as it said, or cut short with its first word still there. Or
	 * it said nothing, and this launcher knows what it had asked for. A start
	 * cut short can leave a supplicant that joins nothing (-W); one that
	 * failed beside a supplicant that answers took nothing away. */
	if (!strcmp(word, "start") || (!on && (!strcmp(word, "failed") || (!word[0] && g_own.had && g_own.on)))) {
		if (why) *why = S_WIFI_DID_NOT_COME_UP;
		return WIFI_TURN_FAILED;
	}
	/* "kept": the stop ended, and something of it did not */
	if (!strcmp(word, "kept") || (on && (!strcmp(word, "stop") || (!word[0] && g_own.had && !g_own.on)))) {
		if (why) *why = S_WIFI_NOT_OFF;
		return WIFI_TURN_FAILED;
	}
	/* Came to its end: what turns Wi-Fi later is not this one's failure */
	g_own.had = false;
	return on ? WIFI_TURN_ON : WIFI_TURN_OFF;
}

void wifi_turn_told(void)
{
	int fd = open(g_lock, O_RDWR | O_CLOEXEC);

	g_own.had = false;
	if (fd < 0) return;
	/* Not the word of one at work */
	if (flock(fd, LOCK_EX | LOCK_NB) == 0 && ftruncate(fd, 0) != 0)
		fprintf(stderr, "wifi: %s: %s\n", g_lock, strerror(errno));
	close(fd);
}

void wifi_turn(bool on)
{
	const wifi_turn_state now = wifi_turn_now(NULL);

	if (g_own.pid) {
		if (g_own.wish == on) return;
		g_own.wish = on;
		if (g_own.job) job_write();
		return;
	}
	/* A radio that is on keeps its network; one that another turns off is
	 * turned on after, and one it turns on turned off after: the script waits
	 * for the one before it */
	if (on ? now == WIFI_TURN_ON || now == WIFI_TURN_UP
	       : now == WIFI_TURN_DOWN || (now != WIFI_TURN_UP && !answering())) return;
	if (access(g_script, X_OK) != 0) return;         /* no radio: a computer */
	begin(on);
}

/* ---- the look -------------------------------------------------------- */

typedef enum { REST, STATUS, SIGNAL, GIVEN_UP } step;

static spawn_read g_ask;
static step       g_step;
static bool       g_over;          /* the one that ran has ended, with g_rc */
static int        g_rc;
static unsigned   g_began, g_over_at;    /* the one that runs, and when its end was seen */
static unsigned   g_next;
static bool       g_due = true;    /* asked at the next look, before g_next */
static bool       g_again;         /* the one that runs is behind what is known: ask anew */
static bool       g_away = true;   /* no supplicant at the last look */
static wifi_held  g_last, g_new;
static unsigned   g_last_at, g_new_at;   /* when the question to each was asked */
static unsigned   g_later;

/* Time asleep counts: an answer from before it is old */
unsigned wifi_now_ms(void)
{
	struct timespec t;

#ifdef CLOCK_BOOTTIME
	clock_gettime(CLOCK_BOOTTIME, &t);
#else
	clock_gettime(CLOCK_MONOTONIC, &t);
#endif
	return (unsigned)t.tv_sec * 1000u + (unsigned)(t.tv_nsec / 1000000) + g_later;
}

void wifi_now_later(unsigned ms) { g_later += ms; }

void wifi_now_paths(const char *script, const char *lock, const char *sock, const char *wpa_cli)
{
	if (script)  g_script = script;
	if (lock)    g_lock = lock;
	if (sock)    g_sock = sock;
	if (wpa_cli) g_cli = wpa_cli;
	memset(&g_own, 0, sizeof g_own);
	g_found = false;
	memset(&g_last, 0, sizeof g_last);
	g_due = g_away = true;
	if (g_step != REST) { spawn_read_stop(&g_ask); g_step = GIVEN_UP; }
}

static bool ask(step s, const char *what)
{
	char *argv[] = { (char *)g_cli, (char *)"-p", (char *)g_sock, (char *)"-i", (char *)"wlan0",
	                 (char *)what, NULL };

	g_over = false;
	g_began = wifi_now_ms();
	if (!spawn_read_begin(&g_ask, argv, ASK_S)) { g_step = REST; return false; }
	g_step = s;
	return true;
}

static void held(unsigned at)
{
	static unsigned count;

	if (!++count) count = 1;
	g_last.count = count;
	g_last_at = at;
}

static void done(void)
{
	g_last = g_new;
	held(g_new_at);
	g_step = REST;
	g_next = wifi_now_ms() + EVERY_MS;
}

void wifi_look_tend(void)
{
	own_tend();
	wifi_scan_tend();
	if (g_step == REST || g_over || !spawn_read_ended(&g_ask, &g_rc)) return;
	g_over = true;
	g_over_at = wifi_now_ms();
}

const wifi_held *wifi_look(void)
{
	unsigned now;

	wifi_look_tend();
	now = wifi_now_ms();       /* after it: an end it has just seen is not ahead of now */
	if (!answering()) {
		/* No supplicant, nobody to ask: one stat, and no answer from before */
		if (g_last.state != WIFI_OFF || !g_last.count) {
			memset(&g_last, 0, sizeof g_last);
			held(now);
		}
		g_last_at = now;
		g_away = true;
		if (g_step == STATUS || g_step == SIGNAL) { spawn_read_stop(&g_ask); g_step = GIVEN_UP; }
		return &g_last;
	}
	if (g_away) {
		/* It has come up since */
		g_away = false;
		g_due = true;
		if (g_last.state == WIFI_OFF) g_last.state = WIFI_CONNECTING;
	}
	if (g_step != REST) {
		if (!g_over) return &g_last;
		/* Nobody looked for a while: what it said is of then */
		if (g_step == GIVEN_UP || g_again || now - g_over_at > EVERY_MS ||
		    now - g_began > ASK_S * 1000u + EVERY_MS) {
			g_step = REST;
			g_due = true;
		}
	}
	switch (g_step) {
	case REST:
	case GIVEN_UP:
		if (!g_due && (int)(now - g_next) < 0) break;
		g_due = g_again = false;
		memset(&g_new, 0, sizeof g_new);
		g_new_at = now;
		if (!ask(STATUS, "status")) done();
		break;
	case STATUS:
		if (g_rc == 0) g_new.state = wifi_status_read(g_ask.out, g_new.ssid, sizeof g_new.ssid, g_new.ip, sizeof g_new.ip);
		if (g_new.state != WIFI_CONNECTED || !ask(SIGNAL, "signal_poll")) done();
		break;
	case SIGNAL:
		if (g_rc == 0) snprintf(g_new.signal, sizeof g_new.signal, "%.*s", (int)sizeof g_new.signal - 1, g_ask.out);
		done();
		break;
	}
	return &g_last;
}

const wifi_held *wifi_look_since(unsigned asked)
{
	if (!g_last.count || (int)(g_last_at - asked) < 0) {
		if (g_step == REST) g_due = true;
		else if ((int)(g_new_at - asked) < 0) g_again = true;
	}
	wifi_look();
	return g_last.count && (int)(g_last_at - asked) >= 0 ? &g_last : NULL;
}

bool wifi_coming(unsigned asked, bool other, int (*rejoining)(void), bool *known)
{
	const wifi_held *w = wifi_look_since(asked);
	int back;

	*known = w != NULL;
	if (!w || w->state == WIFI_CONNECTED) return false;
	if (w->state == WIFI_CONNECTING) return true;
	if (other) return false;
	/* No supplicant yet, and on its way */
	if (w->state == WIFI_OFF && wifi_turn_now(NULL) == WIFI_TURN_UP) return true;
	/* wifi_rejoining hears how it is as it asks (wifi_heard): back since the
	 * look, with no address yet, is a join on its way */
	back = rejoining();
	if (w->state == WIFI_CONNECTING) return true;
	*known = back >= 0;
	return back > 0;
}

bool wifi_join_waits(unsigned *since, bool joining, unsigned now_ms)
{
	if (!joining) {
		*since = 0;
		return false;
	}
	if (!*since) {
		*since = now_ms ? now_ms : 1;
		return true;
	}
	return now_ms - *since < WIFI_JOIN_WAIT_MS;
}

void wifi_heard(unsigned asked, wifi_state state, const char *ssid, const char *ip)
{
	/* The signal stays with its network */
	if (state != WIFI_CONNECTED || strcmp(g_last.ssid, ssid ? ssid : "")) g_last.signal[0] = '\0';
	g_last.state = state;
	snprintf(g_last.ssid, sizeof g_last.ssid, "%s", ssid ? ssid : "");
	snprintf(g_last.ip, sizeof g_last.ip, "%s", ip ? ip : "");
	held(asked);
	/* A supplicant that is there by the next look has come up since */
	g_away = state == WIFI_OFF;
	/* The looks go on as they were, for the signal; the one on its way was
	 * asked before this */
	if (g_step == STATUS || g_step == SIGNAL) g_again = true;
}

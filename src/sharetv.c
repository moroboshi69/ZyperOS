/* SPDX-License-Identifier: GPL-3.0-only */
/* See sharetv.h. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sharetv.h"

#define LOOK_MS   250
#define GRACE_MS  1500
#define STEP_MS   50
#define READY_MS  1500

static const screenshare_ops *g_ops;
static const char *g_bin, *g_capture, *g_if;
static int g_tie = -1;             /* the pipe's end this launcher holds for the share that is on (screenshare.h) */
static struct {
	tv_state state;
	tv_why   why;
	long     pid;
	char     name[64], addr[48];
	char     own[48];                 /* the handheld's address when it started */
	bool     slow, sound;
	bool     reads;                   /* zycast came to where it reads the capture */
	unsigned looked;
	bool     looked_once;
} G;

void sharetv_use(const screenshare_ops *ops, const char *bin, const char *capture, const char *ifname)
{
	g_ops = ops;
	g_bin = bin;
	g_capture = capture;
	g_if = ifname;
	g_tie = -1;
	memset(&G, 0, sizeof G);
}

/* "name value" on a line of its own in text: the value into out; false for none */
static bool line_of(const char *text, const char *name, char *out, unsigned n)
{
	const size_t k = strlen(name);

	for (const char *p = text; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : NULL) {
		if (!strncmp(p, name, k) && p[k] == ' ') {
			size_t len = strcspn(p + k + 1, "\n");

			if (len >= n) return false;
			memcpy(out, p + k + 1, len);
			out[len] = 0;
			return true;
		}
	}
	return false;
}

static bool g_state_reads;          /* the last state read said "capture 1" */

/* zycast's file: its pid, whether the TV watches, the end's word, slow, and
 * whether sound goes out */
static bool state_read(long *pid, char *state, unsigned sn, char *why, unsigned wn, bool *slow, bool *sound)
{
	char text[256], v[32];

	if (!g_ops->read(SHARETV_STATE, text, sizeof text) || !line_of(text, "pid", v, sizeof v)) return false;
	*pid = atol(v);
	if (*pid <= 1 || !line_of(text, "state", state, sn) || !line_of(text, "why", why, wn)) return false;
	*slow = line_of(text, "slow", v, sizeof v) && !strcmp(v, "1");
	*sound = line_of(text, "sound", v, sizeof v) && !strcmp(v, "1");
	g_state_reads = line_of(text, "capture", v, sizeof v) && !strcmp(v, "1");
	return true;
}

static void end_process(long pid)
{
	if (pid <= 1 || !g_ops->alive(pid)) return;
	g_ops->signal(pid, SIGTERM);
	for (unsigned waited = 0; waited < GRACE_MS && g_ops->alive(pid); waited += STEP_MS) g_ops->sleep(STEP_MS);
	if (g_ops->alive(pid)) g_ops->signal(pid, SIGKILL);
}

/* The same with no wait, for the launcher's every pass, which runs before a
 * frame is drawn, and for a stop that may not wait: the program is told to end now, and one that still
 * lives a grace later is ended for good at a later look (dying_look). */
static struct { long pid; unsigned at; bool set; } g_dying[2];
static unsigned g_now;

static void end_soon(long pid)
{
	if (pid <= 1 || !g_ops->alive(pid)) return;
	for (int i = 0; i < 2; i++)
		if (g_dying[i].set && g_dying[i].pid == pid) return;     /* told already: its grace runs */
	g_ops->signal(pid, SIGTERM);
	for (int i = 0; i < 2; i++) {
		if (g_dying[i].set) continue;
		g_dying[i].pid = pid;
		g_dying[i].at = g_now;
		g_dying[i].set = true;
		return;
	}
}

static void dying_look(unsigned now_ms)
{
	g_now = now_ms;
	for (int i = 0; i < 2; i++) {
		if (!g_dying[i].set) continue;
		if (!g_ops->alive(g_dying[i].pid)) g_dying[i].set = false;
		else if (now_ms - g_dying[i].at >= GRACE_MS) {
			g_ops->signal(g_dying[i].pid, SIGKILL);
			g_dying[i].set = false;
		}
	}
}

/* Before this launcher leaves (a stop, a port that starts, the power going
 * off): a program that was told to end and still lives is waited for to the
 * end of its grace, and then ended for good. Nobody else would: with its
 * files gone, the next launcher does not know that it ever ran. */
static void dying_finish(void)
{
	for (int i = 0; i < 2; i++) {
		if (!g_dying[i].set) continue;
		for (unsigned waited = 0; waited < GRACE_MS && g_ops->alive(g_dying[i].pid); waited += STEP_MS) g_ops->sleep(STEP_MS);
		if (g_ops->alive(g_dying[i].pid)) g_ops->signal(g_dying[i].pid, SIGKILL);
		g_dying[i].set = false;
	}
}

static void forget(tv_state to, tv_why why)
{
	if (g_tie >= 0) g_ops->close(g_tie);
	g_tie = -1;
	g_ops->remove(SHARETV_STATE);
	G.pid = 0;
	G.slow = G.sound = G.reads = false;
	G.state = to;
	G.why = why;
	if (to == TV_OFF) G.name[0] = G.addr[0] = G.own[0] = 0;
}

static tv_why why_of(const char *word)
{
	if (!strcmp(word, "cannot") || !strcmp(word, "refused") || !strcmp(word, "sound-only") || !strcmp(word, "offer")) return TV_WHY_CANNOT;
	if (!strcmp(word, "taken")) return TV_WHY_TAKEN;
	if (!strcmp(word, "stopped") || !strcmp(word, "screen-off") || !strcmp(word, "launcher")) return TV_WHY_NONE;
	if (!strcmp(word, "no-source")) return TV_WHY_NO_PICTURE;
	return TV_WHY_GONE;             /* no-tv, closed, silent, no-answer, say, and a zycast that is gone with no word */
}

/* A plain name for a screen: no line's end in it */
static void name_into(char *out, unsigned n, const char *name)
{
	unsigned k = 0;

	for (; *name && k + 1 < n; name++)
		if ((unsigned char)*name >= 0x20) out[k++] = *name;
	out[k] = 0;
}

bool sharetv_start(const char *name, const char *addr, int port, bool heavy)
{
	char p[8], fd[12], state[16], why[16], own[48];
	char *argv[24];
	int n = 0, tie[2];
	long pid, said;
	bool slow, sound;

	if (!g_ops || !g_bin || port < 1 || port > 65535 || !addr[0] || strlen(addr) >= sizeof G.addr) return false;
	/* The handheld's own address now: the share is this network's, and ends when the address is another */
	if (!g_ops->net_addr(own, sizeof own) || !own[0]) return false;
	sharetv_stop();
	memset(&G, 0, sizeof G);
	snprintf(G.own, sizeof G.own, "%s", own);
	name_into(G.name, sizeof G.name, name);
	snprintf(G.addr, sizeof G.addr, "%s", addr);
	snprintf(p, sizeof p, "%d", port);
	if (!g_ops->pipe(tie)) { forget(TV_OFF, TV_WHY_NONE); return false; }
	g_tie = tie[1];
	snprintf(fd, sizeof fd, "%d", tie[0]);
	g_ops->remove(SHARETV_STATE);
	/* A sender with no capture has nothing to show: no share */
	if (!g_ops->capture()) { g_ops->close(tie[0]); forget(TV_OFF, TV_WHY_NONE); return false; }
	argv[n++] = (char *)g_bin;
	argv[n++] = "--tv";    argv[n++] = G.addr;
	argv[n++] = "--port";  argv[n++] = p;
	if (g_if && g_if[0]) { argv[n++] = "--if"; argv[n++] = (char *)g_if; }
	argv[n++] = "--cap";   argv[n++] = (char *)g_capture;
	argv[n++] = "--state"; argv[n++] = SHARETV_STATE;
	argv[n++] = "--launcher-fd"; argv[n++] = fd;
	argv[n++] = "--fps";   argv[n++] = heavy ? "20" : "30";
	if (heavy) argv[n++] = "--half";
	argv[n] = NULL;
	pid = g_ops->spawn(argv, tie[0]);
	g_ops->close(tie[0]);
	if (pid <= 1) { forget(TV_OFF, TV_WHY_NONE); return false; }
	/* Up once its state is in its file */
	for (unsigned waited = 0; waited < READY_MS; waited += STEP_MS) {
		if (state_read(&said, state, sizeof state, why, sizeof why, &slow, &sound) && said == pid) {
			G.pid = pid;
			G.state = TV_ASKING;
			return true;
		}
		if (!g_ops->alive(pid)) break;
		g_ops->sleep(STEP_MS);
	}
	g_ops->signal(pid, SIGKILL);
	forget(TV_OFF, TV_WHY_NONE);
	return false;
}

static void stop(bool wait)
{
	char state[16], why[16];
	long pid;
	bool slow, sound;

	if (!g_ops) return;
	/* One that is not this launcher's, and that no look has ended yet, is stopped too */
	if (!G.pid && state_read(&pid, state, sizeof state, why, sizeof why, &slow, &sound) && g_ops->alive(pid)) G.pid = pid;
	if (wait) dying_finish();
	if (wait) end_process(G.pid);
	else end_soon(G.pid);
	forget(TV_OFF, TV_WHY_NONE);
}

void sharetv_stop(void) { stop(true); }
void sharetv_settle(void) { dying_finish(); }
void sharetv_stop_now(void) { stop(false); }

void sharetv_tick(unsigned now_ms)
{
	char state[16], why[16], addr[48];
	long pid;
	bool slow = false, sound = false, has;

	if (!g_ops || (G.looked_once && now_ms - G.looked < LOOK_MS)) return;
	dying_look(now_ms);
	G.looked = now_ms;
	G.looked_once = true;
	has = state_read(&pid, state, sizeof state, why, sizeof why, &slow, &sound);
	if (!G.pid) {
		/* Not this launcher's: a launcher that starts never takes a share
		 * back. Its zycast ended with the launcher that started it (the
		 * pipe) and left its last word, or somehow lives and is ended here;
		 * the file goes either way. A failure on its page is shown first. */
		if (has && G.state != TV_FAILED) {
			end_soon(pid);
			forget(TV_OFF, TV_WHY_NONE);
		}
		return;
	}
	/* The handheld left the network it was started on, or has another
	 * address now (another network, or the same one anew): nothing of it
	 * goes on to where it was not started for */
	if (!g_ops->net_addr(addr, sizeof addr) || !addr[0] || strcmp(addr, G.own)) {
		end_soon(G.pid);
		forget(TV_FAILED, TV_WHY_GONE);
		g_ops->notice(SCREENSHARE_TV_STOPPED, TV_WHY_GONE);
		return;
	}
	if (has && pid == G.pid && !strcmp(state, "ended")) {
		const tv_why w = why_of(why);

		forget(w == TV_WHY_NONE || w == TV_WHY_NO_PICTURE ? TV_OFF : TV_FAILED, w);
		g_ops->notice(SCREENSHARE_TV_STOPPED, w);
		return;
	}
	if (!g_ops->alive(G.pid)) {
		forget(TV_FAILED, TV_WHY_GONE);
		g_ops->notice(SCREENSHARE_TV_STOPPED, TV_WHY_GONE);
		return;
	}
	if (has && pid == G.pid) {
		/* The TV answered, which can take longer than the capture waits for
		 * its first reader (screenshare.h, capture): asked for again, once */
		if (g_state_reads && !G.reads) {
			G.reads = true;
			g_ops->capture();
		}
		if (slow && !G.slow && G.state == TV_ON) g_ops->notice(SCREENSHARE_TV_SLOW, 0);
		G.slow = slow;
		G.sound = sound;
		if (G.state == TV_ASKING && !strcmp(state, "watching")) {
			G.state = TV_ON;
			g_ops->notice(SCREENSHARE_TV_ON, 0);
		}
	}
}

tv_state sharetv_state(void) { return G.state; }
tv_why sharetv_why(void) { return G.why; }
const char *sharetv_name(void) { return G.state == TV_OFF ? "" : G.name; }
bool sharetv_slow(void) { return G.state == TV_ON && G.slow; }
bool sharetv_sound(void) { return G.state == TV_ON && G.sound; }

void sharetv_seen(void)
{
	if (G.state == TV_FAILED) forget(TV_OFF, TV_WHY_NONE);
}

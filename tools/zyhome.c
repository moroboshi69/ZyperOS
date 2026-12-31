/* zyhome: MENU+START, held a second, ends whatever runs and brings back the
 * home. The way out of a dead end: a game that will not open its menu, a
 * port that ignores MENU, a screen that stopped answering.
 *
 * Run by launch.sh for the whole time ZyperOS is up, beside everything and
 * owned by nothing, so it still works when the launcher, Diatom or a port is
 * the thing that is stuck. It only reads the pad (no grab), so every press
 * still reaches whoever had it.
 *
 * What it does, in order:
 *   1. leaves CTL_HOME_FLAG, so the launcher that starts next starts on the
 *      home and continues no game (src/main.c);
 *   2. a port running (its record, src/ctl.h): USR2 to launch.sh, the
 *      in-game menu's own Quit; if the port is still there after
 *      PORT_GRACE_MS, its process group is killed. An app from the Apps
 *      shelf is run the same way, and what is still there then is what is
 *      in its box: each of its process groups is killed, found by the box
 *      itself (a root with the pack at /app) and never by a command line,
 *      which for an app names portkeys. No process is started for it, so
 *      it works when an app has filled the table of processes;
 *   3. otherwise the launcher: TERM, which ends a game the way POWER's save
 *      does (the resident is told to stop, the state is written); if it is
 *      still up after LAUNCHER_GRACE_MS, KILL to it and to Diatom.
 * launch.sh then starts Diatom and the launcher again, as after any exit.
 *
 * MENU and START are the codes the device's input table maps to them
 * (src/device/<id>_input.h, which mk/cross.mk names for the build: the
 * image's, <ID>_IMAGE_INPUT, every code the pads of the handhelds its image
 * carries send), so a handheld that runs it needs no line here; and MENU is
 * also the player's MENU Button (R3, L3, SELECT held: src/menubutton.h),
 * which the launcher leaves beside its socket (src/ctl.h's CTL_MENU_NAME),
 * read again at each press, as the player may change it while this runs.
 * HOME, where a handheld has a key of its own for it (the Brick Pro's),
 * does the same at its press (tools/zychord.h).
 *
 * And START+SELECT held ten seconds, for a handheld whose MENU key is not
 * there or does nothing: SELECT held is the MENU Button from then on
 * (tools/zychord.h's zyrescue, menu_select below). */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include "../src/ctl.h"
#include "../src/device/evown.h"
#include "zychord.h"
/* The device's table: ZYHOME_INPUT_H its header, ZYHOME_INPUT its value */
#include ZYHOME_INPUT_H

static const dev_input g_input = ZYHOME_INPUT;

#define MAX_PADS          8
/* While a hold is counted, the pads' own state is looked at this often, for
 * a let-go no event told of (lost_ups) */
#define HOLD_LOOK_MS      250
#define PORT_GRACE_MS     8000
#define LAUNCHER_GRACE_MS 6000
#define NLONGS(n)         (((n) + 8 * sizeof(long) - 1) / (8 * sizeof(long)))
#define HAS(b, c)         (((b)[(c) / (8 * sizeof(long))] >> ((c) % (8 * sizeof(long)))) & 1)

static long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static void nap(unsigned ms)
{
	struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };

	nanosleep(&ts, NULL);
}

/* The pids whose /proc comm is `name`, at most `n` */
static int pids_named(const char *name, int *out, int n)
{
	DIR *d = opendir("/proc");
	struct dirent *e;
	int k = 0;

	if (!d) return 0;
	while (k < n && (e = readdir(d))) {
		char p[64], comm[64] = "";
		FILE *f;

		if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
		snprintf(p, sizeof p, "/proc/%s/comm", e->d_name);
		if (!(f = fopen(p, "r"))) continue;
		if (fgets(comm, sizeof comm, f)) comm[strcspn(comm, "\n")] = 0;
		fclose(f);
		if (!strcmp(comm, name)) out[k++] = atoi(e->d_name);
	}
	closedir(d);
	return k;
}

static int signal_named(const char *name, int sig)
{
	int pids[8], n = pids_named(name, pids, 8);

	for (int i = 0; i < n; i++) kill(pids[i], sig);
	return n;
}

/* The pid whose command line has `arg` as one of its words, or -1 */
static int pid_with_arg(const char *arg)
{
	DIR *d = opendir("/proc");
	struct dirent *e;
	int found = -1;

	if (!d) return -1;
	while (found < 0 && (e = readdir(d))) {
		char p[64], cmd[CTL_PATH * 2];
		FILE *f;
		size_t n;

		if (e->d_name[0] < '1' || e->d_name[0] > '9' || atoi(e->d_name) == (int)getpid())
			continue;
		snprintf(p, sizeof p, "/proc/%s/cmdline", e->d_name);
		if (!(f = fopen(p, "r"))) continue;
		n = fread(cmd, 1, sizeof cmd - 1, f);
		fclose(f);
		cmd[n] = '\0';
		for (size_t i = 0; i < n; i += strlen(cmd + i) + 1)
			if (!strcmp(cmd + i, arg)) { found = atoi(e->d_name); break; }
	}
	closedir(d);
	return found;
}

/* The processes in an app's box, up to `cap` of them: each has the pack at
 * /app in a root of its own (launch.sh's app_procs asks the same). Read
 * from /proc here, with no process started. */
static int boxed(int *pids, int cap)
{
	DIR *d = opendir("/proc");
	struct dirent *e;
	int n = 0;

	if (!d) return 0;
	while (n < cap && (e = readdir(d))) {
		char p[64];

		if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
		snprintf(p, sizeof p, "/proc/%s/root/app/zyper.manifest", e->d_name);
		if (access(p, F_OK) == 0) pids[n++] = atoi(e->d_name);
	}
	closedir(d);
	return n;
}

/* An app that did not end: KILL to each process group in its box, the
 * whole group at once, which a process that keeps making processes does
 * not outrun, then to what is left by itself; never to this program's own
 * group or the group of `keep` (launch.sh). True where a box was there. */
static bool box_kill(int keep)
{
	int box[64], n, i, round, was = 0;
	const pid_t mine = getpgid(0), kept = keep > 0 ? getpgid(keep) : -1;

	for (round = 0; round < 20 && (n = boxed(box, 64)) > 0; round++) {
		if (!was) fprintf(stderr, "zyhome: the app did not end, killing what is in its box\n");
		was = 1;
		for (i = 0; i < n; i++) {
			const pid_t g = getpgid(box[i]);

			if (g > 1 && g != mine && g != kept) kill(-g, SIGKILL);
			kill(box[i], SIGKILL);
		}
		nap(100);
	}
	if (was && boxed(box, 64) > 0) fprintf(stderr, "zyhome: processes are still in the app's box\n");
	return was != 0;
}

static void go_home(void)
{
	int pid, script;
	long since, until;
	char path[CTL_PATH];
	FILE *f = fopen(CTL_HOME_FLAG, "w");

	if (f) fclose(f);
	fprintf(stderr, "zyhome: back to the home\n");

	if (ctl_port_read(ctl_dir(), &pid, &since, path, sizeof path) && kill(pid, 0) == 0) {
		int one[1];

		script = pid_with_arg(path);
		fprintf(stderr, "zyhome: ending the port %s\n", path);
		/* An app's path is an argument of portkeys, not of the app: the app
		 * is what is in the box, whether portkeys still runs or not */
		if (script > 0 || boxed(one, 1) > 0) kill(pid, SIGUSR2);
		until = now_ms() + PORT_GRACE_MS;
		while (now_ms() < until && (pid_with_arg(path) > 0 || boxed(one, 1) > 0)) nap(200);
		/* With the box emptied launch.sh ends portkeys and brings the
		 * launcher back as after any app. No box: a port, as before */
		if (box_kill(pid)) return;
		if ((script = pid_with_arg(path)) > 0) {
			fprintf(stderr, "zyhome: the port did not end, killing its group\n");
			kill(-script, SIGKILL);
			kill(script, SIGKILL);
		}
		return;
	}

	if (!signal_named("zyperos.elf", SIGTERM)) {
		/* No launcher and no port: launch.sh is between the two, and starts
		 * the launcher on its own, which reads the mark */
		return;
	}
	until = now_ms() + LAUNCHER_GRACE_MS;
	while (now_ms() < until) {
		int p[1];

		if (!pids_named("zyperos.elf", p, 1)) return;
		nap(100);
	}
	fprintf(stderr, "zyhome: the launcher did not end, killing it and Diatom\n");
	signal_named("zyperos.elf", SIGKILL);
	signal_named("diatom", SIGKILL);
}

/* The MENU Button the launcher left (ctl_menu_read): its stand-in, IN_NONE
 * for MENU's own key alone or for none left */
static in_button menu_as(void)
{
	char w[16];

	if (!ctl_menu_read(ctl_dir(), w, sizeof w)) return IN_NONE;
	if (!strcmp(w, "r3")) return IN_R3;
	if (!strcmp(w, "l3")) return IN_L3;
	if (!strcmp(w, "select")) return IN_SELECT;
	return IN_NONE;
}

/* The way out of a dead end has to work in one: a program that takes
 * every processor (an app that makes processes without end, a port in a
 * loop) must not keep this one from reading the pad. So it takes the first
 * real-time class at its lowest priority, which runs before every ordinary
 * process whenever it has something to do; an app in its box cannot take
 * that place (tools/portkeys.c, above_the_app, says why). It is safe here
 * for the same reason as there: this process waits in poll for a key and
 * works for a moment at a press, and what it does then (a signal to
 * launch.sh, a kill of the group after PORT_GRACE_MS) starts no process. */
#ifndef SCHED_RESET_ON_FORK
#define SCHED_RESET_ON_FORK 0x40000000  /* linux/sched.h, Linux 2.6.32 */
#endif
static void above_every_program(void)
{
	struct sched_param first = { .sched_priority = 1 };

	if (sched_setscheduler(0, SCHED_FIFO | SCHED_RESET_ON_FORK, &first) != 0)
		fprintf(stderr, "zyhome: no real-time place (%s); MENU+START waits as any process\n", strerror(errno));
}

/* SELECT held is the MENU Button from here on: said to the launcher, which
 * keeps it, says so on screen and tells the game (CTL_MENU_SELECT). With no
 * launcher to hear it (a port runs, or it is stuck) it is left for the next
 * one, CTL_MENU_FLAG, and MENU+START has it at once. While portkeys holds
 * the joypad over a port, the hold is portkeys's (pad_rescue there). */
static void menu_select(void)
{
	struct sockaddr_un sa = { .sun_family = AF_UNIX };
	const struct timeval tv = { 2, 0 };
	char ans[64] = "";
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);

	snprintf(sa.sun_path, sizeof sa.sun_path, "%s/%s", ctl_dir(), CTL_SOCK_NAME);
	if (fd >= 0) {
		setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
		if (connect(fd, (struct sockaddr *)&sa, sizeof sa) == 0 && write(fd, "menu-select\n", 12) == 12 &&
		    read(fd, ans, sizeof ans - 1) < 0)
			ans[0] = '\0';
		close(fd);
	}
	if (!strncmp(ans, "ok", 2)) {
		fprintf(stderr, "zyhome: START+SELECT held: SELECT held is MENU\n");
		return;
	}
	if (ctl_menu_select(ctl_dir(), CTL_MENU_FLAG))
		fprintf(stderr, "zyhome: START+SELECT held: SELECT held is MENU, for the next launcher\n");
}

static char g_pads[MAX_PADS][300];         /* the pads' nodes */
static int g_n;
static zychord g_chord;
static zyrescue g_rescue;
static in_button g_as;                     /* the MENU Button, as at the last press */

/* A key of a pad's went down or up, to the chord and to START+SELECT's hold */
static void pad_key(int code, bool down)
{
	zyrescue_key(&g_rescue, dev_button_of_code(&g_input, code), down, now_ms());
	switch (zychord_btn_of_as(&g_input, code, g_as)) {
	case ZC_MENU:   zychord_key(&g_chord, true, down, now_ms()); break;
	case ZC_START:  zychord_key(&g_chord, false, down, now_ms()); break;
	case ZC_SELECT: zychord_select(&g_chord, down, now_ms()); break;
	case ZC_OTHER:  if (down) zychord_other(&g_chord); break;
	case ZC_HOME:   zychord_home(&g_chord, down); break;
	case ZC_NONE:   break;
	}
}

/* The keys down on the pads now, as the kernel has them whoever holds the
 * pad; false when one cannot be read, and none on one that is gone. Each on a file of its own: EVIOCGKEY
 * takes the asking file's queued keys away with its answer. */
static bool pads_down(unsigned long *down)
{
	for (int i = 0; i < g_n; i++) {
		unsigned long keys[NLONGS(KEY_MAX + 1)] = { 0 };
		const int fd = open(g_pads[i], O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		const bool ok = fd >= 0 && ioctl(fd, EVIOCGKEY(sizeof keys), keys) >= 0;

		const bool gone = !ok && (errno == ENOENT || errno == ENODEV);

		if (fd >= 0) close(fd);
		if (gone) continue;
		if (!ok) return false;
		for (size_t k = 0; k < NLONGS(KEY_MAX + 1); k++) down[k] |= keys[k];
	}
	return true;
}

/* A program that takes the pad for itself (EVIOCGRAB: portkeys over a port,
 * as the lock over it opens) has its events alone, so a button held here as
 * it did is never let go of, and a hold would go on being counted that the
 * player ended. Each button held here and up on the pads is let go of. */
static void lost_ups(void)
{
	unsigned long down[NLONGS(KEY_MAX + 1)] = { 0 };

	if (!pads_down(down)) return;
	for (int i = 0; i < g_input.n_keys; i++) {
		const in_button b = dev_button_of_code(&g_input, g_input.keys[i].code);
		bool held = false;

		if (b == IN_NONE || !(g_rescue.held >> b & 1)) continue;
		for (int k = 0; k < g_input.n_keys && !held; k++)
			held = dev_button_of_code(&g_input, g_input.keys[k].code) == b &&
			       g_input.keys[k].code <= KEY_MAX && HAS(down, g_input.keys[k].code);
		if (!held) pad_key(g_input.keys[i].code, false);
	}
}

/* How long until the chord or START+SELECT's hold can be due, -1 for none */
static int hold_wait(void)
{
	const int chord = zychord_wait(&g_chord, now_ms()), rescue = zyrescue_wait(&g_rescue, now_ms());

	return chord < 0 || (rescue >= 0 && rescue < chord) ? rescue : chord;
}

/* Whether what is held is to be looked at: a hold is counted, or both of a
 * chord's buttons are held as far as known, where a let-go not told of may
 * be what keeps the hold from being counted */
static bool looks_due(void)
{
	const unsigned long long two = 1ull << IN_SELECT | 1ull << IN_START;

	return hold_wait() >= 0 || (g_rescue.held & two) == two || (g_chord.menu && g_chord.start);
}

int main(void)
{
	struct pollfd fds[MAX_PADS];
	int n = 0;
	DIR *d = opendir("/dev/input");
	struct dirent *e;
	int i;

	signal(SIGPIPE, SIG_IGN);
	above_every_program();
	while (d && (e = readdir(d)) && n < MAX_PADS) {
		char path[300];
		unsigned long keys[NLONGS(KEY_MAX)] = { 0 };
		bool ours = false;
		int fd;

		if (strncmp(e->d_name, "event", 5)) continue;
		snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
		if ((fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) continue;
		/* The handheld's own: its table's codes say nothing of a pad
		 * plugged in (src/device/evown.h) */
		if (!evown_fd(fd)) {
			close(fd);
			continue;
		}
		ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
		/* A node that sends the table's MENU, START or HOME */
		for (i = 0; i < g_input.n_keys && !ours; i++)
			ours = zychord_btn_of(&g_input, g_input.keys[i].code) != ZC_NONE &&
			       g_input.keys[i].code <= KEY_MAX && HAS(keys, g_input.keys[i].code);
		if (ours) {
			memcpy(g_pads[n], path, sizeof path);
			fds[n].fd = fd;
			fds[n++].events = POLLIN;
		} else {
			close(fd);
		}
	}
	if (d) closedir(d);
	if (!n) {
		fprintf(stderr, "zyhome: no pad with MENU, START or HOME\n");
		return 1;
	}

	g_n = n;
	zychord_init(&g_chord);
	zyrescue_init(&g_rescue);
	g_as = menu_as();

	for (;;) {
		struct input_event ev[32];
		int wait = hold_wait();

		if (wait > HOLD_LOOK_MS) wait = HOLD_LOOK_MS;
		if (poll(fds, n, wait) < 0 && errno != EINTR) return 1;
		for (i = 0; i < n; i++) {
			ssize_t got;

			if (!(fds[i].revents & POLLIN)) continue;
			while ((got = read(fds[i].fd, ev, sizeof ev)) > 0)
				for (size_t k = 0; k < (size_t)got / sizeof ev[0]; k++) {
					if (ev[k].type != EV_KEY || ev[k].value == 2) continue;
					/* A press: the MENU Button as it is now; a change
					 * drops a SELECT hold under way */
					if (ev[k].value == 1) {
						const in_button now_as = menu_as();

						if (now_as != g_as) {
							g_as = now_as;
							g_chord.sel_wait = g_chord.sel_chorded = false;
							if (g_chord.sel_menu) zychord_select(&g_chord, false, now_ms());
						}
					}
					pad_key(ev[k].code, ev[k].value != 0);
				}
		}
		if (looks_due()) lost_ups();
		if (zychord_due(&g_chord, now_ms())) go_home();
		/* SELECT held already MENU too: the launcher says so, or a player
		 * who holds the two learns nothing */
		if (zyrescue_due(&g_rescue, now_ms())) menu_select();
	}
}

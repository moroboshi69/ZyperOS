/* SPDX-License-Identifier: GPL-3.0-only */
/* See hotend.h. */
#include "hotend.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <arpa/inet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#endif

#include "spawn.h"
#include "spawnread.h"   /* spawn_alive */
#include "wifinow.h"

#define NAP_MS     20
#define UDHCPD_MS  1000
#define HOSTAPD_MS 2000        /* it puts the interface back in station mode on its way out */
#define SAID_MAX   (16 * 1024) /* 80 kernel lines and the firmware's, with room */

static const char *g_program = "/proc/self/exe";

void hotend_program(const char *program) { g_program = program; }

static void nap(void)
{
	struct timespec t = { 0, NAP_MS * 1000000L };

	nanosleep(&t, NULL);
}

void hotend_addr(const char *iface, const char *addr, bool up)
{
#ifdef __linux__
	struct ifreq ifr;
	struct sockaddr_in *sin = (struct sockaddr_in *)&ifr.ifr_addr;
	int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);

	if (fd < 0) return;
	memset(&ifr, 0, sizeof ifr);
	snprintf(ifr.ifr_name, IFNAMSIZ, "%s", iface);
	sin->sin_family = AF_INET;
	inet_pton(AF_INET, addr, &sin->sin_addr);
	if (ioctl(fd, SIOCSIFADDR, &ifr) < 0 && up)
		fprintf(stderr, "hotspot: address %s: %s\n", addr, strerror(errno));
	if (up) {
		inet_pton(AF_INET, "255.255.255.0", &sin->sin_addr);
		ioctl(fd, SIOCSIFNETMASK, &ifr);
	}
	if (ioctl(fd, SIOCGIFFLAGS, &ifr) == 0) {
		if (up) ifr.ifr_flags |= IFF_UP;
		else    ifr.ifr_flags &= ~IFF_UP;
		ioctl(fd, SIOCSIFFLAGS, &ifr);
	}
	close(fd);
#else
	(void)iface; (void)addr; (void)up;
#endif
}

/* This process's name, as its children have it before they are a program */
static void program_name(char *out, size_t cap)
{
	FILE *f = fopen("/proc/self/comm", "r");

	out[0] = '\0';
	if (!f) return;
	if (!fgets(out, (int)cap, f)) out[0] = '\0';
	fclose(f);
	out[strcspn(out, "\n")] = '\0';
}

/* Whether `pid` is the server `name`, or the launcher's child about to become
 * it, which has the launcher's own name (`was`) until then. A number is
 * another program's only once the launcher is gone: until it reaps them, its
 * children keep theirs. */
static bool is(long pid, const char *name, const char *was)
{
#ifdef __linux__
	char path[64], comm[32] = "";
	FILE *f;

	snprintf(path, sizeof path, "/proc/%ld/comm", pid);
	if (!(f = fopen(path, "r"))) return false;
	if (!fgets(comm, sizeof comm, f)) comm[0] = '\0';
	fclose(f);
	comm[strcspn(comm, "\n")] = '\0';
	return !strcmp(comm, name) || (was[0] && !strcmp(comm, was));
#else
	(void)name; (void)was;
	return pid > 0;
#endif
}

static bool gone_in(long pid, unsigned ms)
{
	unsigned t;

	for (t = 0; t < ms; t += NAP_MS) {
		if (!spawn_alive(pid)) return true;
		nap();
	}
	return !spawn_alive(pid);
}

/* TERM, a moment to go cleanly, then KILL. One that a driver holds does not
 * go for that either: said, and the rest goes on, whose steps have bounds of
 * their own. */
static void end(long pid, const char *name, const char *was, unsigned ms)
{
	if (pid <= 0 || !spawn_alive(pid) || !is(pid, name, was)) return;
	kill((pid_t)pid, SIGTERM);
	if (gone_in(pid, ms)) return;
	kill((pid_t)pid, SIGKILL);
	if (!gone_in(pid, ms)) fprintf(stderr, "hotspot: %s (%ld) does not end\n", name, pid);
}

/* The system's script, to its end: each step of it that can hang has a bound
 * there. What it says goes to the log when it fails. */
static bool script(const char *path, const char *verb)
{
	char *argv[] = { (char *)path, (char *)verb, NULL };
	char *said = malloc(SAID_MAX);
	const int rc = spawn_capture(argv, said, said ? SAID_MAX : 0, 0);

	if (rc != 0) {
		fprintf(stderr, "hotspot: Wi-Fi's %s after it failed (%d)\n", verb, rc);
		if (said && said[0]) fprintf(stderr, "%s%s", said, said[strlen(said) - 1] == '\n' ? "" : "\n");
	}
	free(said);
	return rc == 0;
}

void hotend_run(const hotend *h, const char *was)
{
	char own[32];
	size_t i;

	if (!was) {
		program_name(own, sizeof own);
		was = own;
	}
	/* Before anything else touches the radio or the supplicant */
	for (i = 0; i < sizeof h->first / sizeof h->first[0]; i++)
		while (spawn_alive(h->first[i])) nap();
	end(h->udhcpd, "udhcpd", was, UDHCPD_MS);
	end(h->hostapd, "hostapd", was, HOSTAPD_MS);
	if (h->iface[0]) hotend_addr(h->iface, "0.0.0.0", false);
	/* The radio as Wi-Fi Off leaves it, before the supplicant comes back on
	 * it: a chip starts again in station mode, not as hostapd left it */
	if (h->off) script(h->script, "stop");
	if (h->wifi && script(h->script, "start")) fprintf(stderr, "hotspot: Wi-Fi back on\n");
}

bool hotend_start(const hotend *h)
{
	char n[5][24], was[32];
	char *argv[13];
	int i;

	program_name(was, sizeof was);
	for (i = 0; i < 3; i++) snprintf(n[i], sizeof n[i], "%ld", h->first[i]);
	snprintf(n[3], sizeof n[3], "%ld", h->udhcpd);
	snprintf(n[4], sizeof n[4], "%ld", h->hostapd);
	argv[0] = (char *)g_program;
	argv[1] = (char *)HOTEND_ARG;
	argv[2] = (char *)h->script;
	argv[3] = (char *)h->iface;
	for (i = 0; i < 5; i++) argv[4 + i] = n[i];
	argv[9] = (char *)(h->off ? "1" : "0");
	argv[10] = (char *)(h->wifi ? "1" : "0");
	argv[11] = was;
	argv[12] = NULL;
	return wifi_turn_job(argv, h->wifi);
}

int hotend_main(int argc, char *argv[])
{
	hotend h;
	int i;

	if (argc < 12) return 2;
	h.script = argv[2];
	h.iface = argv[3];
	for (i = 0; i < 3; i++) h.first[i] = atol(argv[4 + i]);
	h.udhcpd = atol(argv[7]);
	h.hostapd = atol(argv[8]);
	h.off = argv[9][0] == '1';
	h.wifi = argv[10][0] == '1';
	hotend_run(&h, argv[11]);
	return 0;
}

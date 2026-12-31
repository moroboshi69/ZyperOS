/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* portstate-check: the two sides tools/portstate.c talks to, for its check
 * (tools/portstate-check.sh), with no SDL and no display.
 *
 *   portstate-check port       a game: a count that goes up ten times a second, each on a line of
 *                              its own output, and the port's side of the two pipes in ZY_STATE_FDS
 *                              as plastron's SDL2 speaks it. PORT_NO=CODE: it cannot be saved.
 *                              PORT_LATE=MS: it presents its first frame after that long
 *                              PORTSTATE_INPUT=DIR: as it takes its devices back it prints how many are in DIR
 *   portstate-check keys DIR N   a gptokeyb: half a second after its start it makes DIR/eventK, the first K that
 *                              is free, and TERM removes it. It holds DIR/uinput
 *   portstate-check ask SOCK LINE    a line to the helper's socket; its answer's lines
 *   portstate-check first DIR        waits, and prints the first name that is removed in DIR */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static int line_in(int fd, char *out, size_t n)
{
	size_t k = 0;
	char   c;

	for (;;) {
		ssize_t r = read(fd, &c, 1);

		if (r < 0 && errno == EINTR) continue;
		if (r != 1) return -1;
		if (c == '\n') break;
		if (k + 1 < n) out[k++] = c;
	}
	out[k] = '\0';
	return 0;
}

static int events_in(const char *dir)
{
	DIR *d = dir ? opendir(dir) : NULL;
	struct dirent *e;
	int n = 0;

	while (d && (e = readdir(d))) n += !strncmp(e->d_name, "event", 5);
	if (d) closedir(d);
	return n;
}

static char g_event[1200];
static void keys_end(int sig) { (void)sig; if (g_event[0]) unlink(g_event); _exit(0); }

static int keys(const char *dir)
{
	int k, fd;

	signal(SIGTERM, keys_end);
	snprintf(g_event, sizeof g_event, "%s/uinput", dir);
	fd = open(g_event, O_RDONLY);
	g_event[0] = '\0';
	if (fd < 0) return 1;
	usleep(500000);
	for (k = 0; k < 16; k++) {
		snprintf(g_event, sizeof g_event, "%s/event%d", dir, k);
		if ((fd = open(g_event, O_CREAT | O_EXCL | O_RDONLY | O_CLOEXEC, 0644)) >= 0) break;
	}
	alarm(60);
	for (;;) pause();
}

static int port(void)
{
	const char *fds = getenv("ZY_STATE_FDS"), *no = getenv("PORT_NO"), *late = getenv("PORT_LATE");
	int   r = -1, w = -1, count = 0, wait = late ? atoi(late) / 100 : 0;
	char  ask[1100], path[1200];
	struct timespec t0, t;

	if (fds && sscanf(fds, "%d,%d", &r, &w) != 2) r = w = -1;
	setvbuf(stdout, NULL, _IOLBF, 0);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (;; count++) {
		struct pollfd pf = { r, POLLIN, 0 };

		clock_gettime(CLOCK_MONOTONIC, &t);
		/* The count, and the clock since the start: a load must not take it back */
		printf("count %d clock %ld\n", count, (long)(t.tv_sec - t0.tv_sec));
		usleep(100000);
		if (r < 0 || count < wait) continue;
		if (count == wait) dprintf(w, "ready %d\n", (int)getpid());
		if (poll(&pf, 1, 0) <= 0) continue;
		if (line_in(r, ask, sizeof ask)) { r = -1; continue; }
		if (!strcmp(ask, "can")) {
			if (no) dprintf(w, "no %s the check asked for it\n", no);
			else dprintf(w, "yes\n");
		} else if (!strncmp(ask, "letgo ", 6)) {
			FILE *f;

			if (no) { dprintf(w, "no %s the check asked for it\n", no); continue; }
			snprintf(path, sizeof path, "%s/gl.bin", ask + 6);
			if (!(f = fopen(path, "w"))) { dprintf(w, "no failed %s: %s\n", path, strerror(errno)); continue; }
			fprintf(f, "%d\n", count);
			fclose(f);
			dprintf(w, "gone %d\n", (int)getpid());
			/* Let go: it waits here, and here it is saved */
			if (line_in(r, ask, sizeof ask)) return 3;
			/* Once: a port that cannot take its devices back ends, as SDL2's part does */
			if (getenv("PORT_LOST") && !unlink(getenv("PORT_LOST"))) { dprintf(w, "lost gl the check asked for it\n"); return 1; }
			if (strcmp(ask, "goon") != 0 || !(f = fopen(path, "r"))) { dprintf(w, "lost failed %s\n", path); continue; }
			if (fscanf(f, "%d", &count) != 1) count = -1000;
			fclose(f);
			printf("back at %d with %d keyboards\n", count, events_in(getenv("PORTSTATE_INPUT")));
			dprintf(w, "back\n");
		}
	}
}

static int ask(const char *sock, const char *line)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	int  fd = socket(AF_UNIX, SOCK_STREAM, 0), i;
	char buf[1200];
	ssize_t r;

	if (fd < 0 || strlen(sock) >= sizeof a.sun_path) return 2;
	strcpy(a.sun_path, sock);
	/* The helper makes its socket as it starts */
	for (i = 0; connect(fd, (struct sockaddr *)&a, sizeof a) != 0; i++) {
		if (i == 50) { printf("no helper at %s\n", sock); return 1; }
		usleep(100000);
	}
	dprintf(fd, "%s\n", line);
	shutdown(fd, SHUT_WR);
	while ((r = read(fd, buf, sizeof buf)) > 0) fwrite(buf, 1, (size_t)r, stdout);
	close(fd);
	return 0;
}

static int first(const char *dir)
{
	char buf[4096] __attribute__((aligned(8)));
	int  fd = inotify_init1(IN_CLOEXEC);

	if (fd < 0 || inotify_add_watch(fd, dir, IN_DELETE) < 0) return 2;
	alarm(20);
	if (read(fd, buf, sizeof buf) <= 0) return 1;
	printf("%s\n", ((struct inotify_event *)buf)->name);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "first")) return first(argv[2]);
	if (argc == 2 && !strcmp(argv[1], "port")) return port();
	if (argc == 4 && !strcmp(argv[1], "keys")) return keys(argv[2]);
	if (argc == 4 && !strcmp(argv[1], "ask")) return ask(argv[2], argv[3]);
	return 2;
}

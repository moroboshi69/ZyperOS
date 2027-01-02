/* SPDX-License-Identifier: GPL-3.0-only */
#include "cable.h"
#include "cableid.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef SOCK_CLOEXEC
#define SOCK_CLOEXEC 0
#endif

enum {
	VERSION = 1,       /* of the hello, and of what the two cores say to each other */
	TRY_MS = 500,      /* a try to reach the host, and the next one after it */
	HELLO_MS = 5000,   /* for all of the hello: one that says nothing keeps nobody out for longer */
	OVER_MS = 1000,    /* for a last word to be read, before the connection closes */
};

/* The first thing each one says. The first eight bytes are the same in every
 * version, so two versions can tell each other apart. */
typedef struct {
	char magic[4];
	uint8_t version, host, zero[2];
	char name[CABLE_NAME], game[CABLE_GAME];
} hello;
_Static_assert(sizeof(hello) == 128, "the hello is 128 bytes");
enum { HEAD = 8 };
static const char MAGIC[4] = { 'Z', 'N', 'L', 'C' };

typedef enum { MET, NOBODY, OTHER_VERSION, LAUNCHER_GONE } meeting;

static int64_t now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* 1 when `fd` has `events`, 0 at `end` (-1 for no end), -1 when the launcher
 * went or spoke: it has nothing to say to this */
static int until(int fd, short events, int64_t end)
{
	struct pollfd p[2] = { { STDIN_FILENO, POLLIN, 0 }, { fd, events, 0 } };

	for (;;) {
		const int64_t left = end < 0 ? -1 : end - now();
		if (end >= 0 && left <= 0) return 0;
		const int n = poll(p, 2, (int)left);
		if (n < 0 && errno == EINTR) continue;
		if (n < 0 || p[0].revents) return -1;
		if (n && p[1].revents) return 1;
	}
}

/* All of it: 1, 0 for a connection that ended or took too long, -1 as above */
static int whole(int fd, void *data, size_t n, bool out, int64_t end)
{
	uint8_t *p = data;

	while (n) {
		const ssize_t k = out ? send(fd, p, n, MSG_NOSIGNAL) : recv(fd, p, n, 0);
		if (k > 0) { p += k; n -= (size_t)k; continue; }
		if (!k || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) return 0;
		const int r = until(fd, out ? POLLOUT : POLLIN, end);
		if (r != 1) return r;
	}
	return 1;
}

static void said(char *to, const char *from, size_t n)
{
	snprintf(to, n, "%s", from ? from : "");
}

/* The other one's words, for a log and a line on the screen */
static void clean(char *s, size_t n, bool ascii)
{
	s[n - 1] = 0;
	for (; *s; s++)
		if ((unsigned char)*s < 0x20 || *s == 0x7f || (ascii && (unsigned char)*s > 0x7f)) *s = ' ';
}

/* Both say who they are. The one that joined says it first and, once it has
 * read the host's, one byte more: each knows then that the other one has all
 * of it, and nothing waits on the connection that is not the games'. */
static meeting greet(const cable_end *e, int fd, hello *theirs)
{
	hello mine = { .version = VERSION, .host = e->host };
	const int64_t end = now() + HELLO_MS;
	uint8_t yes = 'Y';
	int r = 1;

	memcpy(mine.magic, MAGIC, sizeof MAGIC);
	said(mine.name, e->name, sizeof mine.name);
	said(mine.game, e->game, sizeof mine.game);
	if (!e->host) r = whole(fd, &mine, sizeof mine, true, end);
	if (r == 1) r = whole(fd, theirs, HEAD, false, end);
	if (r == 1 && !memcmp(theirs->magic, MAGIC, sizeof MAGIC) && theirs->version != VERSION) {
		if (e->host) r = whole(fd, &mine, sizeof mine, true, end);
		/* What the other one still says is read away. With it unread the
		 * close is a reset, which can reach the other one before our words. */
		shutdown(fd, SHUT_WR);
		const int64_t over = now() + OVER_MS;
		while (r == 1 && (r = until(fd, POLLIN, over)) == 1 && recv(fd, theirs, sizeof *theirs, 0) > 0) ;
		return r < 0 ? LAUNCHER_GONE : OTHER_VERSION;
	}
	if (r == 1 && (memcmp(theirs->magic, MAGIC, sizeof MAGIC) || theirs->host == e->host)) return NOBODY;
	if (r == 1) r = whole(fd, theirs->name, sizeof *theirs - HEAD, false, end);
	if (r == 1 && e->host) r = whole(fd, &mine, sizeof mine, true, end);
	if (r == 1) r = whole(fd, &yes, 1, !e->host, end);
	if (r < 0) return LAUNCHER_GONE;
	if (!r || yes != 'Y') return NOBODY;
	clean(theirs->name, sizeof theirs->name, true);
	clean(theirs->game, sizeof theirs->game, false);
	return MET;
}

static int made(const cable_end *e, unsigned port)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr = e->own };
	const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), one = 1;

	if (fd < 0) return -1;
	if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) || fcntl(fd, F_SETFL, O_NONBLOCK) ||
	    bind(fd, (struct sockaddr *)&a, sizeof a)) {
		close(fd);
		return -1;
	}
	return fd;
}

static meeting host(const cable_end *e, int *out, hello *theirs, const char **error)
{
	const int listener = made(e, e->port);
	meeting m = NOBODY;

	if (listener < 0 || listen(listener, 1)) {
		*error = "network";
		if (listener >= 0) close(listener);
		return NOBODY;
	}
	printf("WAIT\n");
	while (m == NOBODY) {
		struct sockaddr_in a;
		socklen_t n = sizeof a;
		if (until(listener, POLLIN, -1) != 1) { m = LAUNCHER_GONE; break; }
		const int fd = accept(listener, (struct sockaddr *)&a, &n);
		if (fd < 0) continue;
		if (cableid_near(e->own.s_addr, a.sin_addr.s_addr) && !fcntl(fd, F_SETFL, O_NONBLOCK))
			m = greet(e, fd, theirs);
		if (m == MET) *out = fd;
		else close(fd);
	}
	close(listener);
	return m;
}

static meeting join(const cable_end *e, int *out, hello *theirs, const char **error)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)e->port), .sin_addr = e->other };

	printf("WAIT\n");
	for (;;) {
		const int64_t next = now() + TRY_MS;
		const int fd = cableid_near(e->own.s_addr, e->other.s_addr) ? made(e, 0) : -1;
		int failed, r = 0;
		socklen_t n = sizeof failed;

		if (fd < 0) { *error = "network"; return NOBODY; }
		if (!connect(fd, (struct sockaddr *)&a, sizeof a)) r = 1;
		else if (errno == EINPROGRESS) r = until(fd, POLLOUT, next);
		if (r == 1 && !getsockopt(fd, SOL_SOCKET, SO_ERROR, &failed, &n) && !failed) {
			const meeting m = greet(e, fd, theirs);
			if (m == MET) { *out = fd; return m; }
			if (m != NOBODY) { close(fd); return m; }
		}
		close(fd);
		if (r < 0 || until(-1, 0, next) < 0) return LAUNCHER_GONE;
	}
}

/* The connection as the games have it: two bytes at a time, each gone at once.
 * And the kernels ask each other once a second, so the launcher can tell from
 * the connection when the other one was last there (launcher/linkway.h), while
 * both games are paused too. It reads without an end, as the core does. */
static bool as_cable(int fd)
{
	const int one = 1, second = 1;
#ifdef __linux__
	const int idle = TCP_KEEPIDLE, times = 60;   /* long after the launcher's own limit */
#else
	const int idle = TCP_KEEPALIVE, times = 5;   /* no last answer to read there: its end says it */
#endif
	return !setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one) &&
	       !setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one) &&
	       !setsockopt(fd, IPPROTO_TCP, idle, &second, sizeof second) &&
	       !setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &second, sizeof second) &&
	       !setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &times, sizeof times) &&
	       !fcntl(fd, F_SETFL, 0);
}

/* The last line, with the connection itself. The launcher closes its end once
 * it has it, and this one's copy stays open for that long: macOS ends the
 * reading side of a socket whose only copy is still on its way. */
static bool give(int fd, const hello *theirs)
{
	char line[sizeof "LINKED \t\n" + CABLE_NAME + CABLE_GAME];
	union { struct cmsghdr head; char room[CMSG_SPACE(sizeof(int))]; } ctl = { 0 };
	struct iovec v = { line, (size_t)snprintf(line, sizeof line, "LINKED %s\t%s\n", theirs->name, theirs->game) };
	struct msghdr m = { .msg_iov = &v, .msg_iovlen = 1, .msg_control = ctl.room, .msg_controllen = sizeof ctl.room };
	struct cmsghdr *c = CMSG_FIRSTHDR(&m);

	c->cmsg_level = SOL_SOCKET;
	c->cmsg_type = SCM_RIGHTS;
	c->cmsg_len = CMSG_LEN(sizeof fd);
	memcpy(CMSG_DATA(c), &fd, sizeof fd);
	fflush(stdout);
	return sendmsg(STDOUT_FILENO, &m, MSG_NOSIGNAL) == (ssize_t)v.iov_len && until(-1, 0, -1) < 0;
}

bool cable_own(struct in_addr a)
{
	const uint32_t ip = ntohl(a.s_addr);

	return ip >> 16 == (10 << 8 | 42) || ip >> 24 == 127;
}

const char *cable_meet(const cable_end *e)
{
	const char *error = "connection";
	hello theirs = { 0 };
	int fd = -1;

	switch ((e->host ? host : join)(e, &fd, &theirs, &error)) {
	case MET:
		error = as_cable(fd) && give(fd, &theirs) ? NULL : "connection";
		close(fd);
		return error;
	case OTHER_VERSION:
		return "version";
	case NOBODY:
	case LAUNCHER_GONE:
		break;
	}
	return error;
}

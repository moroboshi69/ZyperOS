/* SPDX-License-Identifier: GPL-3.0-only */
#include "linkway.h"
#include "session.h"
#include "../../cableid.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/tcp.h>   /* the kernel's tcp_info whole: glibc's ends before segs_in */
#endif

static struct {
	const char *exe, *port;
	mp_session s;
	bool begun;     /* s: mp_end is owed */
	int fd;
	uint32_t own, other;
	uint32_t segs;          /* what came in on it, and when that last changed */
	unsigned segs_at;
} g = { .fd = -1 };

void linkway_use(const char *exe, const char *port)
{
	g.exe = exe;
	g.port = port;
}

static void program_ends(void)
{
	if (g.begun) mp_end(&g.s);
	g.begun = false;
}

bool linkway_meet(const char *own, const char *host, const char *name, const char *game)
{
	linkway_cut();
	g.begun = true;
	return mp_begin_cable(&g.s, &(mp_cable){ g.exe, own, host, name, game, g.port });
}

link_met linkway_poll(char *name, unsigned namen, char *game, unsigned gamen)
{
	struct sockaddr_in own, other;
	socklen_t a = sizeof own, b = sizeof other;

	if (!g.begun) return LINK_UNMET;
	mp_poll(&g.s);
	if (g.s.stage == MP_ERROR) return g.s.error == MP_INCOMPATIBLE ? LINK_OTHER_VERSION : LINK_UNMET;
	if (g.s.stage != MP_READY) return LINK_MEETING;
	if (getsockname(g.s.link, (struct sockaddr *)&own, &a) || getpeername(g.s.link, (struct sockaddr *)&other, &b) ||
	    own.sin_family != AF_INET) return LINK_UNMET;
	g.own = own.sin_addr.s_addr;
	g.other = other.sin_addr.s_addr;
	g.fd = g.s.link;
	g.s.link = -1;
	g.segs = 0;
	g.segs_at = mp_sys.now();
	snprintf(name, namen, "%s", g.s.other);
	snprintf(game, gamen, "%s", g.s.title);
	return LINK_MET;
}

int linkway_fd(void) { return g.fd; }

int linkway_heard(void)
{
#ifdef POLLRDHUP
	const short end = POLLRDHUP;
#else
	const short end = POLLIN;       /* POLLHUP comes with it alone */
#endif
	struct pollfd p = { g.fd, end, 0 };
	int broken = 0, status;
	socklen_t n = sizeof broken;

	/* The program gave the connection and ended by itself */
	if (g.begun && mp_gone(&g.s, &status)) program_ends();
	if (g.fd < 0 || !cableid_near(g.own, g.other)) return LINK_BROKEN;
	if (poll(&p, 1, 0) < 0) return LINK_BROKEN;
	if (getsockopt(g.fd, SOL_SOCKET, SO_ERROR, &broken, &n)) return LINK_BROKEN;
	/* A close with words of ours unread over there is a reset: the other one
	 * closed it too */
	if (broken) return broken == ECONNRESET || broken == EPIPE ? LINK_CLOSED : LINK_BROKEN;
	if (p.revents & ~POLLIN) return LINK_CLOSED;
#ifdef __linux__
	/* Anything at all from the other kernel, which is asked once a second when
	 * nothing else goes and asks too (cable.c's keep alive). Not the time of
	 * its last answer: with a transfer on its way as the radio went, this
	 * kernel sends it again after longer and longer waits, 3 s at the fifth,
	 * and reads no answer meanwhile, though the other one is back. */
	struct tcp_info i;
	const unsigned now = mp_sys.now();
	n = sizeof i;
	if (getsockopt(g.fd, IPPROTO_TCP, TCP_INFO, &i, &n) ||
	    n < offsetof(struct tcp_info, tcpi_segs_in) + sizeof i.tcpi_segs_in) return LINK_BROKEN;
	if (i.tcpi_segs_in != g.segs) {
		g.segs = i.tcpi_segs_in;
		g.segs_at = now;
	}
	return (int)(now - g.segs_at);
#else
	/* Its own kernel says it: ETIMEDOUT above, as long after (cable.c) */
	return 0;
#endif
}

void linkway_cut(void)
{
	if (g.fd >= 0) {
		shutdown(g.fd, SHUT_RDWR);
		close(g.fd);
		g.fd = -1;
	}
	program_ends();
}

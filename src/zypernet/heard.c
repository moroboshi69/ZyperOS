/* SPDX-License-Identifier: GPL-3.0-only */
#include "heard.h"
#include "cableid.h"

#include <netinet/in.h>
#include <stddef.h>
#include <sys/socket.h>
#ifdef __linux__
#include <linux/tcp.h>   /* the kernel's tcp_info whole: glibc's ends before segs_in */
#else
#include <netinet/tcp.h>
#endif

bool heard_begin(heard *h, int fd, int64_t now)
{
	struct sockaddr_in own, other;
	socklen_t a = sizeof own, b = sizeof other;
	const int one = 1, second = HEARD_EACH_MS / 1000;
#ifdef __linux__
	const int idle = TCP_KEEPIDLE, times = 60;   /* long after HEARD_LOST_MS */
#else
	const int idle = TCP_KEEPALIVE, times = HEARD_LOST_MS / HEARD_EACH_MS - 1;   /* its own end says it */
#endif
	if (getsockname(fd, (struct sockaddr *)&own, &a) || getpeername(fd, (struct sockaddr *)&other, &b) ||
	    own.sin_family != AF_INET) return false;
	*h = (heard){ .own = own.sin_addr.s_addr, .other = other.sin_addr.s_addr, .at = now };
	return !setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one) &&
	       !setsockopt(fd, IPPROTO_TCP, idle, &second, sizeof second) &&
	       !setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &second, sizeof second) &&
	       !setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &times, sizeof times);
}

bool heard_still(heard *h, int fd, int64_t now)
{
	if (!cableid_near(h->own, h->other)) return false;
#ifdef __linux__
	/* Anything at all from the other kernel. Not the time of its last answer:
	 * with a byte on its way as the radio went, this kernel sends it again
	 * after longer and longer waits, 3 s at the fifth, and reads no answer
	 * meanwhile, though the other one is back. */
	struct tcp_info i;
	socklen_t n = sizeof i;
	if (getsockopt(fd, IPPROTO_TCP, TCP_INFO, &i, &n) ||
	    n < offsetof(struct tcp_info, tcpi_segs_in) + sizeof i.tcpi_segs_in) return false;
	if (i.tcpi_segs_in != h->segs) {
		h->segs = i.tcpi_segs_in;
		h->at = now;
	}
	return now - h->at < HEARD_LOST_MS;
#else
	(void)fd;
	(void)now;
	return true;
#endif
}

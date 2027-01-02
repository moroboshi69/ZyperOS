/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef GBLINK_PAIR_H
#define GBLINK_PAIR_H

/* One connection of a Link Cable with both its ends in this process, for the
 * core's tests (gblink-loopback.c, gblink-pace.c): TCP over 127.0.0.1, as
 * ZyperNet's program makes it between two handhelds (src/zypernet/broker.c)
 * and their launchers give it to the two games. */
#include <arpa/inet.h>
#include <netinet/in.h>
/* The kernel's own on Linux: its tcp_info has the byte counts that
 * gblink-pace.c reads, and no file can have glibc's beside it */
#ifdef __linux__
#include <linux/tcp.h>
#else
#include <netinet/tcp.h>
#endif
#include <stdbool.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static bool link_pair(int fd[2])
{
	struct sockaddr_in a;
	socklen_t n = sizeof a;
	const int one = 1, l = socket(AF_INET, SOCK_STREAM, 0);

	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 1) ||
	    getsockname(l, (struct sockaddr *)&a, &n) || (fd[0] = socket(AF_INET, SOCK_STREAM, 0)) < 0 ||
	    connect(fd[0], (struct sockaddr *)&a, sizeof a) || (fd[1] = accept(l, NULL, NULL)) < 0) return false;
	close(l);
	return !setsockopt(fd[0], IPPROTO_TCP, TCP_NODELAY, &one, sizeof one) &&
	       !setsockopt(fd[1], IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
}

#endif

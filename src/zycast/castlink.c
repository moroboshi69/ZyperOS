/* SPDX-License-Identifier: GPL-3.0-only */
/* See castlink.h. */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>

#include <openssl/ssl.h>

#include "castlink.h"

static SSL_CTX *g_ctx;

bool castlink_hold(int fd, const char *ifname)
{
	if (!ifname || !ifname[0]) return true;
#ifdef SO_BINDTODEVICE
	return setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, ifname, (socklen_t)strlen(ifname) + 1) == 0;
#else
	(void)fd;
	return false;
#endif
}

bool castlink_own(const castlink *l, uint8_t addr[4])
{
	struct sockaddr_in a;
	socklen_t n = sizeof a;

	if (l->fd < 0 || getsockname(l->fd, (struct sockaddr *)&a, &n) || a.sin_family != AF_INET || !a.sin_addr.s_addr) return false;
	memcpy(addr, &a.sin_addr.s_addr, 4);
	return true;
}

bool castlink_open(castlink *l, const uint8_t addr[4], uint16_t port, const char *ifname)
{
	struct sockaddr_in a = { 0 };
	int on = 1;

	memset(l, 0, sizeof *l);
	l->fd = -1;
	if (!g_ctx) {
		if (!(g_ctx = SSL_CTX_new(TLS_client_method()))) return false;
		SSL_CTX_set_min_proto_version(g_ctx, TLS1_2_VERSION);
		SSL_CTX_set_verify(g_ctx, SSL_VERIFY_NONE, NULL);       /* castlink.h says why */
	}
	l->fd = socket(AF_INET, SOCK_STREAM, 0);
	if (l->fd < 0) return false;
	fcntl(l->fd, F_SETFL, fcntl(l->fd, F_GETFL, 0) | O_NONBLOCK);
	fcntl(l->fd, F_SETFD, FD_CLOEXEC);
	setsockopt(l->fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
#ifdef SO_NOSIGPIPE
	setsockopt(l->fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
	if (!castlink_hold(l->fd, ifname)) { castlink_close(l); return false; }
	a.sin_family = AF_INET;
	a.sin_port = htons(port);
	memcpy(&a.sin_addr.s_addr, addr, 4);
	if (connect(l->fd, (struct sockaddr *)&a, sizeof a) && errno != EINPROGRESS) { castlink_close(l); return false; }
	l->ssl = SSL_new(g_ctx);
	if (!l->ssl || SSL_set_fd(l->ssl, l->fd) != 1) { castlink_close(l); return false; }
	SSL_set_connect_state(l->ssl);
	l->wants = POLLOUT;
	return true;
}

int castlink_fd(const castlink *l) { return l->fd; }
short castlink_wants(const castlink *l) { return l->wants; }
bool castlink_ready(const castlink *l) { return l->shaken; }
bool castlink_more(const castlink *l) { return l->more; }

void castlink_close(castlink *l)
{
	if (l->ssl) { if (l->shaken) SSL_shutdown(l->ssl); SSL_free(l->ssl); }
	if (l->fd >= 0) close(l->fd);
	memset(l, 0, sizeof *l);
	l->fd = -1;
}

/* Whether the channel goes on after an OpenSSL call that did not finish */
static bool goes_on(castlink *l, int r)
{
	const int e = SSL_get_error(l->ssl, r);

	if (e == SSL_ERROR_WANT_READ) return true;
	if (e == SSL_ERROR_WANT_WRITE) { l->wants |= POLLOUT; return true; }
	return false;
}

bool castlink_turn(castlink *l, castlink_got got, void *ctx)
{
	if (l->fd < 0 || !l->ssl) return false;
	l->wants = POLLIN;
	if (!l->shaken) {
		const int r = SSL_do_handshake(l->ssl);

		if (r != 1) return goes_on(l, r);
		l->shaken = true;
	}
	while (l->waiting) {
		const int r = SSL_write(l->ssl, l->out, (int)l->waiting);

		if (r <= 0) { if (!goes_on(l, r)) return false; break; }
		memmove(l->out, l->out + r, l->waiting - (size_t)r);
		l->waiting -= (size_t)r;
	}
	l->more = false;
	for (int taken = 0;;) {
		long whole;

		/* What is whole in the buffer first; then more from the socket */
		while ((whole = cast_whole(l->in, l->have)) > 0) {
			cast_msg m;

			if (taken++ >= CASTLINK_TURN) { l->more = true; return true; }
			/* One that cannot be read is passed over: its length was right,
			 * so the next one is found */
			if (cast_read(l->in + 4, (size_t)whole - 4, &m) && got) got(&m, ctx);
			memmove(l->in, l->in + whole, l->have - (size_t)whole);
			l->have -= (size_t)whole;
		}
		if (whole < 0) return false;
		{
			const int r = SSL_read(l->ssl, l->in + l->have, (int)(sizeof l->in - l->have));

			if (r <= 0) return goes_on(l, r);
			l->have += (size_t)r;
		}
	}
}

bool castlink_send(castlink *l, const uint8_t *msg, size_t n)
{
	if (!l->shaken || !n || n > sizeof l->out - l->waiting) return false;
	memcpy(l->out + l->waiting, msg, n);
	l->waiting += n;
	l->wants |= POLLOUT;
	return true;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* One developer session over TCP and mutually pinned TLS 1.3. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "peer.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>

enum { SETUP_MS = 120000, CONNECT_MS = 10000, PLAY_MS = 5000 };
static int sock = -1, timeout_ms;
static SSL *tls;

static int64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static bool ready(int fd, short events, int64_t end)
{
	struct pollfd p = { fd, events, 0 };
	for (;;) {
		int64_t left = end - now_ms();
		if (left <= 0) return false;
		int n = poll(&p, 1, (int)left);
		if (n < 0 && errno == EINTR) continue;
		return n == 1 && (p.revents & events);
	}
}

static bool local_ip(struct in_addr addr)
{
	uint32_t ip = ntohl(addr.s_addr);
	return ip >> 24 == 127 || ip >> 24 == 10 || ip >> 20 == 0xac1 ||
	       ip >> 16 == 0xc0a8 || ip >> 16 == 0xa9fe;
}

static bool setup_fd(int fd)
{
	return fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 &&
	       fcntl(fd, F_SETFL, O_NONBLOCK) == 0;
}

static bool connect_peer(bool host, const char *ip, unsigned port)
{
	struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
	int one = 1;
	if (port > 65535 || (!host && !port) || !ip ||
	    inet_pton(AF_INET, ip, &addr.sin_addr) != 1 || !local_ip(addr.sin_addr)) return false;
	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0 || !setup_fd(sock)) return false;
	if (host) {
		socklen_t n = sizeof addr;
		if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) ||
		    bind(sock, (struct sockaddr *)&addr, sizeof addr) || listen(sock, 1) ||
		    getsockname(sock, (struct sockaddr *)&addr, &n)) return false;
		fprintf(stderr, "LISTENING %u\n", (unsigned)ntohs(addr.sin_port));
		fflush(stderr);
		if (!ready(sock, POLLIN, now_ms() + SETUP_MS)) return false;
		int fd = accept(sock, (struct sockaddr *)&addr, &n);
		close(sock);
		sock = fd;
		if (fd < 0 || !local_ip(addr.sin_addr) || !setup_fd(fd)) return false;
	} else if (connect(sock, (struct sockaddr *)&addr, sizeof addr) < 0) {
		int err = 0;
		socklen_t n = sizeof err;
		if (errno != EINPROGRESS || !ready(sock, POLLOUT, now_ms() + CONNECT_MS) ||
		    getsockopt(sock, SOL_SOCKET, SO_ERROR, &err, &n) || err) return false;
	}
	return setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one) == 0;
}

static bool retry(int result, int64_t end)
{
	int err = SSL_get_error(tls, result);
	if (err == SSL_ERROR_WANT_READ) return ready(sock, POLLIN, end);
	if (err == SSL_ERROR_WANT_WRITE) return ready(sock, POLLOUT, end);
	return false;
}

/* Do not let an encrypted private key prompt on the protocol's stdin. */
static int no_password(char *buf, int n, int writing, void *arg)
{
	(void)buf; (void)n; (void)writing; (void)arg;
	return 0;
}

bool peer_open(bool host, const char *ip, unsigned port, const char *cert,
               const char *key, const char *peer_cert)
{
	if (tls || !cert || !key || !peer_cert || signal(SIGPIPE, SIG_IGN) == SIG_ERR) return false;
	bool ok = false;
	SSL_CTX *ctx = SSL_CTX_new(TLS_method());
	BIO *in = BIO_new_file(peer_cert, "r");
	X509 *pin = in ? PEM_read_bio_X509(in, NULL, NULL, NULL) : NULL;
	BIO_free(in);
	if (!ctx || !pin) goto done;
	SSL_CTX_set_default_passwd_cb(ctx, no_password);
	SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, NULL);
	SSL_CTX_set_session_cache_mode(ctx, SSL_SESS_CACHE_OFF);
	if (!SSL_CTX_set_min_proto_version(ctx, TLS1_3_VERSION) ||
	    !SSL_CTX_set_max_proto_version(ctx, TLS1_3_VERSION) ||
	    !SSL_CTX_set_num_tickets(ctx, 0) || !SSL_CTX_set_max_early_data(ctx, 0) ||
	    !SSL_CTX_use_certificate_file(ctx, cert, SSL_FILETYPE_PEM) ||
	    !SSL_CTX_use_PrivateKey_file(ctx, key, SSL_FILETYPE_PEM) ||
	    !SSL_CTX_check_private_key(ctx) ||
	    !X509_STORE_add_cert(SSL_CTX_get_cert_store(ctx), pin) ||
	    !X509_VERIFY_PARAM_set_flags(SSL_CTX_get0_param(ctx), X509_V_FLAG_PARTIAL_CHAIN)) goto done;
	tls = SSL_new(ctx);
	if (!tls || !connect_peer(host, ip, port) || !SSL_set_fd(tls, sock)) goto done;
	if (host) SSL_set_accept_state(tls);
	else SSL_set_connect_state(tls);

	int64_t end = now_ms() + CONNECT_MS;
	for (;;) {
		ERR_clear_error();
		int r = SSL_do_handshake(tls);
		if (r == 1) break;
		if (!retry(r, end)) goto done;
	}
	X509 *other = SSL_get0_peer_certificate(tls);
	ok = other && SSL_get_verify_result(tls) == X509_V_OK && X509_cmp(other, pin) == 0;
	if (ok) timeout_ms = SETUP_MS;
done:
	SSL_CTX_free(ctx);
	X509_free(pin);
	if (!ok) peer_close();
	return ok;
}

bool peer_play(void)
{
	if (!tls) return false;
	timeout_ms = PLAY_MS;
	return true;
}

/* An early read during prediction must not wait for the rest of a
 * fragmented TLS record. Stage up to one complete input. */
static unsigned char ahead[40];
static size_t have;

bool peer_readable(size_t bytes)
{
	if (!tls || bytes > sizeof ahead || have >= bytes) return true;
	size_t n = 0;
	ERR_clear_error();
	int result = SSL_read_ex(tls, ahead + have, bytes - have, &n);
	if (result == 1) {
		have += n;
		return have == bytes;
	}
	int err = SSL_get_error(tls, result);
	if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) return false;
	timeout_ms = 0;
	peer_close();
	return true; /* the required receive will report the failure */
}

/* Exactly len bytes, with one deadline for the entire call. */
static bool transfer(const unsigned char *src, unsigned char *dst, size_t len)
{
	if (!tls) return false;
	int64_t end = now_ms() + timeout_ms;
	while (len) {
		size_t n = 0;
		if ((!src && !dst) || now_ms() >= end) goto failed;
		ERR_clear_error();
		int r = src ? SSL_write_ex(tls, src, len, &n) : SSL_read_ex(tls, dst, len, &n);
		if (r != 1) {
			if (!retry(r, end)) goto failed;
			continue;
		}
		if (src) src += n;
		else dst += n;
		len -= n;
	}
	return true;
failed:
	timeout_ms = 0; /* no SSL_shutdown after a failed or incomplete TLS operation */
	peer_close();
	return false;
}

bool peer_send(const void *data, size_t len) { return transfer(data, NULL, len); }
bool peer_recv(void *data, size_t len)
{
	if (!have) return transfer(NULL, data, len);
	if (len < have) return false;
	size_t prefix = have;
	memcpy(data, ahead, prefix);
	have = 0;
	return transfer(NULL, (unsigned char *)data + prefix, len - prefix);
}

void peer_close(void)
{
	if (tls && timeout_ms) SSL_shutdown(tls); /* nonblocking, best effort */
	SSL_free(tls);
	if (sock >= 0) close(sock);
	tls = NULL;
	sock = -1;
	have = 0;
	timeout_ms = 0;
}

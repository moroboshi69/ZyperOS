/* SPDX-License-Identifier: GPL-3.0-only */
/* One TLS 1.3 connection. The lab pins certificates. The native broker
 * pairs by comparing the TLS channel binding on both handhelds. */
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
static bool native;

static int64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static bool ready(int fd, short events, int64_t end)
{
	struct pollfd p[] = { { fd, events, 0 }, { STDIN_FILENO, 0, 0 } };
	for (;;) {
		int64_t left = end - now_ms();
		if (left <= 0) return false;
		int n = poll(p, native ? 2 : 1, (int)left);
		if (n < 0 && errno == EINTR) continue;
		return n == 1 && (p[0].revents & events);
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

static SSL_CTX *context(void)
{
	SSL_CTX *ctx = SSL_CTX_new(TLS_method());
	if (!ctx) return NULL;
	SSL_CTX_set_session_cache_mode(ctx, SSL_SESS_CACHE_OFF);
	if (!SSL_CTX_set_min_proto_version(ctx, TLS1_3_VERSION) ||
	    !SSL_CTX_set_max_proto_version(ctx, TLS1_3_VERSION) ||
	    !SSL_CTX_set_num_tickets(ctx, 0) || !SSL_CTX_set_max_early_data(ctx, 0)) {
		SSL_CTX_free(ctx);
		return NULL;
	}
	return ctx;
}

static bool handshake(SSL_CTX *ctx, bool host)
{
	tls = SSL_new(ctx);
	if (!tls || !SSL_set_fd(tls, sock)) return false;
	if (host) SSL_set_accept_state(tls);
	else SSL_set_connect_state(tls);
	int64_t end = now_ms() + CONNECT_MS;
	for (;;) {
		ERR_clear_error();
		int r = SSL_do_handshake(tls);
		if (r == 1) return true;
		if (!retry(r, end)) return false;
	}
}

bool peer_open(bool host, const char *ip, unsigned port, const char *cert,
               const char *key, const char *peer_cert)
{
	if (tls || !cert || !key || !peer_cert || signal(SIGPIPE, SIG_IGN) == SIG_ERR) return false;
	bool ok = false;
	SSL_CTX *ctx = context();
	BIO *in = BIO_new_file(peer_cert, "r");
	X509 *pin = in ? PEM_read_bio_X509(in, NULL, NULL, NULL) : NULL;
	BIO_free(in);
	if (!ctx || !pin) goto done;
	SSL_CTX_set_default_passwd_cb(ctx, no_password);
	SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, NULL);
	if (!SSL_CTX_use_certificate_file(ctx, cert, SSL_FILETYPE_PEM) ||
	    !SSL_CTX_use_PrivateKey_file(ctx, key, SSL_FILETYPE_PEM) ||
	    !SSL_CTX_check_private_key(ctx) ||
	    !X509_STORE_add_cert(SSL_CTX_get_cert_store(ctx), pin) ||
	    !X509_VERIFY_PARAM_set_flags(SSL_CTX_get0_param(ctx), X509_V_FLAG_PARTIAL_CHAIN)) goto done;
	if (!connect_peer(host, ip, port) || !handshake(ctx, host)) goto done;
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
	native = false;
	have = 0;
	timeout_ms = 0;
}

/* A fresh server key in process memory. No trust store or working wall
 * clock on either handheld is required. Identity comes from comparing the
 * established channel below, not from a claim in the certificate. */
static bool identity(SSL_CTX *ctx)
{
	EVP_PKEY *key = EVP_PKEY_Q_keygen(NULL, NULL, "EC", "prime256v1");
	X509 *cert = X509_new();
	X509_NAME *name = X509_NAME_new();
	bool ok = key && cert && name && X509_set_version(cert, 2) &&
	          ASN1_INTEGER_set(X509_get_serialNumber(cert), 1) &&
	          X509_gmtime_adj(X509_getm_notBefore(cert), 0) &&
	          X509_gmtime_adj(X509_getm_notAfter(cert), 86400) &&
	          X509_set_pubkey(cert, key) &&
	          X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, (const unsigned char *)"ZyperNet", -1, -1, 0) &&
	          X509_set_subject_name(cert, name) && X509_set_issuer_name(cert, name) &&
	          X509_sign(cert, key, EVP_sha256()) > 0 &&
	          SSL_CTX_use_certificate(ctx, cert) && SSL_CTX_use_PrivateKey(ctx, key) &&
	          SSL_CTX_check_private_key(ctx);
	X509_NAME_free(name);
	X509_free(cert);
	EVP_PKEY_free(key);
	return ok;
}

bool peer_pair(bool host, int fd, bool (*confirm)(unsigned))
{
	static const char label[] = "EXPORTER-Channel-Binding"; /* RFC 9266 */
	uint8_t binding[32], accept, other;
	int one = 1;
	bool ok = false;
	if (tls || !confirm) { close(fd); return false; }
	sock = fd;
	native = true;
	SSL_CTX *ctx = context();
	if (!ctx || signal(SIGPIPE, SIG_IGN) == SIG_ERR || !setup_fd(sock) ||
	    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one) ||
	    (host && !identity(ctx)) || !handshake(ctx, host) ||
	    (!host && !SSL_get0_peer_certificate(tls)) ||
	    SSL_export_keying_material(tls, binding, sizeof binding, label, sizeof label - 1, NULL, 0, 1) != 1)
		goto done;
	timeout_ms = SETUP_MS;
	/* The number is display-only. Each side sends a yes or no on this
	 * channel. Never accept a number supplied by the other endpoint. */
	uint64_t code = 0;
	for (unsigned i = 0; i < 8; i++) code = (code << 8) | binding[i];
	accept = confirm((unsigned)(code % 100000000u)) ? 1 : 0;
	ok = peer_send(&accept, 1) && accept && peer_recv(&other, 1) && other == 1;
done:
	SSL_CTX_free(ctx);
	if (!ok) peer_close();
	return ok;
}

enum receive_result { FAILED, CLOSED, WAIT, DATA };

/* A TLS read can have a write to finish first. Retry that same read as
 * soon as the socket is writable, before polling for more input. */
static enum receive_result receive(void *buf, size_t len, size_t *n, int64_t end)
{
	while (now_ms() < end) {
		ERR_clear_error();
		int r = SSL_read_ex(tls, buf, len, n);
		if (r == 1) return DATA;
		int err = SSL_get_error(tls, r);
		if (err == SSL_ERROR_WANT_READ) return WAIT;
		if (err == SSL_ERROR_ZERO_RETURN) return CLOSED;
		if (err != SSL_ERROR_WANT_WRITE || !ready(sock, POLLOUT, end)) break;
	}
	timeout_ms = 0;
	return FAILED;
}

bool peer_wait_answer(bool pairing, int64_t end)
{
	if (!native || !tls) return false;
	for (;;) {
		unsigned char answer;
		size_t n;
		/* Drain already decrypted data before waiting. A peer that said
		 * yes first can still cancel: keep its byte for peer_recv, then
		 * watch for a close. No game data may precede local approval. */
		enum receive_result result = receive(&answer, 1, &n, end);
		if (result == DATA) {
			if (!pairing || have || answer != 1) break;
			ahead[have++] = answer;
			continue;
		}
		if (result != WAIT) break;
		struct pollfd p[] = { { STDIN_FILENO, POLLIN, 0 }, { sock, POLLIN, 0 } };
		int64_t left = end - now_ms();
		if (left <= 0) break;
		int ready_count = poll(p, 2, (int)left);
		if (ready_count < 0 && errno == EINTR) continue;
		if (ready_count <= 0 || (p[1].revents & (POLLHUP | POLLERR | POLLNVAL))) break;
		if (p[1].revents) continue;
		if (p[0].revents & POLLIN) return true;
		break;
	}
	peer_close();
	return false;
}

/* One local Diatom stream, no second network listener or protocol parser.
 * Each write is bounded. Missing inputs and frame deadlines are Diatom's;
 * a paused menu can be quiet. A lost launcher closes stdin. */
bool peer_relay(int local)
{
	unsigned char buf[8192];
	if (!native || !peer_play() || !setup_fd(local)) return false;
	for (;;) {
		struct pollfd fds[] = { { local, POLLIN, 0 }, { sock, POLLIN, 0 }, { STDIN_FILENO, POLLIN, 0 } };
		int pending = SSL_pending(tls);
		int r = poll(fds, 3, pending ? 0 : -1);
		if (r < 0 && errno == EINTR) continue;
		if (r < 0 || fds[2].revents) return false;
		if (fds[0].revents) {
			ssize_t n = read(local, buf, sizeof buf);
			if (n == 0) return true;
			if (n < 0 && errno != EAGAIN && errno != EINTR) return false;
			if (n > 0 && !peer_send(buf, (size_t)n)) return false;
		}
		if (pending || fds[1].revents) {
			size_t n = 0;
			enum receive_result result = receive(buf, sizeof buf, &n, now_ms() + PLAY_MS);
			if (result == WAIT) continue;
			if (result != DATA) return result == CLOSED;
			int64_t end = now_ms() + PLAY_MS;
			for (size_t off = 0; off < n;) {
				ssize_t sent = write(local, buf + off, n - off);
				if (sent > 0) off += (size_t)sent;
				else if (sent == 0 || (errno != EINTR && errno != EAGAIN) || !ready(local, POLLOUT, end)) return false;
			}
		}
	}
}

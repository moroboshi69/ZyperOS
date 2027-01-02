/* SPDX-License-Identifier: GPL-3.0-only */
/* See direct.h. */
#include "direct.h"

#ifdef ZS_SCTP
#include "../zystream/channel.h"
#include "../zystream/stun.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

enum { LINK_MTU = 1200, INBOX = 64, RECORD = ZN_DIRECT_TAKE, LAST_MS = 300,
       TURN = 32,       /* datagrams in one zn_direct_run: no flood holds the session's loop */
       CHECKS = 512 };  /* a browser makes two a second until it has its way, for 45 seconds (site/play/direct.js) */

typedef struct { uint16_t n; uint8_t op, body[RECORD]; } letter;
typedef struct { uint8_t id[12]; uint32_t ip; uint16_t port; } signed_check;

struct zn_direct {
	int fd, port;
	char key[33], ufrag[9];
	uint8_t print[32];
	SSL_CTX *ctx;
	SSL *ssl;
	BIO *in, *out;
	zs_channel *channel;
	struct sockaddr_in to;
	bool has_to, secure, was_open, failed, held;
	uint8_t random[32];     /* of the ClientHello that ssl began with */
	signed_check checks[CHECKS];
	unsigned checked;
	/* SCTP hands a message over inside its own call. They wait here for
	 * the session, which takes one at a time. */
	letter inbox[INBOX];
	unsigned head, waiting;
	int64_t now, heard;
};

/* The key says who the guest is, in each check and at the door. The certificate
 * is the browser's own making, and WebRTC asks for one. */
static int any_cert(int ok, X509_STORE_CTX *c) { (void)ok; (void)c; return 1; }

static void flush(zn_direct *d)
{
	uint8_t b[2048];
	int n;
	while ((n = BIO_read(d->out, b, sizeof b)) > 0)
		if (d->has_to) (void)sendto(d->fd, b, (size_t)n, 0, (struct sockaddr *)&d->to, sizeof d->to);
}

static bool output(void *ctx, const uint8_t *p, size_t n)
{
	zn_direct *d = ctx;
	if (SSL_write(d->ssl, p, (int)n) != (int)n) return false;
	flush(d);
	return true;
}

static bool input(void *ctx, const uint8_t *p, size_t n)
{
	zn_direct *d = ctx;
	if (n < 2 || n > RECORD + 1 || (p[0] != 1 && p[0] != 2) || d->waiting == INBOX) return false;
	letter *l = &d->inbox[(d->head + d->waiting++) % INBOX];
	l->op = p[0];
	l->n = (uint16_t)(n - 1);
	memcpy(l->body, p + 1, n - 1);
	return true;
}

static void forget(zn_direct *d)
{
	if (d->channel) channel_close(d->channel);
	if (d->secure && !SSL_get_shutdown(d->ssl)) {
		/* So that the page knows at once */
		SSL_shutdown(d->ssl);
		flush(d);
	}
	if (d->ssl) SSL_free(d->ssl);      /* its BIOs with it */
	d->channel = NULL;
	d->ssl = NULL;
	d->secure = false;
	d->head = d->waiting = 0;
}

static bool begin(zn_direct *d)
{
	forget(d);
	d->ssl = SSL_new(d->ctx);
	d->in = BIO_new(BIO_s_mem());
	d->out = BIO_new(BIO_s_mem());
	if (!d->ssl || !d->in || !d->out) {
		BIO_free(d->in);
		BIO_free(d->out);
		SSL_free(d->ssl);
		d->ssl = NULL;
		return false;
	}
	BIO_set_mem_eof_return(d->in, -1);
	BIO_set_mem_eof_return(d->out, -1);
	SSL_set_bio(d->ssl, d->in, d->out);
	SSL_set_verify(d->ssl, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, any_cert);
	SSL_set_options(d->ssl, SSL_OP_NO_QUERY_MTU | SSL_OP_NO_RENEGOTIATION);
	DTLS_set_link_mtu(d->ssl, LINK_MTU);
	SSL_set_accept_state(d->ssl);
	return true;
}

/* The random of a ClientHello (RFC 6347, 4.2.2), in its first part where a
 * long one comes in parts, and NULL for every other packet. Each page has its
 * own, and a packet that is sent again has the same. */
static const uint8_t *hello(const uint8_t *p, size_t n)
{
	const bool first = n >= 59 && p[0] == 22 && !p[3] && !p[4] && p[13] == 1 && !p[19] && !p[20] && !p[21];
	return first ? p + 27 : NULL;
}

static void dtls(zn_direct *d, const uint8_t *p, size_t n)
{
	/* Another page than the one before, which may have gone in the middle
	 * of its handshake: it starts over, unless a guest has the place. */
	const uint8_t *random = hello(p, n);
	if (random && (!d->ssl || memcmp(random, d->random, sizeof d->random))) {
		if (d->held || !begin(d)) return;
		memcpy(d->random, random, sizeof d->random);
	}
	if (!d->ssl || BIO_ctrl_pending(d->in) > 8192) return;
	BIO_write(d->in, p, (int)n);
	ERR_clear_error();
	if (!d->secure) {
		const int r = SSL_do_handshake(d->ssl);
		flush(d);
		if (r == 1) {
			d->secure = true;
			d->channel = channel_open(d, output, input, RECORD + 1);
			if (!d->channel) forget(d);
		} else if (SSL_get_error(d->ssl, r) != SSL_ERROR_WANT_READ) forget(d);
		return;
	}
	uint8_t x[4096];
	int got;
	while ((got = SSL_read(d->ssl, x, sizeof x)) > 0)
		if (!channel_input(d->channel, x, (size_t)got)) break;
	if (got > 0 || SSL_get_shutdown(d->ssl) || SSL_get_error(d->ssl, got) != SSL_ERROR_WANT_READ) {
		d->failed = d->was_open;
		forget(d);
	} else flush(d);
}

/* One datagram brings a few messages at most. Leave the rest in the socket
 * until the session has taken those that wait. */
static bool full(const zn_direct *d) { return d->waiting > INBOX / 2; }

/* A check is signed, but not with the address that it comes from, and who is
 * on the same network can hear it and send it again. Its ID is made for one
 * check on one way (RFC 8445), so a second one from another address is not the
 * phone's: a phone with a new address makes a new check. The same one from the
 * same address is the phone's, as our answer can be lost, and it changes
 * nothing. 1 for a new one, 0 for one again, -1 for somebody else's. */
static int checked(zn_direct *d, const uint8_t id[12], const struct sockaddr_in *from)
{
	for (unsigned i = 0; i < CHECKS && i < d->checked; i++) {
		const signed_check *c = &d->checks[i];
		if (!memcmp(c->id, id, sizeof c->id))
			return c->ip == from->sin_addr.s_addr && c->port == from->sin_port ? 0 : -1;
	}
	signed_check *c = &d->checks[d->checked++ % CHECKS];
	memcpy(c->id, id, sizeof c->id);
	c->ip = from->sin_addr.s_addr;
	c->port = from->sin_port;
	return 1;
}

static bool datagram(zn_direct *d)
{
	uint8_t b[2048], answer[STUN_OUT];
	struct sockaddr_in from;
	socklen_t fl = sizeof from;
	if (full(d)) return false;
	const ssize_t n = recvfrom(d->fd, b, sizeof b, 0, (struct sockaddr *)&from, &fl);
	if (n < 0) return errno == EINTR;
	if (n < 2) return true;
	const bool same = d->has_to && d->to.sin_addr.s_addr == from.sin_addr.s_addr && d->to.sin_port == from.sin_port;
	if (stun_is(b, (size_t)n)) {
		stun_addr a = { .port = ntohs(from.sin_port) };
		bool use;
		memcpy(a.ip, &from.sin_addr.s_addr, 4);
		if (!same && d->held) return true;
		if (stun_answer(b, (size_t)n, d->ufrag, d->key, &a, answer, &use) != STUN_OUT) return true;
		const int fresh = checked(d, b + 8, &from);
		if (fresh < 0) return true;
		if (fresh && (!d->has_to || use)) { d->to = from; d->has_to = true; }
		if (fresh) d->heard = d->now;
		(void)sendto(d->fd, answer, STUN_OUT, 0, (struct sockaddr *)&from, sizeof from);
		return true;
	}
	if (same && b[0] >= 20 && b[0] < 64) dtls(d, b, (size_t)n);
	return true;
}

static bool certificate(zn_direct *d)
{
	EVP_PKEY *k = EVP_EC_gen("P-256");
	X509 *x = X509_new();
	X509_NAME *name = X509_NAME_new();
	unsigned n = 0;
	uint8_t md[EVP_MAX_MD_SIZE];
	bool ok = k && x && name && ASN1_INTEGER_set(X509_get_serialNumber(x), 1) &&
	          X509_gmtime_adj(X509_getm_notBefore(x), -86400) && X509_gmtime_adj(X509_getm_notAfter(x), 86400 * 30) &&
	          X509_set_pubkey(x, k) &&
	          X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, (const uint8_t *)"zyperos", -1, -1, 0) &&
	          X509_set_subject_name(x, name) && X509_set_issuer_name(x, name) &&
	          X509_sign(x, k, EVP_sha256()) && X509_digest(x, EVP_sha256(), md, &n) && n == 32;
	if (ok) {
		memcpy(d->print, md, 32);
		d->ctx = SSL_CTX_new(DTLS_server_method());
		if (d->ctx) SSL_CTX_set_max_cert_list(d->ctx, 8192);
		ok = d->ctx && SSL_CTX_use_certificate(d->ctx, x) == 1 && SSL_CTX_use_PrivateKey(d->ctx, k) == 1;
	}
	X509_NAME_free(name);
	X509_free(x);
	EVP_PKEY_free(k);
	return ok;
}

zn_direct *zn_direct_open(struct in_addr own, int port, const char *key)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr = own, .sin_port = htons((uint16_t)port) };
	socklen_t n = sizeof a;
	zn_direct *d = calloc(1, sizeof *d);
	if (!d) return NULL;
	d->fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (strlen(key) != 32 || d->fd < 0 || fcntl(d->fd, F_SETFD, FD_CLOEXEC) || fcntl(d->fd, F_SETFL, O_NONBLOCK) ||
	    bind(d->fd, (struct sockaddr *)&a, sizeof a) || getsockname(d->fd, (struct sockaddr *)&a, &n) ||
	    !certificate(d)) {
		zn_direct_close(d);
		return NULL;
	}
	d->port = ntohs(a.sin_port);
	memcpy(d->key, key, 33);
	/* The name is no secret: eight digits of our certificate's sum. */
	static const char digits[] = "0123456789abcdef";
	for (int i = 0; i < 8; i++) d->ufrag[i] = digits[d->print[i / 2] >> (i & 1 ? 0 : 4) & 15];
	return d;
}

void zn_direct_close(zn_direct *d)
{
	if (!d) return;
	forget(d);
	SSL_CTX_free(d->ctx);
	if (d->fd >= 0) close(d->fd);
	OPENSSL_cleanse(d, sizeof *d);
	free(d);
}

int zn_direct_fd(const zn_direct *d) { return d ? d->fd : -1; }
short zn_direct_events(const zn_direct *d) { return d && !full(d) ? POLLIN : 0; }
unsigned zn_direct_waiting(const zn_direct *d) { return d ? d->waiting : 0; }
int64_t zn_direct_heard(const zn_direct *d) { return d->heard; }
struct in_addr zn_direct_guest(const zn_direct *d) { return d->has_to ? d->to.sin_addr : (struct in_addr){ 0 }; }
int zn_direct_port(const zn_direct *d) { return d->port; }
const uint8_t *zn_direct_print(const zn_direct *d) { return d->print; }

void zn_direct_run(zn_direct *d, int64_t now)
{
	d->now = now;
	for (int i = 0; i < TURN && datagram(d); i++) {}
	channel_tick(now);
	if (d->ssl && !d->secure) {
		const int again = DTLSv1_handle_timeout(d->ssl);
		if (again > 0) flush(d);
		else if (again < 0) forget(d);      /* its last try */
	}
	if (d->channel && channel_ready(d->channel)) d->was_open = true;
	if (d->channel && channel_failed(d->channel)) {
		d->failed = d->was_open;
		forget(d);
	}
}

/* SCTP's own clock has steps of 10 ms. */
int zn_direct_wait(const zn_direct *d) { return d && d->ssl ? 10 : 250; }
bool zn_direct_ready(const zn_direct *d) { return d->channel && channel_ready(d->channel); }
bool zn_direct_failed(const zn_direct *d) { return d->failed; }
void zn_direct_hold(zn_direct *d) { d->held = true; }

void zn_direct_again(zn_direct *d)
{
	forget(d);
	d->has_to = d->was_open = d->failed = d->held = false;
}

int zn_direct_recv(zn_direct *d, unsigned *op, uint8_t *body, size_t cap, size_t *n)
{
	if (!d->waiting) return d->failed ? -1 : 0;
	const letter *l = &d->inbox[d->head];
	if (l->n > cap) return -1;
	*op = l->op;
	*n = l->n;
	memcpy(body, l->body, l->n);
	d->head = (d->head + 1) % INBOX;
	d->waiting--;
	return 1;
}

int zn_direct_send(zn_direct *d, unsigned op, const void *body, size_t n)
{
	uint8_t m[1 + ZN_DIRECT_BODY];
	if (d->failed || !n || n > ZN_DIRECT_BODY) return -1;
	if (!zn_direct_ready(d)) return 0;
	m[0] = (uint8_t)op;
	memcpy(m + 1, body, n);
	return channel_send(d->channel, m, n + 1);
}

static int64_t clock_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void zn_direct_last(zn_direct *d, const char *words, size_t n)
{
	const int64_t until = clock_ms() + LAST_MS;
	if (zn_direct_send(d, 1, words, n) != 1) return;
	while (channel_unsent(d->channel) && clock_ms() < until) {
		struct pollfd p = { d->fd, POLLIN, 0 };
		(void)poll(&p, 1, 10);
		d->waiting = 0;
		zn_direct_run(d, clock_ms());
	}
}

#else
zn_direct *zn_direct_open(struct in_addr own, int port, const char *key) { (void)own; (void)port; (void)key; return NULL; }
void zn_direct_close(zn_direct *d) { (void)d; }
int zn_direct_fd(const zn_direct *d) { (void)d; return -1; }
short zn_direct_events(const zn_direct *d) { (void)d; return 0; }
unsigned zn_direct_waiting(const zn_direct *d) { (void)d; return 0; }
int zn_direct_port(const zn_direct *d) { (void)d; return 0; }
const uint8_t *zn_direct_print(const zn_direct *d) { (void)d; return NULL; }
void zn_direct_run(zn_direct *d, int64_t now) { (void)d; (void)now; }
int zn_direct_wait(const zn_direct *d) { (void)d; return 250; }
int64_t zn_direct_heard(const zn_direct *d) { (void)d; return 0; }
struct in_addr zn_direct_guest(const zn_direct *d) { (void)d; return (struct in_addr){ 0 }; }
bool zn_direct_ready(const zn_direct *d) { (void)d; return false; }
bool zn_direct_failed(const zn_direct *d) { (void)d; return false; }
void zn_direct_again(zn_direct *d) { (void)d; }
void zn_direct_hold(zn_direct *d) { (void)d; }
int zn_direct_recv(zn_direct *d, unsigned *op, uint8_t *body, size_t cap, size_t *n)
{
	(void)d; (void)op; (void)body; (void)cap; (void)n;
	return -1;
}
int zn_direct_send(zn_direct *d, unsigned op, const void *body, size_t n) { (void)d; (void)op; (void)body; (void)n; return -1; }
void zn_direct_last(zn_direct *d, const char *words, size_t n) { (void)d; (void)words; (void)n; }
#endif

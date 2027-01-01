/* SPDX-License-Identifier: GPL-3.0-only */
/* The DS guest's data channel against phones that leave, come back and lie
 * (src/zypernet/direct.c), over loopback. The guest here is a browser's own
 * order: a signed check, the DTLS handshake, then the channel. */
#include "../../src/zypernet/direct.c"

#include <openssl/rand.h>
#include <stdio.h>

#ifndef ZS_SCTP
#error This test needs the real channel and usrsctp.
#endif

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "direct:%d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define KEY "00112233445566778899aabbccddeeff"
enum { SOON = 20, LONG = 3000 };   /* ms: for what must not come, and the most for what must */

typedef struct {
	int fd;
	SSL *ssl;
	BIO *in, *out;
	zs_channel *channel;
	bool secure, over;
	uint8_t first[2048];   /* its ClientHello */
	size_t first_n;
} phone;

static SSL_CTX *phones;
static zn_direct *d;

static void leave(phone *p)
{
	uint8_t b[2048];
	int n;
	while ((n = BIO_read(p->out, b, sizeof b)) > 0) {
		if (!p->first_n) memcpy(p->first, b, p->first_n = (size_t)n);
		(void)send(p->fd, b, (size_t)n, 0);
	}
}

static bool put(void *ctx, const uint8_t *b, size_t n)
{
	phone *p = ctx;
	if (SSL_write(p->ssl, b, (int)n) != (int)n) return false;
	leave(p);
	return true;
}

static bool got(void *ctx, const uint8_t *b, size_t n) { (void)ctx; (void)b; (void)n; return true; }

static phone *arrive(void)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)zn_direct_port(d)),
	                         .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	phone *p = calloc(1, sizeof *p);
	CHECK(p && (p->fd = socket(AF_INET, SOCK_DGRAM, 0)) >= 0);
	CHECK(!connect(p->fd, (struct sockaddr *)&a, sizeof a) && !fcntl(p->fd, F_SETFL, O_NONBLOCK));
	p->ssl = SSL_new(phones);
	p->in = BIO_new(BIO_s_mem());
	p->out = BIO_new(BIO_s_mem());
	CHECK(p->ssl && p->in && p->out);
	BIO_set_mem_eof_return(p->in, -1);
	BIO_set_mem_eof_return(p->out, -1);
	SSL_set_bio(p->ssl, p->in, p->out);
	SSL_set_options(p->ssl, SSL_OP_NO_QUERY_MTU);
	DTLS_set_link_mtu(p->ssl, LINK_MTU);
	SSL_set_connect_state(p->ssl);
	return p;
}

static void gone(phone *p)
{
	if (p->channel) channel_close(p->channel);
	SSL_free(p->ssl);
	close(p->fd);
	free(p);
}

/* A browser's connectivity check (RFC 8445), signed, with USE-CANDIDATE */
static size_t check(uint8_t *m)
{
	uint8_t *p = m + 20;
	const size_t user = strlen(d->ufrag) + 2;
	memset(m, 0, 128);
	m[1] = 1;
	memcpy(m + 4, "\x21\x12\xa4\x42", 4);
	CHECK(RAND_bytes(m + 8, 12) == 1);
	p[1] = 6;
	p[3] = (uint8_t)user;
	memcpy(p + 4, d->ufrag, user - 2);
	memcpy(p + 4 + user - 2, ":x", 2);
	p += 4 + ((user + 3) & ~(size_t)3);
	p[1] = 0x25;
	p += 4;
	const size_t at = (size_t)(p - m);
	m[3] = (uint8_t)(at + 24 - 20);
	p[1] = 8;
	p[3] = 20;
	CHECK(zs_hmac_sha1(KEY, 32, m, at, p + 4));
	return at + 24;
}

static void run(int ms)
{
	const int64_t end = clock_ms() + ms;
	do {
		zn_direct_run(d, clock_ms());
		usleep(500);
	} while (clock_ms() < end);
}

/* Whether our answer to that check is there */
static bool answered(phone *p, const uint8_t *m)
{
	uint8_t b[2048];
	ssize_t n;
	while ((n = recv(p->fd, b, sizeof b, 0)) > 0)
		if (n == STUN_OUT && b[0] == 1 && !memcmp(b + 8, m + 8, 12)) return true;
	return false;
}

static void finish(phone *p)
{
	ERR_clear_error();
	const int r = SSL_do_handshake(p->ssl);
	leave(p);
	if (r == 1) {
		p->secure = true;
		CHECK((p->channel = channel_open(p, put, got, RECORD + 1)));
	} else if (SSL_get_error(p->ssl, r) != SSL_ERROR_WANT_READ) p->over = true;
}

static void step(phone *p)
{
	uint8_t b[2048], x[4096];
	ssize_t n;
	if (!p->secure && !p->over) finish(p);
	while ((n = recv(p->fd, b, sizeof b, 0)) > 0) {
		if (b[0] < 20) continue;
		BIO_write(p->in, b, (int)n);
		if (!p->secure) { if (!p->over) finish(p); continue; }
		int k;
		while ((k = SSL_read(p->ssl, x, sizeof x)) > 0) CHECK(channel_input(p->channel, x, (size_t)k));
		if (SSL_get_shutdown(p->ssl)) p->over = true;
		else leave(p);
	}
}

static bool up(const phone *p) { return p->channel && channel_ready(p->channel) && zn_direct_ready(d); }

static bool joins(phone *p, int ms)
{
	const int64_t end = clock_ms() + ms;
	int64_t next = 0;
	while (!up(p) && !p->over && clock_ms() < end) {
		uint8_t m[128];
		if (clock_ms() >= next) {
			(void)send(p->fd, m, check(m), 0);
			next = clock_ms() + 500;
		}
		zn_direct_run(d, clock_ms());
		step(p);
		usleep(500);
	}
	return up(p);
}

/* What a phone sent is answered, however late a busy computer brings it */
static bool reached(phone *p, const uint8_t *m)
{
	const int64_t end = clock_ms() + LONG;
	bool yes = false;
	while (!(yes = answered(p, m)) && clock_ms() < end) run(1);
	return yes;
}

/* Its first check and its ClientHello are with us, and no more */
static void begins(phone *p)
{
	uint8_t m[128];
	(void)send(p->fd, m, check(m), 0);
	CHECK(reached(p, m));
	finish(p);
	for (const int64_t end = clock_ms() + LONG; !d->ssl && clock_ms() < end;) run(1);
	CHECK(p->first_n && d->ssl && !d->secure);
}

/* A page that goes in the middle of its handshake, as on a phone that joins
 * the hotspot again, leaves the way free for the next one. */
static void left_halfway(void)
{
	phone *a = arrive(), *b = arrive();
	begins(a);
	gone(a);
	CHECK(joins(b, LONG));
	gone(b);
	zn_direct_again(d);
}

/* The same ClientHello twice is one guest whose packet came twice, before the
 * handshake is over and after it. Another one is a page that was opened again,
 * until a guest has the place. */
static void hello_again(void)
{
	phone *a = arrive(), *b = arrive();
	begins(a);
	SSL *first = d->ssl;
	(void)send(a->fd, a->first, a->first_n, 0);
	CHECK(joins(a, LONG) && d->ssl == first);
	(void)send(a->fd, a->first, a->first_n, 0);
	run(SOON);
	CHECK(up(a) && d->ssl == first);
	zn_direct_hold(d);
	finish(b);
	(void)send(a->fd, b->first, b->first_n, 0);     /* as from the guest's own address */
	run(SOON);
	CHECK(up(a) && d->ssl == first);
	zn_direct_again(d);
	gone(a);
	gone(b);
	b = arrive();
	CHECK(joins(b, LONG));
	a = arrive();
	CHECK(joins(a, LONG));
	gone(a);
	gone(b);
	zn_direct_again(d);
}

static unsigned quick(SSL *s, unsigned us) { (void)s; (void)us; return 1000; }

/* OpenSSL gives a handshake up after its last try. So do we. */
static void no_more_tries(void)
{
	phone *a = arrive(), *b = arrive();
	begins(a);
	DTLS_set_timer_cb(d->ssl, quick);
	const int64_t end = clock_ms() + LONG;
	while (d->ssl && clock_ms() < end) run(SOON);
	CHECK(!d->ssl);
	CHECK(joins(b, LONG));
	gone(a);
	gone(b);
	zn_direct_again(d);
}

/* Who hears a check on the air can send it again, and has no key. It gets no
 * answer and not the way. */
static void heard_on_the_air(void)
{
	phone *a = arrive(), *b = arrive();
	uint8_t m[128], other[128];
	const size_t n = check(m);
	(void)send(a->fd, m, n, 0);
	CHECK(reached(a, m));
	const struct sockaddr_in way = d->to;
	(void)send(b->fd, m, n, 0);
	run(SOON);
	CHECK(!answered(b, m) && d->to.sin_port == way.sin_port);
	finish(b);
	run(SOON);
	CHECK(!d->ssl);
	/* Our answer was lost: the phone sends the same check once more. */
	(void)send(a->fd, m, n, 0);
	CHECK(reached(a, m));
	/* As many checks as a phone makes while we wait do not push it out. */
	for (int i = 0; i < CHECKS - 2; i++) {
		(void)send(a->fd, other, check(other), 0);
		zn_direct_run(d, clock_ms());
	}
	(void)send(b->fd, m, n, 0);
	run(SOON);
	CHECK(!answered(b, m) && d->to.sin_port == way.sin_port);
	/* A phone with a new address has the key: its checks are new ones. */
	(void)send(b->fd, other, check(other), 0);
	CHECK(reached(b, other) && d->to.sin_port != way.sin_port);
	/* And no old one from the address before takes the way back. */
	(void)send(a->fd, m, n, 0);
	run(SOON);
	CHECK(d->to.sin_port != way.sin_port);
	CHECK(joins(b, LONG));
	gone(a);
	gone(b);
	zn_direct_again(d);
}

/* Somebody fills the socket: each turn takes its share and comes back. */
static void flood(void)
{
	phone *a = arrive(), *b = arrive();
	uint8_t m[128];
	unsigned turns = 0;
	struct pollfd in = { d->fd, POLLIN, 0 }, back = { a->fd, POLLIN, 0 };
	for (int i = 0; i < 3 * TURN; i++) CHECK(send(b->fd, "junk", 4, 0) == 4);
	(void)send(a->fd, m, check(m), 0);
	/* More turns where the packets come late, never fewer. */
	for (; !poll(&back, 1, 0) && poll(&in, 1, LONG) == 1; turns++) zn_direct_run(d, clock_ms());
	CHECK(turns >= 4 && answered(a, m));
	gone(a);
	gone(b);
	zn_direct_again(d);
}

int main(void)
{
	static zn_direct own;
	CHECK(certificate(&own) && (phones = SSL_CTX_new(DTLS_client_method())));
	CHECK(SSL_CTX_use_certificate(phones, SSL_CTX_get0_certificate(own.ctx)) == 1 &&
	      SSL_CTX_use_PrivateKey(phones, SSL_CTX_get0_privatekey(own.ctx)) == 1);
	CHECK((d = zn_direct_open((struct in_addr){ htonl(INADDR_LOOPBACK) }, 0, KEY)));
	left_halfway();
	hello_again();
	no_more_tries();
	heard_on_the_air();
	flood();
	zn_direct_close(d);
	SSL_CTX_free(phones);
	SSL_CTX_free(own.ctx);
	puts("zypernet data channel: ok");
	return 0;
}

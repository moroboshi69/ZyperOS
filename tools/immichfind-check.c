/* SPDX-License-Identifier: GPL-3.0-only */
/* The search for Immich's server among the devices of a private network
 * (src/immichfind.c), each a stand-in on this computer's loopback with its own
 * pace: at once, after 1, 3, 6 and 10 s, one that never answers, one that is
 * not Immich, one whose address comes only later, and a network that is still
 * on its way up. All at the same time, so it takes as long as the longest. */
#include "../src/immichfind.h"

#include "../src/monoclock.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define NET 0x64656600u          /* 100.101.102.0 */
#define PONG "{\"res\":\"pong\"}"

static int fails;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

#define CHECK(c, ...) do { if (!(c)) { pthread_mutex_lock(&mu); fails++; printf("  FAIL " __VA_ARGS__); printf("\n"); pthread_mutex_unlock(&mu); } } while (0)

/* One device: how long it takes to answer, -1 for never, and with what. SHUT:
 * nothing listens at the port, as where the server has another */
#define SHUT -2
/* At once, with the security headers of Immich 4, which are on by themselves:
 * over 1 KB before the greeting, here in two pieces */
#define LONG -3
typedef struct {
	unsigned ip;
	int ms;
	const char *body;
	int at_ms;             /* its address is known only from here on */
	int fd, port;
	atomic_int asked;
} device;

static device D[] = {
	{ NET | 1, 0, PONG, 0, -1, 0, 0 }, { NET | 2, 1000, PONG, 0, -1, 0, 0 }, { NET | 3, 3000, PONG, 0, -1, 0, 0 },
	{ NET | 4, 6000, PONG, 0, -1, 0, 0 }, { NET | 5, 10000, PONG, 0, -1, 0, 0 }, { NET | 6, -1, PONG, 0, -1, 0, 0 },
	{ NET | 7, 0, "{\"res\":\"hello\"}", 0, -1, 0, 0 }, { NET | 8, 0, PONG, 2000, -1, 0, 0 },
	{ NET | 9, SHUT, PONG, 0, -1, 0, 0 }, { NET | 10, LONG, PONG, 0, -1, 0, 0 },
};
#define ND ((int)(sizeof D / sizeof *D))

static void *serve(void *arg)
{
	device *d = arg;

	for (;;) {
		char in[512], out[6000];
		int c = accept(d->fd, NULL, NULL);

		if (c < 0) return NULL;
		atomic_fetch_add(&d->asked, 1);
		if (d->ms < 0 && d->ms != LONG) continue;
		if (d->ms > 0) usleep((useconds_t)d->ms * 1000);
		if (recv(c, in, sizeof in, 0) > 0) {
			const int n = snprintf(out, sizeof out, "HTTP/1.1 200 OK\r\n%s%0*d%sContent-Type: application/json\r\nContent-Length: %zu\r\n\r\n%s",
			                       d->ms == LONG ? "Content-Security-Policy: {" : "X-A: ", d->ms == LONG ? 5000 : 1, 0, "\r\n", strlen(d->body), d->body);
			const int first = d->ms == LONG ? 1100 : 0;

			send(c, out, (size_t)first, 0);
			if (first) usleep(100000);
			send(c, out + first, (size_t)(n - first), 0);
		}
		close(c);
	}
}

static int dial(int fd, unsigned ip)
{
	struct sockaddr_in to = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };

	for (int i = 0; i < ND; i++)
		if (D[i].ip == ip) {
			to.sin_port = htons((unsigned short)D[i].port);
			return connect(fd, (struct sockaddr *)&to, sizeof to);
		}
	return -1;
}

/* A search: which devices there are, and when the network is up */
typedef struct {
	const char *name;
	unsigned mask;
	int up_ms;             /* -1: no private network */
	int stop_ms;           /* 0: never */
	unsigned want;
	int least, most;       /* how long it may take */
	immf_count is;
	long t0, end, seen[ND];
	unsigned got;
	int nasked;
} look;

static _Thread_local look *L;

static bool devices(unsigned *ip, int max, int *n, int *known, bool *settled)
{
	const long t = now_ms() - L->t0;

	*n = *known = 0;
	if (L->up_ms < 0) return false;
	*settled = t >= L->up_ms;
	if (!*settled) return true;
	for (int i = 0; i < ND && *n < max; i++) {
		if (!(L->mask >> i & 1)) continue;
		++*known;
		if (t >= D[i].at_ms) ip[(*n)++] = D[i].ip;
	}
	return true;
}

static bool carries(const char *host) { return !strncmp(host, "100.101.102.", 12) && now_ms() - L->t0 >= L->up_ms; }
static bool nothing(const char *host) { (void)host; return false; }

static void found(void *ctx, unsigned ip)
{
	look *l = ctx;

	for (int i = 0; i < ND; i++)
		if (D[i].ip == ip) {
			CHECK(!(l->got >> i & 1), "%s: device %d found twice", l->name, i + 1);
			l->got |= 1u << i;
			l->seen[i] = now_ms() - l->t0;
		}
}

static bool stop(void *ctx) { const look *l = ctx; return l->stop_ms && now_ms() - l->t0 >= l->stop_ms; }

static void *run(void *arg)
{
	/* The handheld's own address there, which is no home's */
	static const unsigned own[] = { NET | 200 };

	L = arg;
	L->t0 = now_ms();
	immf_look(&(immf_where){ own, 1, devices, strcmp(L->name, "nothing carried") ? carries : nothing, dial }, 2283, found, stop, L, &L->is);
	L->end = now_ms() - L->t0;
	return NULL;
}

int main(void)
{
	static look T[] = {
		{ .name = "one at once", .mask = 1, .want = 1, .most = 1500, .is = { 0 } },
		{ .name = "late ones", .mask = 0x1e, .want = 0x1e, .least = 9000, .most = 12000 },
		{ .name = "at once beside a late one", .mask = 0x11, .want = 0x11, .least = 9000, .most = 12000 },
		{ .name = "one that never answers", .mask = 0x21, .want = 1, .least = 11000, .most = 13500 },
		{ .name = "not Immich", .mask = 0x40, .want = 0, .most = 1500 },
		{ .name = "Immich 4's long headers", .mask = 0x200, .want = 0x200, .most = 1500 },
		{ .name = "a server on another port", .mask = 0x100, .want = 0, .most = 1500 },
		{ .name = "an address that comes later", .mask = 0x80, .want = 0x80, .least = 1900, .most = 4000 },
		{ .name = "a network on its way up", .mask = 1, .up_ms = 4000, .want = 1, .least = 3900, .most = 6000 },
		{ .name = "no private network", .mask = 1, .up_ms = -1, .want = 0, .most = 500 },
		{ .name = "nothing carried", .mask = 1, .want = 0, .least = 11000, .most = 13500 },
		{ .name = "stopped", .mask = 0x20, .stop_ms = 700, .want = 0, .least = 600, .most = 1500 },
	};
	pthread_t th[sizeof T / sizeof *T], sv;

	signal(SIGPIPE, SIG_IGN);
	for (int i = 0; i < ND; i++) {
		struct sockaddr_in at = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
		socklen_t l = sizeof at;

		D[i].fd = socket(AF_INET, SOCK_STREAM, 0);
		if (bind(D[i].fd, (struct sockaddr *)&at, sizeof at) || listen(D[i].fd, 16) || getsockname(D[i].fd, (struct sockaddr *)&at, &l)) {
			printf("immichfind: no loopback to listen on\n");
			return 1;
		}
		D[i].port = ntohs(at.sin_port);
		if (D[i].ms == SHUT) close(D[i].fd);
		/* Three for each, as three searches ask at the same time */
		for (int k = 0; k < 3 && D[i].ms != SHUT; k++) { pthread_create(&sv, NULL, serve, &D[i]); pthread_detach(sv); }
	}
	for (size_t i = 0; i < sizeof T / sizeof *T; i++) pthread_create(&th[i], NULL, run, &T[i]);
	for (size_t i = 0; i < sizeof T / sizeof *T; i++) pthread_join(th[i], NULL);
	for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
		const look *l = &T[i];
		const int n = __builtin_popcount(l->mask);

		CHECK(l->got == l->want, "%s: found %02x, not %02x, in %ld ms", l->name, l->got, l->want, l->end);
		CHECK(l->end >= l->least && l->end <= l->most, "%s: it took %ld ms, not %d to %d", l->name, l->end, l->least, l->most);
		if (l->up_ms < 0) { CHECK(!l->is.on && !l->is.known, "%s: said to be on", l->name); continue; }
		CHECK(l->is.on && l->is.known == n && l->is.inside.greeted == __builtin_popcount(l->want), "%s: the log would say %d known, %d greeted", l->name, l->is.known, l->is.inside.greeted);
		const immf_asks in = l->is.inside;
		const int shut = l->mask >> 8 & 1;

		CHECK(in.asked == (strcmp(l->name, "nothing carried") ? n : 0) && in.refused == shut && in.connected == in.asked - shut,
		      "%s: and %d asked, %d refused, %d connected", l->name, in.asked, in.refused, in.connected);
	}
	/* What it found is told as it comes, not at the end */
	CHECK(T[2].seen[0] < 1500, "the one that answers at once is told after %ld ms", T[2].seen[0]);
	printf(fails ? "immichfind: %d FAILED\n" : "immichfind: ok\n", fails);
	return fails != 0;
}

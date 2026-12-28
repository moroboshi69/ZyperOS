/* SPDX-License-Identifier: GPL-3.0-only */
/* Immich's server on this network. See src/immichfind.h. */
#include "immichfind.h"

#include "immich.h"
#include "meshrule.h"
#include "monoclock.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#define NETS 2
/* The most that is read of an answer. The greeting is short, but the headers
 * before it are not: Immich 4 sends over 1 KB of them (its security headers,
 * on by themselves), and a proxy adds its own. */
#define ANSWER 16384
#define ASKS (NETS * 254 + IMMF_DEVICES)

/* One address being asked */
typedef struct {
	unsigned ip;
	bool inside;           /* a device of the private network */
	int fd;                /* -1: not asked yet, or done with */
	bool said;             /* the GET went out */
	char *in;              /* its answer so far, from its first bytes to done */
	int n;
} ask;

static void done(ask *a)
{
	if (a->fd >= 0) close(a->fd);
	a->fd = -1;
	free(a->in);
	a->in = NULL;
}

/* An address that a private network gives (100.64.0.0/10) */
static bool private_ip(unsigned ip) { return ip >> 22 == 0x64400000u >> 22; }

/* May leave by the private network's interface, and by no other */
static bool bind_inside(int fd)
{
#ifdef SO_BINDTODEVICE
	return setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, MESH_IF, sizeof MESH_IF) == 0;
#else
	(void)fd;
	return false;
#endif
}

static void begin(ask *a, int port, const immf_where *w, immf_asks *c)
{
	struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons((unsigned short)port), .sin_addr.s_addr = htonl(a->ip) };
	int r;

	if ((a->fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) return;
	fcntl(a->fd, F_SETFD, FD_CLOEXEC);
	fcntl(a->fd, F_SETFL, O_NONBLOCK);
	if (a->inside && w->dial) r = w->dial(a->fd, a->ip);
	else if (a->inside && !bind_inside(a->fd)) { done(a); return; }
	else r = connect(a->fd, (struct sockaddr *)&to, sizeof to);
	c->asked++;
	if (r != 0 && errno != EINPROGRESS) {
		c->refused += errno == ECONNREFUSED;
		done(a);
	}
}

/* The body of a whole answer that is Immich's greeting */
static bool greets(const ask *a)
{
	const char *body = strstr(a->in, "\r\n\r\n");

	return !strncmp(a->in, "HTTP/1.", 7) && !strncmp(a->in + 8, " 200", 4) && body && (body = strchr(body, '{')) &&
	       imm_ping_read(body, a->n - (long)(body - a->in));
}

/* It can be written to, or read from: the GET, then the answer. True when
 * it is Immich. */
static bool step(ask *a, int port, immf_asks *c)
{
	char q[200], ip[INET_ADDRSTRLEN];
	struct in_addr in = { .s_addr = htonl(a->ip) };
	ssize_t r;
	int n;

	if (!a->said) {
		int err = 0;
		socklen_t l = sizeof err;

		if (getsockopt(a->fd, SOL_SOCKET, SO_ERROR, &err, &l) != 0 || err) { c->refused += err == ECONNREFUSED; done(a); return false; }
		c->connected++;
		inet_ntop(AF_INET, &in, ip, sizeof ip);
		n = snprintf(q, sizeof q, "GET /api/server/ping HTTP/1.1\r\nHost: %s:%d\r\nAccept: application/json\r\nConnection: close\r\n\r\n", ip, port);
		if (send(a->fd, q, (size_t)n, MSG_NOSIGNAL) != n) { done(a); return false; }
		a->said = true;
		return false;
	}
	if (!a->in && !(a->in = malloc(ANSWER))) { done(a); return false; }
	r = recv(a->fd, a->in + a->n, ANSWER - 1 - (size_t)a->n, 0);
	if (r < 0 && (errno == EAGAIN || errno == EINTR)) return false;
	if (r > 0) a->n += (int)r;
	a->in[a->n] = '\0';
	if (greets(a)) { c->greeted++; done(a); return true; }
	if (r <= 0 || a->n >= ANSWER - 1) done(a);
	return false;
}

/* The devices that can be asked now and were not: asked. True while there may
 * be more of them. */
static bool devices(const immf_where *w, int port, ask *a, int *n, immf_count *c)
{
	unsigned ip[IMMF_DEVICES];
	int k = 0, known = 0;
	bool settled = false;

	if (!w->devices || !w->carries || !w->devices(ip, IMMF_DEVICES, &k, &known, &settled)) return false;
	c->on = true;
	if (known > c->known) c->known = known;
	for (int i = 0; i < k; i++) {
		struct in_addr in = { .s_addr = htonl(ip[i]) };
		char host[INET_ADDRSTRLEN];
		bool had = !private_ip(ip[i]);

		for (int j = 0; j < w->nown; j++) had |= w->own[j] == ip[i];
		for (int j = 0; j < *n; j++) had |= a[j].ip == ip[i];
		inet_ntop(AF_INET, &in, host, sizeof host);
		if (had || *n >= IMMF_DEVICES || !w->carries(host)) continue;
		a[*n] = (ask){ .ip = ip[i], .inside = true, .fd = -1 };
		begin(&a[(*n)++], port, w, &c->inside);
	}
	return !settled || *n < known;
}

/* The addresses of the home networks */
static int homes(const immf_where *w, ask *a)
{
	int n = 0;

	for (int k = 0; k < w->nown && n < NETS * 254; k++) {
		bool twice = private_ip(w->own[k]);

		for (int j = 0; j < k; j++) twice |= w->own[j] >> 8 == w->own[k] >> 8;
		if (twice) continue;
		for (unsigned h = 1; h <= 254; h++) {
			a[n].ip = (w->own[k] & 0xffffff00u) | h;
			a[n].fd = -1;
			/* The handheld itself runs none */
			if (a[n].ip != w->own[k]) n++;
		}
	}
	return n;
}

void immf_look(const immf_where *w, int port, void (*found)(void *ctx, unsigned ip),
               bool (*stop)(void *ctx), void *ctx, immf_count *count)
{
	/* The devices of the private network, and then the homes' addresses */
	ask *a = calloc(ASKS, sizeof *a), *home;
	struct pollfd *p = calloc(ASKS, sizeof *p);
	int *who = calloc(ASKS, sizeof *who);
	int nin = 0, nhome, next = 0;
	const long t0 = now_ms();
	long wave = 0, again = 0;
	bool more = true;

	*count = (immf_count){ 0 };
	if (!a || !p || !who) goto out;
	home = a + IMMF_DEVICES;
	nhome = homes(w, home);
	while (!(stop && stop(ctx))) {
		const long t = now_ms() - t0;
		int np = 0;

		if (t >= IMMF_PRIVATE_MS) break;
		if (more && t >= again) {
			more = devices(w, port, a, &nin, count);
			again = t + IMMF_AGAIN_MS;
		}
		if (t >= IMMF_MS) {
			for (int i = 0; i < next; i++) done(&home[i]);
			nhome = next;
		} else if (next < nhome && t >= wave) {
			for (int k = 0; k < IMMF_WAVE && next < nhome; k++) begin(&home[next++], port, w, &count->home);
			wave += IMMF_WAVE_MS;
		}
		for (int i = 0; i < IMMF_DEVICES + next; i++)
			if ((i < nin || i >= IMMF_DEVICES) && a[i].fd >= 0) {
				p[np] = (struct pollfd){ .fd = a[i].fd, .events = a[i].said ? POLLIN : POLLOUT };
				who[np++] = i;
			}
		if (!np && next >= nhome && !more) break;
		if (poll(p, (nfds_t)np, next < nhome ? 20 : 100) <= 0) continue;
		for (int k = 0; k < np; k++) {
			ask *one = &a[who[k]];

			if (p[k].revents && step(one, port, one->inside ? &count->inside : &count->home)) found(ctx, one->ip);
		}
	}
	for (int i = 0; i < nin; i++) done(&a[i]);
	for (int i = 0; i < next; i++) done(&home[i]);
out:
	free(a);
	free(p);
	free(who);
}

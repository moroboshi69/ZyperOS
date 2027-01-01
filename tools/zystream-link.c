/* SPDX-License-Identifier: GPL-3.0-only */
/* A slow link on one computer, between a browser and zystream's UDP port:
 *
 *     zystream-link LISTEN_PORT MEDIA_PORT
 *
 * Each direction is one queue that drops at its end, a rate, a delay and a
 * loss, as a home Wi-Fi is. The link starts without any limit. A line on stdin
 * changes it at once, and is answered by "ok":
 *
 *     link KBIT DELAY_MS QUEUE_BYTES LOSS_PERCENT EVERY_MS LONG_MS
 *
 * (KBIT 0: no limit. All packets are lost for LONG_MS in each EVERY_MS.) The
 * line "stats" is answered by one line of JSON with what came to the browser
 * since the last one: the bytes of each kind, the packets that were dropped,
 * and the longest time between two packets of sound. Each address that a
 * browser asks from has a port of its own toward zystream. */
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define SLOTS 4096
#define PACKET 4200              /* a handshake answer goes as one */
#define PEERS 16
#define SOUND_SSRC 0x5a760002u    /* src/zystream/main.c */

enum { SOUND, VIDEO, DATA, OTHER, KINDS };
typedef struct { int64_t due; int n, kind, peer; uint8_t d[PACKET]; } packet;
typedef struct {
	packet *p;
	unsigned in, out;
	long queued;                  /* bytes the rate has not let through yet */
	unsigned paid;                /* the first packet of those */
	int64_t free_us;              /* when the last one has left */
} way;

static long kbit, queue_bytes, delay_ms, every_ms, long_ms;
static double loss;
static way down, up;
static struct { struct sockaddr_in a; int fd; } peer[PEERS];
static int near, peers, media;
static struct { long bytes[KINDS], lost[KINDS], full[KINDS], packets[KINDS]; int64_t gap_us, sound_us, from_us, wait_us; } st;

static int64_t now_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static int kind_of(const uint8_t *d, int n)
{
	if (n > 12 && d[0] >= 128 && d[0] < 192 && (d[1] < 200 || d[1] > 207))
		return ((uint32_t)d[8] << 24 | (uint32_t)d[9] << 16 | (uint32_t)d[10] << 8 | d[11]) == SOUND_SSRC ? SOUND : VIDEO;
	return n && d[0] >= 20 && d[0] < 64 ? DATA : OTHER;
}

/* One packet into the queue of its way, or lost */
static void take(way *w, int from, const uint8_t *d, int n, int64_t now)
{
	const int kind = kind_of(d, n);
	const bool gone = (long_ms && now / 1000 % every_ms < long_ms) || (loss > 0 && drand48() * 100 < loss);

	while (w->paid != w->in && w->p[w->paid % SLOTS].due - delay_ms * 1000 <= now) w->queued -= w->p[w->paid++ % SLOTS].n;
	if (w->in - w->out == SLOTS || (kbit && w->queued + n > queue_bytes)) {
		if (w == &down) st.full[kind]++;
		return;
	}
	if (w->free_us < now) w->free_us = now;
	if (kbit) w->free_us += (int64_t)(n + 28) * 8000 / kbit;      /* with its IP and UDP heads */
	/* The air is used for a lost packet too */
	if (gone) {
		if (w == &down) st.lost[kind]++;
		return;
	}
	packet *p = &w->p[w->in++ % SLOTS];
	p->due = w->free_us + delay_ms * 1000;
	p->n = n;
	p->kind = kind;
	p->peer = from;
	memcpy(p->d, d, (size_t)n);
	w->queued += n;
	if (w == &down && w->free_us - now > st.wait_us) st.wait_us = w->free_us - now;
}

static void give(way *w, int64_t now)
{
	while (w->out != w->in && w->p[w->out % SLOTS].due <= now) {
		const packet *p = &w->p[w->out % SLOTS];

		if (w->paid == w->out) { w->queued -= p->n; w->paid++; }
		w->out++;
		if (w == &up) { send(peer[p->peer].fd, p->d, (size_t)p->n, 0); continue; }
		sendto(near, p->d, (size_t)p->n, 0, (const struct sockaddr *)&peer[p->peer].a, sizeof peer[0].a);
		st.bytes[p->kind] += p->n;
		st.packets[p->kind]++;
		if (p->kind != SOUND) continue;
		if (st.sound_us && now - st.sound_us > st.gap_us) st.gap_us = now - st.sound_us;
		st.sound_us = now;
	}
}

static int udp(int port, bool to)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr = { htonl(INADDR_LOOPBACK) } };
	const int fd = socket(AF_INET, SOCK_DGRAM, 0), room = 4 << 20;

	if (fd < 0 || (to ? connect(fd, (struct sockaddr *)&a, sizeof a) : bind(fd, (struct sockaddr *)&a, sizeof a))) { perror("zystream-link"); exit(1); }
	setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &room, sizeof room);
	fcntl(fd, F_SETFL, O_NONBLOCK);
	return fd;
}

/* The browser's address as one of `peer`; -1 when there are too many */
static int peer_of(const struct sockaddr_in *a)
{
	for (int i = 0; i < peers; i++)
		if (peer[i].a.sin_port == a->sin_port && peer[i].a.sin_addr.s_addr == a->sin_addr.s_addr) return i;
	if (peers == PEERS) return -1;
	peer[peers].a = *a;
	peer[peers].fd = udp(media, true);
	return peers++;
}

static bool order(const char *line)
{
	const int64_t now = now_us();

	if (sscanf(line, "link %ld %ld %ld %lf %ld %ld", &kbit, &delay_ms, &queue_bytes, &loss, &every_ms, &long_ms) == 6) puts("ok");
	else if (!strncmp(line, "stats", 5)) {
		if (st.sound_us && now - st.sound_us > st.gap_us) st.gap_us = now - st.sound_us;
		printf("{\"seconds\": %.3f, \"sound_gap_ms\": %.1f, \"queue_ms\": %.1f", (now - st.from_us) / 1e6, st.gap_us / 1e3, st.wait_us / 1e3);
		for (int k = 0; k < KINDS; k++)
			printf(", \"%s\": {\"bytes\": %ld, \"packets\": %ld, \"lost\": %ld, \"full\": %ld}", (const char *[]){ "sound", "video", "data", "other" }[k],
				st.bytes[k], st.packets[k], st.lost[k], st.full[k]);
		puts("}");
		const int64_t last = st.sound_us;
		memset(&st, 0, sizeof st);
		st.from_us = now;
		st.sound_us = last ? now : 0;
	} else return false;
	fflush(stdout);
	return true;
}

int main(int argc, char **argv)
{
	char line[256];
	int said = 0;

	if (argc != 3) { fputs("usage: zystream-link LISTEN_PORT MEDIA_PORT\n", stderr); return 2; }
	near = udp(atoi(argv[1]), false);
	media = atoi(argv[2]);
	if (!(down.p = malloc(SLOTS * sizeof *down.p)) || !(up.p = malloc(SLOTS * sizeof *up.p))) return 1;
	srand48(7);
	st.from_us = now_us();
	puts("ready");
	fflush(stdout);
	for (;;) {
		struct pollfd p[PEERS + 2] = { { 0, POLLIN, 0 }, { near, POLLIN, 0 } };
		int64_t due = INT64_MAX, now = now_us();
		uint8_t d[PACKET];
		struct sockaddr_in a;
		socklen_t al = sizeof a;
		ssize_t n;

		for (int i = 0; i < peers; i++) p[2 + i] = (struct pollfd){ peer[i].fd, POLLIN, 0 };
		if (down.out != down.in) due = down.p[down.out % SLOTS].due;
		if (up.out != up.in && up.p[up.out % SLOTS].due < due) due = up.p[up.out % SLOTS].due;
		if (due != INT64_MAX && due > now && due - now < 1000) { usleep((useconds_t)(due - now)); poll(p, (nfds_t)peers + 2, 0); }
		else poll(p, (nfds_t)peers + 2, due == INT64_MAX ? 100 : due <= now ? 0 : (int)((due - now) / 1000));
		now = now_us();
		while ((n = recvfrom(near, d, sizeof d, 0, (struct sockaddr *)&a, &al)) > 0) {
			const int from = peer_of(&a);

			if (from >= 0) take(&up, from, d, (int)n, now);
		}
		for (int i = 0; i < peers; i++)
			while ((n = recv(peer[i].fd, d, sizeof d, 0)) > 0) take(&down, i, d, (int)n, now);
		now = now_us();
		give(&down, now);
		give(&up, now);
		if (!p[0].revents) continue;
		n = read(0, line + said, sizeof line - 1 - (size_t)said);
		if (n <= 0) return 0;
		said += (int)n;
		line[said] = 0;
		for (char *end; (end = strchr(line, '\n')); said = (int)strlen(line)) {
			*end = 0;
			if (!order(line)) return 2;
			memmove(line, end + 1, strlen(end + 1) + 1);
		}
	}
}

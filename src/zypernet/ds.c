/* SPDX-License-Identifier: GPL-3.0-only */
#include "ds.h"
#include "door.h"
#include "radio.h"
#include "ws.h"
#include "../monoclock.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

enum { CHUNK = 65536, WS_HEADER = 10, SETUP_MS = 120000, IO_MS = 10000, PING_MS = 5000 };

typedef enum { EMPTY, GUEST_READY, APPROVE, TRANSFER, VERIFY, LOBBY, ATTACH, PLAY } phase;
static struct {
	const ds_game *cart;
	int ws, listener, game;
	zn_direct *direct;              /* the guest came this way, not through ws */
	char hash[65], answer[8];
	unsigned typed;
	bool away;                      /* LEFT is said, and not answered yet */
	phase state;
	size_t position;
	long deadline, heard, ping, said, writing, sending;
	uint8_t in[ZN_DS_MAX + 8], out[WS_HEADER + CHUNK], to_game[ZN_DS_MAX];
	size_t used, at, end, queued;
	unsigned op;                    /* of what is in out */
} s;

/* Each destination has one bounded output slot. Finish a frame before
 * putting another into it. The caller keeps polling all other sockets. */
static void queue(unsigned op, const void *body, size_t n)
{
	uint8_t head[WS_HEADER];
	size_t h = s.direct ? 0 : ws_frame_head(head, (int)op, n);
	s.op = op;
	s.at = WS_HEADER - h;
	s.end = WS_HEADER + n;
	memcpy(s.out + s.at, head, h);
	if (body && n) memcpy(s.out + WS_HEADER, body, n);
	s.writing = now_ms() + IO_MS;
	if (op < 8) s.said = s.writing - IO_MS;
}

static void text(const char *word) { queue(1, word, strlen(word)); }

static bool here(void) { return s.ws >= 0 || s.direct; }
static bool taken(void) { return here() || s.away; }

static void empty(void)
{
	s.end = s.at = s.used = 0;
	s.state = EMPTY;
}

/* Best effort only. A disconnected or blocked guest never delays exit. */
static void drop(const char *why)
{
	char msg[48];

	snprintf(msg, sizeof msg, "ERROR %s", why);
	if (s.direct) {
		s.direct = NULL;
		web_direct_done(msg);
		empty();
		return;
	}
	if (s.ws < 0) return;
	if (!s.end) {
		text(msg);
		/* Final status and an RFC 6455 close in one nonblocking write. */
		unsigned code = !strcmp(why, "ended") ? 1000 : !strcmp(why, "protocol") ? 1002 : 1008;
		s.out[s.end++] = 0x88;
		s.out[s.end++] = 2;
		s.out[s.end++] = (uint8_t)(code >> 8);
		s.out[s.end++] = (uint8_t)code;
		(void)send(s.ws, s.out + s.at, s.end - s.at, 0);
	}
	close(s.ws);
	s.ws = -1;
	empty();
}

/* Its first message is the game's name */
static void arrived(void)
{
	char game[192];

	s.state = GUEST_READY;
	s.heard = now_ms();
	s.deadline = s.heard + SETUP_MS;
	puts("JOINED");
	snprintf(game, sizeof game, "GAME %zu %s %s", s.cart->size, s.hash, s.cart->title);
	text(game);
}

/* A guest that may play (web.h), by one way or the other. After that all here
 * is the same for both. */
static bool seat(int fd, struct in_addr from, const uint8_t *sent, size_t n)
{
	(void)from;
	if (taken() || n > sizeof s.in) return false;
	s.ws = fd;
	s.used = n;
	if (n) memcpy(s.in, sent, n);
	arrived();
	return true;
}

static bool seat_direct(zn_direct *link)
{
	if (taken()) return false;
	s.direct = link;
	arrived();
	return true;
}

/* A guest gone before the host's YES took nothing with it. The launcher asks
 * for the next one once it has read that this one left. */
static bool left(void)
{
	if (s.state != GUEST_READY && s.state != APPROVE) return false;
	s.away = true;
	puts("LEFT");
	return true;
}

/* The shared RFC 6455 parser handles all small messages.
 * Only a binary radio record may use the 16-bit length form here. */
static int unpack(unsigned *op, uint8_t data[ZN_DS_MAX], size_t *n)
{
	if (s.used < 2) return 0;
	const uint8_t *p = s.in;
	if ((p[1] & 127) <= 125) {
		ws_msg msg;
		int used = ws_parse(p, s.used, &msg);
		if (used <= 0) return used;
		*op = (unsigned)msg.opcode;
		*n = msg.len;
		memcpy(data, msg.data, *n);
		return used;
	}
	if (p[0] != 0x82 || p[1] != 0xfe || s.state != PLAY) return -1;
	if (s.used < 4) return 0;
	*n = (size_t)p[2] << 8 | p[3];
	if (*n < 126 || *n > ZN_DS_MAX) return -1;
	if (s.used < *n + 8) return 0;
	*op = 2;
	for (size_t i = 0; i < *n; i++) data[i] = p[8 + i] ^ p[4 + (i & 3)];
	return (int)(8 + *n);
}

static const char *message(unsigned op, const uint8_t *data, size_t n, long now)
{
	s.heard = now;
	if (op == 8) return "connection";
	if (op == 9) { queue(10, data, n); return NULL; }
	if (op == 10) return NULL;
	if (s.state == PLAY) {
		if (op != 2 || !zn_ds_radio.valid(data, n, 1, 0)) return "protocol";
		memcpy(s.to_game, data, n);
		s.queued = n;
		s.sending = now + IO_MS;
		return NULL;
	}
	if (op != 1) return "protocol";
	if (s.state == GUEST_READY && n == 4 && !memcmp(data, "WANT", 4)) {
		s.state = APPROVE;
		printf("SEND %zu\n", s.cart->size);
	} else if (s.state == VERIFY && n == 69 && !memcmp(data, "HAVE ", 5)) {
		if (memcmp(data + 5, s.hash, 64)) return "checksum";
		text("OK");
		s.state = LOBBY;
		puts("LOBBY NDS");
	} else return "protocol";
	s.deadline = now + SETUP_MS;
	return NULL;
}

/* Consume at most one complete client message. Partial frames stay in a
 * fixed buffer. A socket read never spans a wait for a launcher answer. */
static const char *incoming(long now, bool *moved)
{
	uint8_t body[ZN_DS_MAX];
	unsigned op;
	size_t n;
	if (s.direct) {
		/* The browser checks this link every few seconds (RFC 7675), which
		 * takes the place of our ping */
		const long heard = (long)zn_direct_heard(s.direct);
		if (heard > s.heard) s.heard = heard;
		const int got = zn_direct_failed(s.direct) ? -1 : zn_direct_recv(s.direct, &op, body, sizeof body, &n);
		if (got <= 0) return got ? "connection" : NULL;
		*moved = true;
		return message(op, body, n, now);
	}
	int used = unpack(&op, body, &n);
	if (!used) {
		ssize_t got = recv(s.ws, s.in + s.used, sizeof s.in - s.used, 0);
		if (got < 0 && (errno == EAGAIN || errno == EINTR)) return NULL;
		if (got <= 0) return "connection";
		s.used += (size_t)got;
		used = unpack(&op, body, &n);
	}
	if (used < 0) return "protocol";
	if (!used) return NULL;
	s.used -= (size_t)used;
	memmove(s.in, s.in + used, s.used);
	*moved = true;
	return message(op, body, n, now);
}

/* What is left in the slot goes. *sent when something of it did. */
static const char *output(bool *sent)
{
	if (s.direct) {
		const int r = zn_direct_send(s.direct, s.op, s.out + s.at, s.end - s.at);
		*sent = r > 0;
		if (r > 0) s.at = s.end;
		return r < 0 ? "connection" : NULL;
	}
	const ssize_t n = send(s.ws, s.out + s.at, s.end - s.at, 0);
	*sent = n > 0;
	if (n > 0) s.at += (size_t)n;
	else if (n == 0 || (errno != EAGAIN && errno != EINTR)) return "connection";
	return NULL;
}

static const char *answer(void)
{
	ssize_t got;
	char *end;

	/* Longer than any line of the launcher's */
	if (s.typed >= sizeof s.answer) return "connection";
	got = read(STDIN_FILENO, s.answer + s.typed, sizeof s.answer - s.typed);
	if (got <= 0) return "connection";
	s.typed += (unsigned)got;
	while ((end = memchr(s.answer, '\n', s.typed))) {
		const unsigned n = (unsigned)(end + 1 - s.answer);
		const bool yes = n == 4 && !memcmp(s.answer, "YES\n", 4);
		const bool again = n == 6 && !memcmp(s.answer, "AGAIN\n", 6);

		s.typed -= n;
		memmove(s.answer, end + 1, s.typed);
		if (!yes && !again) return "declined";
		if (s.away) { s.away = !again; continue; }
		if (again || (s.state != APPROVE && s.state != LOBBY)) return "connection";
		if (s.state == APPROVE) {
			/* This guest and no other, to the session's end */
			door_shut();
			s.state = TRANSFER;
		} else {
			s.listener = s.cart->listen_local(SOCK_SEQPACKET);
			if (s.listener < 0) return "storage";
			s.state = ATTACH;
			puts("READY NDS");
		}
		s.deadline = now_ms() + SETUP_MS;
	}
	return NULL;
}

static const char *produce(long now, bool *moved)
{
	if (s.state == TRANSFER) {
		const size_t most = s.direct ? ZN_DIRECT_BODY : CHUNK;
		size_t n = s.cart->size - s.position;
		if (n > most) n = most;
		ssize_t got = pread(s.cart->cart, s.out + WS_HEADER, n, (off_t)s.position);
		if (got < 0 && errno == EINTR) return NULL;
		if (got <= 0) return "rom";
		s.position += (size_t)got;
		queue(2, NULL, (size_t)got);
		return NULL;
	}
	if (s.state == ATTACH) {
		int fd = accept(s.listener, NULL, NULL);
		if (fd >= 0) {
			close(s.listener);
			s.listener = -1;
			s.game = fd;
			if (fcntl(fd, F_SETFL, O_NONBLOCK)) return "connection";
			s.state = PLAY;
			if (!zn_radio_short_slice()) fprintf(stderr, "DS: using default broker scheduling\n");
			text("GO");
			return NULL;
		}
		if (errno != EAGAIN && errno != EINTR) return "connection";
	}
	if (s.ws >= 0 && s.state >= GUEST_READY && now - s.heard >= PING_MS && now - s.ping >= PING_MS) {
		s.ping = now;
		queue(9, NULL, 0);
		return NULL;
	}
	/* A browser answers that by itself and tells its page nothing. An empty
	 * record is the page's own sign that this end is there: one that hears
	 * nothing for as long as we wait ends too (res/web/play/ds-worker.js). */
	if (s.ws >= 0 && s.state >= GUEST_READY && now - s.said >= PING_MS) {
		queue(2, NULL, 0);
		return NULL;
	}
	if (s.state == PLAY) {
		uint8_t *packet = s.out + WS_HEADER;
		ssize_t n = recv(s.game, packet, ZN_DS_MAX + 1, 0);
		if (n == 0) return "ended";
		if (n > 0) {
			if (!zn_ds_radio.valid(packet, (size_t)n, 0, 1)) return "protocol";
			queue(2, NULL, (size_t)n);
			*moved = true;
			return NULL;
		}
		if (errno != EAGAIN && errno != EINTR) return "connection";
	}
	return NULL;
}

static const char *loop(void)
{
	bool service_web = true;
	for (;;) {
		/* Do not recheck an idle HTTP listener ahead of every radio
		 * packet. A new accept wakes the same poll as the DS sockets. */
		const long now = now_ms();
		bool moved = web_poll(s.state != PLAY || service_web, now);
		const char *error = NULL;
		if (s.state >= GUEST_READY && s.state != TRANSFER &&
		    ((s.state != PLAY && now >= s.deadline) || now - s.heard >= 3 * PING_MS)) error = "connection";
		if ((s.end && now >= s.writing) || (s.queued && now >= s.sending)) error = "connection";
		if (!error && here() && !s.end && !s.queued) error = incoming(now, &moved);
		if (!error && s.queued) {
			ssize_t n = send(s.game, s.to_game, s.queued, 0);
			if (n > 0 && (size_t)n == s.queued) { s.queued = 0; moved = true; }
			else if (n >= 0 || (errno != EAGAIN && errno != EINTR)) error = "connection";
		}
		if (!error && !s.end) error = produce(now, &moved);
		if (!error && s.end) {
			bool sent;
			error = output(&sent);
			if (sent) {
				moved = true;
				if (s.at == s.end) {
					s.at = s.end = 0;
					/* The browser may answer the final chunk immediately. */
					if (s.state == TRANSFER && s.position == s.cart->size) {
						s.state = VERIFY;
						s.heard = now;
						s.deadline = now + SETUP_MS;
					}
				}
			}
		}
		/* A listener, all game endpoints and the launcher wake an idle
		 * server. Only a page on its way needs a short poll. */
		struct pollfd p[4 + WEB_FDS] = {
			{ STDIN_FILENO, POLLIN, 0 }, { s.listener, POLLIN, 0 },
			{ s.ws, s.end ? POLLOUT : s.queued ? 0 : POLLIN, 0 },
			{ s.game, (s.end ? 0 : POLLIN) | (s.queued ? POLLOUT : 0), 0 }
		};
		nfds_t n = 4 + (nfds_t)web_wait(p + 4);
		/* Only a second record already in userspace needs an immediate
		 * turn. In PLAY, the kernel reports queued datagrams and
		 * writable sockets without a second empty probe. */
		bool immediate = error || (moved && (s.state != PLAY || s.used || zn_direct_waiting(s.direct)));
		const int idle = web_busy() ? 2 : 250;
		int r = poll(p, n, immediate ? 0 : web_tick() < idle ? web_tick() : idle);
		if (r < 0 && errno == EINTR) r = 0;
		if (r < 0) return "connection";
		service_web = r > 0 && p[4].revents;
		if (!error && r > 0 && ((p[2].revents & (POLLHUP | POLLERR | POLLNVAL)) ||
		    (s.end && (p[3].revents & (POLLHUP | POLLERR | POLLNVAL))))) error = "connection";
		if (error) {
			if (!left()) return error;
			drop(error);
		}
		if (r > 0 && p[0].revents) {
			if (p[0].revents & (POLLHUP | POLLERR | POLLNVAL)) return "connection";
			if ((error = answer())) return error;
		}
	}
}

const char *ds_serve(web_page page, const ds_game *game)
{
	static const char digits[] = "0123456789abcdef";

	s.ws = s.listener = s.game = -1;
	s.cart = game;
	for (unsigned i = 0; i < 32; i++) {
		s.hash[2 * i] = digits[game->sha[i] >> 4];
		s.hash[2 * i + 1] = digits[game->sha[i] & 15];
	}
	page.ds = true;
	page.seat = seat;
	page.seat_direct = seat_direct;
	page.taken = taken;
	if (!web_open(&page)) return "network";
	const char *error = loop();
	drop(error);
	if (s.listener >= 0) close(s.listener);
	if (s.game >= 0) close(s.game);
	web_close();
	return !strcmp(error, "ended") ? NULL : error;
}

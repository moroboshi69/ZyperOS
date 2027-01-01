/* SPDX-License-Identifier: GPL-3.0-only */
/* A private DS room on a trusted LAN. HTTP serves a fixed list of assets.
 * A single WebSocket authenticates with the fragment secret or a short-lived
 * PIN. A page from a secure address comes over WebRTC instead (direct.h),
 * with the secret alone. Both are one guest's only way in, and after that
 * everything here is the same for the two. The only code path from
 * cartridge to guest requires the host's YES.
 * After GO both directions carry validated DS datagrams, never video. */
#include "phone.h"
#include "direct.h"
#include "radio.h"
#include "../captive.h"
#include "../httpd.h"
#include "../p2d/ws.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* How long a guest may take to come. A check is built with less. */
#ifndef ZN_PHONE_SETUP_MS
#define ZN_PHONE_SETUP_MS 120000
#endif
enum { CHUNK = 65536, WS_HEADER = 10, SETUP_MS = ZN_PHONE_SETUP_MS, JOIN_MS = 10000,
       IO_MS = 10000, PING_MS = 5000, PIN_TRIES = 5 };
#ifndef ZN_PHONE_PIN_MS
#define ZN_PHONE_PIN_MS 90000
#endif

#define KEPT "/ds/kept/"   /* and the certificate's first 8 digits, which are no secret */

typedef enum { EMPTY, LOGIN, GUEST_READY, APPROVE, TRANSFER, VERIFY, LOBBY, ATTACH, PLAY } phase;
typedef struct {
	int web, cart, ws, listener, game;
	zn_direct *direct;   /* NULL where there is no data channel */
	bool by_direct;      /* the guest came that way, not through ws */
	int (*open_socket)(int);
	struct in_addr own, mask, kept;
	char host[32], origin[48], language[24], policy[480];
	const char *title;
	char token[33], pin[9], hash[65], answer[5];
	unsigned wrong, typed;
	bool pin_off, asked, hotspot, again, rejoined;
	phase state;
	size_t size, position;
	int64_t started, setup, deadline, heard, ping, writing, sending;
	uint8_t in[ZN_DS_MAX + 8], out[WS_HEADER + CHUNK], to_game[ZN_DS_MAX];
	size_t used, at, end, queued;
	unsigned op;
} server;

static int64_t millis(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void hex(char *dst, const uint8_t *src, unsigned n)
{
	static const char *digits = "0123456789abcdef";
	for (unsigned i = 0; i < n; i++) {
		*dst++ = digits[src[i] >> 4];
		*dst++ = digits[src[i] & 15];
	}
	*dst = 0;
}

/* No URL component is resolved by the filesystem. Each level is a
 * constant or an allowlisted, single name. No symbolic links. */
static int asset(int root, const char *folder, const char *name)
{
	int dir = openat(root, folder, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
	if (dir < 0) return -1;
	int fd = openat(dir, name, O_NOFOLLOW | O_CLOEXEC | O_RDONLY | O_NONBLOCK);
	close(dir);
	return fd;
}

static void page(httpd_req *r, const server *s, const char *path)
{
	static const char *const scripts[] = { "frame.js", "art.js", "pad.js", "picture.js",
		"decoder.js", "sound.js", "play.js", "guest.js", "ds-worker.js", "ds-view.js",
		"pixel-icons.js", "ds-loading.js" };
	const char *script = "text/javascript; charset=utf-8", *type = NULL;
	int fd = -1;
	if (!strcmp(path, "/") || !strcmp(path, "/ds")) {
		httpd_reply(r, 302, "text/plain", "", 0, "Location: /ds/\r\n");
		return;
	}
	if (!strcmp(path, "/i18n.js")) {
		type = script;
		fd = asset(s->web, "i18n", s->language);
		if (fd < 0) fd = asset(s->web, "i18n", "en.js");
	} else if (!strncmp(path, "/ds/", 4)) {
		const char *name = path[4] ? path + 4 : "index.html";
		const char *folder = "play";
		if (!strcmp(name, "index.html")) type = "text/html; charset=utf-8";
		if (!strcmp(name, "menu.ttf") || !strcmp(name, "title.ttf")) type = "font/ttf";
		if (!strcmp(name, "zyper.svg")) type = "image/svg+xml";
		if (!strcmp(name, "theme.css") || !strcmp(name, "play.css") || !strcmp(name, "frame.css") ||
		    !strcmp(name, "pixel-icons.css") || !strcmp(name, "ds-loading.css"))
			type = "text/css; charset=utf-8";
		for (unsigned i = 0; i < sizeof scripts / sizeof scripts[0]; i++)
			if (!strcmp(name, scripts[i])) type = script;
		if (!strcmp(name, "ds.js") || !strcmp(name, "ds.wasm")) {
			folder = "ds";
			type = !strcmp(name, "ds.js") ? script : "application/wasm";
		}
		if (type) fd = asset(s->web, folder, name);
		if (fd < 0 && !strcmp(name, "zyper.svg")) fd = asset(s->web, ".", name);
		if (fd < 0 && !strcmp(name, "theme.css")) {
			httpd_reply(r, 200, type, "", 0, NULL);
			return;
		}
	}
	if (fd < 0) httpd_reply_status(r, 404, "not found");
	else httpd_reply_fd(r, fd, type, NULL);
}

static bool guest(const server *s) { return s->ws >= 0 || s->by_direct; }

static void arrived(server *s)
{
	s->state = LOGIN;
	s->deadline = millis() + JOIN_MS;
	s->used = 0;
}

static void take_socket(int fd, void *ctx)
{
	server *s = ctx;
	if (guest(s)) { close(fd); return; }
	s->ws = fd;
	arrived(s);
}

/* A short name is only a way to reach the numeric origin. No other
 * request, including the WebSocket handshake, accepts an alternate host. */
static bool short_name(const char *host)
{
	static const char *const names[] = {
		"zyperos.local", "zyperos-2.local", "zyperos-3.local", "zyperos-4.local"
	};
	for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
		char authority[48];
		if (httpd_port() == 80) snprintf(authority, sizeof authority, "%s", names[i]);
		else snprintf(authority, sizeof authority, "%s:%d", names[i], httpd_port());
		if (!strcasecmp(authority, host)) return true;
	}
	return false;
}

/* A phone on the handheld's own hotspot with the page from the secure
 * address (site/play/direct.js). iOS takes a network that gives its check no
 * yes for one without the internet, keeps mobile data as the way out, and
 * Safari gives WebRTC the way out alone. A page's own address still goes over
 * the hotspot, so the page asks for this one as soon as it is on the phone to
 * stay. 204 leaves the browser on that page. From then on this phone's check
 * gets the yes, and the launcher lets it join again, as a phone checks when
 * it joins. Every other phone's check, and every other check, is answered as
 * before. On somebody else's network such a check is not ours to answer, and
 * the launcher says which one it is (--hotspot). */
static void kept(httpd_req *r, server *s, struct in_addr phone)
{
	char mark[9];
	httpd_reply(r, 204, "text/plain", "", 0, "Cache-Control: no-store\r\n");
	if (!s->hotspot || !s->direct || s->state > LOGIN) return;
	hex(mark, zn_direct_print(s->direct), 4);
	if (strcmp(httpd_path(r) + strlen(KEPT), mark)) return;
	if (s->kept.s_addr != phone.s_addr) s->again = true;
	s->kept = phone;
	httpd_set_tag(r, 1);
}

/* Once the phone has the answer, and only once: Safari can ask twice. Not
 * after a guest came in, as nobody waits for this phone any more. */
static void answered(httpd_req *r, bool whole, void *ctx)
{
	server *s = ctx;
	if (!whole || httpd_tag(r) != 1 || !s->again || s->state > LOGIN) return;
	s->again = false;
	if (!s->rejoined) s->setup = millis() + SETUP_MS;      /* once, however many ask: a phone has to join */
	s->rejoined = true;
	printf("KEPT %s\n", httpd_peer(r));
}

static void request(httpd_req *r, bool done, void *ctx)
{
	server *s = ctx;
	struct in_addr addr;
	const char *host = httpd_header(r, "Host");
	if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
	if (!host || !httpd_peer(r) ||
	    inet_pton(AF_INET, httpd_peer(r), &addr) != 1 || ((addr.s_addr ^ s->own.s_addr) & s->mask.s_addr)) {
		httpd_reply_status(r, 403, "local address required");
		return;
	}
	if (strcmp(httpd_method(r), "GET")) { httpd_reply_status(r, 405, "GET required"); return; }
	if (strcmp(host, s->host)) {
		if (!strcmp(host, CAPTIVE_APPLE_HOST) && !strcmp(httpd_path(r), CAPTIVE_APPLE_PATH)) {
			const bool yes = s->kept.s_addr == addr.s_addr;
			fprintf(stderr, "DS: the phone asks for the internet: %s\n", yes ? "yes" : "no");
			if (yes) {
				httpd_reply(r, 200, "text/html", CAPTIVE_APPLE_YES, strlen(CAPTIVE_APPLE_YES), "Cache-Control: no-store\r\n");
				return;
			}
		}
		if (!strcmp(httpd_path(r), "/") && short_name(host)) {
			char location[96];
			snprintf(location, sizeof location, "Location: %s/ds/\r\n", s->origin);
			httpd_reply(r, 302, "text/plain", "", 0, location);
		} else httpd_reply_status(r, 403, "wrong host");
		return;
	}
	if (!strncmp(httpd_path(r), KEPT, strlen(KEPT))) { kept(r, s, addr); return; }
	if (strcmp(httpd_path(r), "/dsws")) { page(r, s, httpd_path(r)); return; }
	const char *origin = httpd_header(r, "Origin");
	const char *key = httpd_header(r, "Sec-WebSocket-Key"), *up = httpd_header(r, "Upgrade");
	const char *ver = httpd_header(r, "Sec-WebSocket-Version");
	char accept[29], extra[192];
	if (!origin || strcmp(origin, s->origin)) { httpd_reply_status(r, 403, "wrong origin"); return; }
	if (guest(s)) { httpd_reply_status(r, 409, "busy"); return; }
	if (!key || strlen(key) != 24 || !up || strcasecmp(up, "websocket") ||
	    !ver || strcmp(ver, "13") || !ws_accept_key(key, accept)) {
		httpd_reply_status(r, 400, "bad upgrade");
		return;
	}
	snprintf(extra, sizeof extra, "Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n", accept);
	httpd_reply_upgrade(r, extra, take_socket, s);
}

/* Each destination has one bounded output slot. Finish a frame before
 * putting another into it. The caller keeps polling all other sockets. */
static void queue(server *s, unsigned op, const void *body, size_t n)
{
	uint8_t head[WS_HEADER];
	size_t h = s->by_direct ? 0 : ws_frame_head(head, (int)op, n);
	s->op = op;
	s->at = WS_HEADER - h;
	s->end = WS_HEADER + n;
	memcpy(s->out + s->at, head, h);
	if (body && n) memcpy(s->out + WS_HEADER, body, n);
	s->writing = millis() + IO_MS;
}

static void text(server *s, const char *word) { queue(s, 1, word, strlen(word)); }

/* Best effort only. A disconnected or blocked guest never delays exit. */
static void drop(server *s, const char *why)
{
	char msg[48];
	if (why) snprintf(msg, sizeof msg, "ERROR %s", why);
	if (s->by_direct) {
		if (why) zn_direct_last(s->direct, msg, strlen(msg));
		zn_direct_again(s->direct);
		s->by_direct = false;
		s->end = s->at = s->used = 0;
		s->state = EMPTY;
		return;
	}
	if (s->ws < 0) return;
	if (!s->end && why) {
		text(s, msg);
		/* Final status and an RFC 6455 close in one nonblocking write. */
		unsigned code = !strcmp(why, "ended") ? 1000 : !strcmp(why, "protocol") ? 1002 : 1008;
		s->out[s->end++] = 0x88;
		s->out[s->end++] = 2;
		s->out[s->end++] = (uint8_t)(code >> 8);
		s->out[s->end++] = (uint8_t)code;
		(void)send(s->ws, s->out + s->at, s->end - s->at, 0);
	}
	close(s->ws);
	s->ws = -1;
	s->end = s->at = s->used = 0;
	s->state = EMPTY;
}

static bool login(server *s, const uint8_t *data, size_t n, int64_t now)
{
	if (n == 37 && !memcmp(data, "JOIN ", 5) && !CRYPTO_memcmp(data + 5, s->token, 32)) return true;
	if (n != 13 || memcmp(data, "JOIN ", 5) || s->wrong >= PIN_TRIES ||
	    now - s->started >= ZN_PHONE_PIN_MS) return false;
	if (CRYPTO_memcmp(data + 5, s->pin, 8)) { s->wrong++; return false; }
	return true;
}

/* The RFC 6455 parser shared with Player 2 handles all small messages.
 * Only a binary radio record may use the 16-bit length form here. */
static int unpack(server *s, unsigned *op, uint8_t data[ZN_DS_MAX], size_t *n)
{
	if (s->used < 2) return 0;
	const uint8_t *p = s->in;
	if ((p[1] & 127) <= 125) {
		ws_msg msg;
		int used = ws_parse(p, s->used, &msg);
		if (used <= 0) return used;
		*op = (unsigned)msg.opcode;
		*n = msg.len;
		memcpy(data, msg.data, *n);
		return used;
	}
	if (p[0] != 0x82 || p[1] != 0xfe || s->state != PLAY) return -1;
	if (s->used < 4) return 0;
	*n = (size_t)p[2] << 8 | p[3];
	if (*n < 126 || *n > ZN_DS_MAX) return -1;
	if (s->used < *n + 8) return 0;
	*op = 2;
	for (size_t i = 0; i < *n; i++) data[i] = p[8 + i] ^ p[4 + (i & 3)];
	return (int)(8 + *n);
}

/* The guest is here. A yes that another phone was given ends with that. */
static void settle(server *s)
{
	struct sockaddr_in a = { 0 };
	socklen_t n = sizeof a;
	if (s->by_direct) a.sin_addr = zn_direct_guest(s->direct);
	else (void)getpeername(s->ws, (struct sockaddr *)&a, &n);
	if (a.sin_addr.s_addr != s->kept.s_addr) s->kept.s_addr = 0;
}

static const char *message(server *s, unsigned op, const uint8_t *data, size_t n, int64_t now)
{
	s->heard = now;
	if (op == 8) return "connection";
	if (op == 9) { queue(s, 10, data, n); return NULL; }
	if (op == 10) return NULL;
	if (s->state == PLAY) {
		if (op != 2 || !zn_ds_radio.valid(data, n, 1, 0)) return "protocol";
		memcpy(s->to_game, data, n);
		s->queued = n;
		s->sending = now + IO_MS;
		return NULL;
	}
	if (op != 1) return "protocol";
	if (s->state == LOGIN) {
		if (n == 4 && !memcmp(data, "SLOW", 4)) {
			/* Not yet a guest: a phone that is fast only on a page from
			 * a secure address. The launcher shows the code for it. */
			if (!s->direct) return "slow";
			if (!s->asked) {
				puts("SECURE");
				s->setup = now + SETUP_MS;   /* once: that page has to load */
				s->asked = true;
			}
			return "scan";
		}
		if (!login(s, data, n, now)) return "auth";
		settle(s);
		if (s->by_direct) zn_direct_hold(s->direct);
		else { zn_direct_close(s->direct); s->direct = NULL; }
		char game[160];
		OPENSSL_cleanse(s->token, sizeof s->token);
		OPENSSL_cleanse(s->pin, sizeof s->pin);
		puts("JOINED");
		snprintf(game, sizeof game, "GAME %zu %s %s", s->size, s->hash, s->title);
		text(s, game);
		s->state = GUEST_READY;
	} else if (s->state == GUEST_READY && n == 4 && !memcmp(data, "WANT", 4)) {
		s->state = APPROVE;
		printf("SEND %zu\n", s->size);
	} else if (s->state == VERIFY && n == 69 && !memcmp(data, "HAVE ", 5)) {
		if (memcmp(data + 5, s->hash, 64)) return "checksum";
		text(s, "OK");
		s->state = LOBBY;
		puts("LOBBY NDS");
	} else return "protocol";
	s->deadline = now + SETUP_MS;
	return NULL;
}

/* The data channel's own traffic. The browser checks the connection every
 * few seconds (RFC 7675), which takes the place of our ping. */
static const char *turn(server *s, int64_t now)
{
	zn_direct_run(s->direct, now);
	if (!s->by_direct) {
		if (s->ws < 0 && zn_direct_ready(s->direct)) { s->by_direct = true; arrived(s); }
		else if (zn_direct_failed(s->direct)) zn_direct_again(s->direct);
		return NULL;
	}
	const int64_t heard = zn_direct_heard(s->direct);
	if (heard > s->heard) s->heard = heard;
	if (!zn_direct_failed(s->direct)) return NULL;
	if (s->state != LOGIN) return "connection";
	drop(s, NULL);
	return NULL;
}

/* Send what is left in the slot. *sent when something of it went. */
static const char *output(server *s, bool *sent)
{
	if (s->by_direct) {
		int r = zn_direct_send(s->direct, s->op, s->out + s->at, s->end - s->at);
		*sent = r > 0;
		if (r > 0) s->at = s->end;
		return r < 0 ? "connection" : NULL;
	}
	ssize_t n = send(s->ws, s->out + s->at, s->end - s->at, 0);
	*sent = n > 0;
	if (n > 0) s->at += (size_t)n;
	else if (n == 0 || (errno != EAGAIN && errno != EINTR)) return "connection";
	return NULL;
}

/* Consume at most one complete client message. Partial frames stay in a
 * fixed buffer. A socket read never spans a wait for a launcher answer. */
static const char *incoming(server *s, int64_t now, bool *moved)
{
	uint8_t body[ZN_DS_MAX];
	unsigned op;
	size_t n;
	if (s->by_direct) {
		int got = zn_direct_recv(s->direct, &op, body, sizeof body, &n);
		if (got <= 0) return got ? "connection" : NULL;
		*moved = true;
		return message(s, op, body, n, now);
	}
	int used = unpack(s, &op, body, &n);
	if (!used) {
		ssize_t got = recv(s->ws, s->in + s->used, sizeof s->in - s->used, 0);
		if (got < 0 && (errno == EAGAIN || errno == EINTR)) return NULL;
		if (got <= 0) return "connection";
		s->used += (size_t)got;
		used = unpack(s, &op, body, &n);
	}
	if (used < 0) return "protocol";
	if (!used) return NULL;
	s->used -= (size_t)used;
	memmove(s->in, s->in + used, s->used);
	*moved = true;
	return message(s, op, body, n, now);
}

static const char *answer(server *s)
{
	if ((s->state != APPROVE && s->state != LOBBY) || s->typed >= sizeof s->answer) return "connection";
	ssize_t got = read(STDIN_FILENO, s->answer + s->typed, sizeof s->answer - s->typed);
	if (got <= 0) return "connection";
	s->typed += (unsigned)got;
	if (!memchr(s->answer, '\n', s->typed) && s->typed < sizeof s->answer) return NULL;
	if (s->typed != 4 || memcmp(s->answer, "YES\n", 4)) return "declined";
	s->typed = 0;
	if (s->state == APPROVE) s->state = TRANSFER;
	else {
		s->listener = s->open_socket(SOCK_SEQPACKET);
		if (s->listener < 0) return "storage";
		s->state = ATTACH;
		puts("READY NDS");
	}
	s->deadline = millis() + SETUP_MS;
	return NULL;
}

static const char *produce(server *s, int64_t now, bool *moved)
{
	if (s->state == TRANSFER) {
		size_t n = s->size - s->position;
		const size_t most = s->by_direct ? ZN_DIRECT_BODY : CHUNK;
		if (n > most) n = most;
		ssize_t got = pread(s->cart, s->out + WS_HEADER, n, (off_t)s->position);
		if (got < 0 && errno == EINTR) return NULL;
		if (got <= 0) return "rom";
		s->position += (size_t)got;
		queue(s, 2, NULL, (size_t)got);
		return NULL;
	}
	if (s->state == ATTACH) {
		int fd = accept(s->listener, NULL, NULL);
		if (fd >= 0) {
			close(s->listener);
			s->listener = -1;
			s->game = fd;
			if (fcntl(fd, F_SETFL, O_NONBLOCK)) return "connection";
			s->state = PLAY;
			if (!zn_radio_short_slice()) fprintf(stderr, "DS: using default broker scheduling\n");
			text(s, "GO");
			return NULL;
		}
		if (errno != EAGAIN && errno != EINTR) return "connection";
	}
	if (s->ws >= 0 && s->state >= GUEST_READY && now - s->heard >= PING_MS && now - s->ping >= PING_MS) {
		s->ping = now;
		queue(s, 9, NULL, 0);
		return NULL;
	}
	if (s->state == PLAY) {
		uint8_t *packet = s->out + WS_HEADER;
		ssize_t n = recv(s->game, packet, ZN_DS_MAX + 1, 0);
		if (n == 0) return "ended";
		if (n > 0) {
			if (!zn_ds_radio.valid(packet, (size_t)n, 0, 1)) return "protocol";
			queue(s, 2, NULL, (size_t)n);
			*moved = true;
			return NULL;
		}
		if (errno != EAGAIN && errno != EINTR) return "connection";
	}
	return NULL;
}

static const char *loop(server *s)
{
	bool service_http = true;
	for (;;) {
		/* Do not recheck an idle HTTP listener ahead of every radio
		 * packet. A new accept wakes the same poll as the DS sockets. */
		bool moved = (s->state != PLAY || service_http || httpd_conn_count()) &&
		             httpd_poll(request, answered, s) > 0;
		int64_t now = millis();
		if (s->direct) {
			const char *error = turn(s, now);
			if (error) return error;
		}
		if (s->state <= LOGIN && now >= s->setup) return "connection";
		if (s->state <= LOGIN && !s->pin_off &&
		    (s->wrong >= PIN_TRIES || now - s->started >= ZN_PHONE_PIN_MS)) {
			s->pin_off = true;
			OPENSSL_cleanse(s->pin, sizeof s->pin);
			puts("PINOFF");
		}
		if (s->state == LOGIN && now >= s->deadline) drop(s, "auth");
		if (s->state >= GUEST_READY && s->state != TRANSFER &&
		    ((s->state != PLAY && now >= s->deadline) || now - s->heard >= 3 * PING_MS)) return "connection";
		if ((s->end && now >= s->writing) || (s->queued && now >= s->sending)) return "connection";
		if (guest(s) && !s->end && !s->queued) {
			const char *error = incoming(s, now, &moved);
			if (error) {
				if (s->state != LOGIN) return error;
				/* The reason only where it helps the guest */
				drop(s, !strcmp(error, "scan") || !strcmp(error, "slow") ? error : "auth");
			}
		}
		if (s->queued) {
			ssize_t n = send(s->game, s->to_game, s->queued, 0);
			if (n > 0 && (size_t)n == s->queued) { s->queued = 0; moved = true; }
			else if (n >= 0 || (errno != EAGAIN && errno != EINTR)) return "connection";
		}
		if (!s->end) {
			const char *error = produce(s, now, &moved);
			if (error) return error;
		}
		if (s->end) {
			bool sent;
			const char *error = output(s, &sent);
			if (error) return error;
			if (sent) {
				moved = true;
				if (s->at == s->end) {
					s->at = s->end = 0;
					/* The browser may answer the final chunk immediately. */
					if (s->state == TRANSFER && s->position == s->size) {
						s->state = VERIFY;
						s->heard = now;
						s->deadline = now + SETUP_MS;
					}
				}
			}
		}
		/* A listener, all game endpoints and the launcher wake an idle
		 * server. Only a pending HTTP transfer needs a short poll. */
		struct pollfd p[] = {
			{ STDIN_FILENO, POLLIN, 0 }, { httpd_fd(), POLLIN, 0 }, { s->listener, POLLIN, 0 },
			{ s->ws, s->end ? POLLOUT : s->queued ? 0 : POLLIN, 0 },
			{ s->game, (s->end ? 0 : POLLIN) | (s->queued ? POLLOUT : 0), 0 },
			{ zn_direct_fd(s->direct), zn_direct_events(s->direct), 0 }
		};
		/* Only a second WebSocket record already in userspace needs an
		 * immediate turn. In PLAY, the kernel reports queued datagrams
		 * and writable sockets without a second empty probe. */
		bool immediate = moved && (s->state != PLAY || s->used || zn_direct_waiting(s->direct));
		int idle = httpd_conn_count() ? 2 : 250, timer = zn_direct_wait(s->direct);
		int r = poll(p, 6, immediate ? 0 : timer < idle ? timer : idle);
		if (r < 0 && errno == EINTR) continue;
		service_http = p[1].revents != 0;
		if (r < 0 || (p[0].revents & (POLLHUP | POLLERR | POLLNVAL))) return "connection";
		if (s->state > LOGIN && ((p[3].revents & (POLLHUP | POLLERR | POLLNVAL)) ||
		    (s->end && (p[4].revents & (POLLHUP | POLLERR | POLLNVAL))))) return "connection";
		if (p[0].revents) {
			const char *error = answer(s);
			if (error) return error;
		}
	}
}

const char *phone_serve(struct in_addr own, struct in_addr mask, int port, bool hotspot,
                        const char *web, const char *lang, const char *title, int cart, size_t size,
                        const uint8_t sha[32], int (*listen_local)(int type))
{
	static server s;
	uint8_t random[16];
	uint32_t pin;
	char ip[INET_ADDRSTRLEN];
	if (!inet_ntop(AF_INET, &own, ip, sizeof ip) || RAND_bytes(random, sizeof random) != 1) return "config";
	do {
		if (RAND_bytes((unsigned char *)&pin, sizeof pin) != 1) return "config";
	} while (pin >= 4200000000u);
	s.own = own;
	s.mask = mask;
	s.hotspot = hotspot;
	s.ws = s.listener = s.game = -1;
	s.open_socket = listen_local;
	s.title = title;
	s.cart = cart;
	s.size = size;
	hex(s.hash, sha, 32);
	hex(s.token, random, sizeof random);
	snprintf(s.pin, sizeof s.pin, "%08u", pin % 100000000u);
	if (!lang || !*lang || strlen(lang) > 15 ||
	    strspn(lang, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-") != strlen(lang)) lang = "en";
	snprintf(s.language, sizeof s.language, "%s.js", lang);
	s.web = open(web, O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (s.web < 0) return "config";
	const int defaults[] = { 80, 56396 };
	if (!httpd_start_on(ip, port < 0 ? defaults : &port, port < 0 ? 2 : 1)) {
		close(s.web);
		return "network";
	}
	if (httpd_port() == 80) snprintf(s.host, sizeof s.host, "%s", ip);
	else snprintf(s.host, sizeof s.host, "%s:%d", ip, httpd_port());
	snprintf(s.origin, sizeof s.origin, "http://%s", s.host);
	snprintf(s.policy, sizeof s.policy,
	         "Content-Security-Policy: default-src 'self'; connect-src 'self' ws://%s; "
	         "script-src 'self' 'wasm-unsafe-eval'; style-src 'self' 'unsafe-inline'; "
	         "img-src 'self' data:; worker-src 'self'; frame-ancestors 'none'; base-uri 'none'; "
	         "object-src 'none'\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n", s.host);
	httpd_always(s.policy);
	s.started = millis();
	s.setup = s.started + SETUP_MS;
	printf("PORT %d\n", httpd_port());
	s.direct = zn_direct_open(own, 0, s.token);
	if (s.direct) {
		char print[65];
		hex(print, zn_direct_print(s.direct), 32);
		printf("DIRECT %d %s\n", zn_direct_port(s.direct), print);
	}
	printf("WEB %s %s\n", s.token, s.pin);
	const char *error = loop(&s);
	drop(&s, error);
	zn_direct_close(s.direct);
	if (s.listener >= 0) close(s.listener);
	if (s.game >= 0) close(s.game);
	httpd_stop();
	close(s.web);
	return !strcmp(error, "ended") ? NULL : error;
}

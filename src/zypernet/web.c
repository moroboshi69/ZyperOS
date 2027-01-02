/* SPDX-License-Identifier: GPL-3.0-only */
#include "web.h"

#include <arpa/inet.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../captive.h"
#include "../httpd.h"
#include "../monoclock.h"
#include "../wipe.h"
#include "door.h"
#include "ws.h"

#define ASK_MS   5000L     /* a page says its key or its PIN at once */
#define ANSWER_MS 500L     /* a browser answers a close in a round trip */
#define TAKEN    "S{\"state\":\"taken\"}"
#define ASK      "S{\"state\":\"pin\"}"
#define KEPT     "/play/kept/"

/* One that is asked for its key or its PIN, or that was told why it cannot
 * play and has not closed yet */
typedef struct {
	int fd;
	struct in_addr from;
	long since;
	bool told;
	uint8_t in[64];
	size_t used;
} newcomer;

static web_page web;
static char authority[32], origin[48], policy[480];
static newcomer door[WEB_NEWCOMERS];

/* The direct link and the one at its door */
static struct {
	zn_direct *link;     /* NULL where there is none */
	bool up, seated;     /* a page is on it; and it is in */
	long since;          /* up since */
	struct in_addr kept; /* the phone that has the secure page (kept) */
	bool again, asked;   /* KEPT is to be said; SECURE was */
} direct;

/* ---- the socket ---------------------------------------------------------- */

/* A socket fresh from its 101 has room for a few bytes: one try, no wait.
 * NULL for no text, and 0 for no close. */
static void put(int fd, const char *text, unsigned code)
{
	uint8_t out[160];
	const size_t len = text ? strlen(text) : 0;
	size_t n = 0;

	if (len > 125) return;
	if (text) {
		n = ws_frame_head(out, 1, len);
		memcpy(out + n, text, len);
		n += len;
	}
	if (code) {
		n += ws_frame_head(out + n, 8, 2);
		out[n++] = (uint8_t)(code >> 8);
		out[n++] = (uint8_t)code;
	}
	(void)send(fd, out, n, MSG_DONTWAIT);
}

static void drop(newcomer *v)
{
	close(v->fd);
	v->fd = -1;
}

/* A free slot, or the one of a page that was told already: a crowd does not
 * keep a friend out for its half second. NULL for none. */
static newcomer *place(int fd, bool told)
{
	newcomer *v = NULL;

	for (int i = 0; i < WEB_NEWCOMERS; i++) {
		if (door[i].fd < 0) { v = &door[i]; break; }
		if (door[i].told && (!v || door[i].since < v->since)) v = &door[i];
	}
	if (!v) return NULL;
	if (v->fd >= 0) drop(v);
	*v = (newcomer){ .fd = fd, .told = told, .since = now_ms() };
	return v;
}

void web_tell(int fd, const char *text, unsigned code)
{
	uint8_t junk[512];

	put(fd, text, code);
	if (place(fd, true)) return;
	/* A crowd. Our side shuts first and what it sent is read away, so the
	 * socket ends with a FIN, not with a reset that could reach the browser
	 * before the text. */
	shutdown(fd, SHUT_WR);
	for (int i = 0; i < 8 && recv(fd, junk, sizeof junk, MSG_DONTWAIT) > 0; i++) ;
	close(fd);
}

/* A guest is in. A yes that another phone was given (kept) ends with that, as
 * nobody waits for that one any more. */
static void settle(struct in_addr guest)
{
	if (guest.s_addr == direct.kept.s_addr) return;
	direct.kept.s_addr = 0;
	direct.again = false;
}

static void seat(int fd, struct in_addr from, const uint8_t *sent, size_t n)
{
	if (web.seat(fd, from, sent, n)) settle(from);
	else web_tell(fd, TAKEN, 1000);
}

static void on_taken(int fd, void *ctx)
{
	struct sockaddr_in a = {0};
	socklen_t size = sizeof a;
	newcomer *v;

	(void)ctx;
	if (getpeername(fd, (struct sockaddr *)&a, &size)) { close(fd); return; }
	switch (door_now()) {
	case DOOR_OPEN:
		seat(fd, a.sin_addr, NULL, 0);
		return;
	case DOOR_ASKS:
		if ((v = place(fd, false))) {
			v->from = a.sin_addr;
			put(fd, ASK, 0);
			return;
		}
		break;
	case DOOR_SHUT:
		break;
	}
	web_tell(fd, TAKEN, 1000);
}

/* What one at the door said: NULL for one that may play, or what it is told */
static const char *knock(const uint8_t *said, size_t n)
{
	static char text[48];
	const int was = door_wrong();
	int left;
	const door_says says = door_knock((const char *)said, n, &left);

	/* Shut since it was asked: the place is another's */
	if (door_now() == DOOR_SHUT) return TAKEN;
	if (door_wrong() != was) {
		printf("WRONG %d\n", door_wrong());
		fprintf(stderr, "zypernet: a wrong PIN, %d in all%s\n", door_wrong(), left ? "" : ": no PIN is taken");
	}
	switch (says) {
	case DOOR_IN:
		return NULL;
	case DOOR_WRONG:
		snprintf(text, sizeof text, "S{\"state\":\"wrong\",\"left\":%d}", left);
		return text;
	case DOOR_CLOSED:
		break;
	}
	return "S{\"state\":\"closed\"}";
}

/* Its slot is free once it is in or told. One with the right PIN gets the key
 * for the next time, before the first word of the game: a page that is in comes
 * back with it after a link that dropped, and never with a PIN, which others
 * can close and which the next game has anew. */
static void answer(newcomer *v, const ws_msg *m, size_t used)
{
	const int fd = v->fd;
	const char *no = knock(m->data + 1, m->len - 1);
	char key[DOOR_KEY + 1], in[sizeof "S{\"state\":\"in\",\"key\":\"\"}" + DOOR_KEY];

	v->fd = -1;
	if (no) { web_tell(fd, no, 1000); return; }
	if (m->len - 1 == DOOR_PIN && door_key(key)) {
		snprintf(in, sizeof in, "S{\"state\":\"in\",\"key\":\"%s\"}", key);
		put(fd, in, 0);
	}
	seat(fd, v->from, v->in + used, v->used - used);
}

/* The bytes of one at the door, and its time. True when it moved. */
static bool attend(newcomer *v, long now)
{
	uint8_t junk[512];
	ssize_t got;
	ws_msg m;
	int used;

	got = v->told ? recv(v->fd, junk, sizeof junk, MSG_DONTWAIT) :
	                recv(v->fd, v->in + v->used, sizeof v->in - v->used, MSG_DONTWAIT);
	if (got == 0 || (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) { drop(v); return true; }
	if (v->told) {
		if (now - v->since >= ANSWER_MS) drop(v);
		return got > 0;
	}
	if (got > 0) v->used += (size_t)got;
	while ((used = ws_parse(v->in, v->used, &m)) > 0) {
		if (m.opcode == 8) { drop(v); return true; }
		/* The first answer counts and no other, however many came at once */
		if (m.opcode == 2 && m.len > 1 && m.data[0] == 'N') { answer(v, &m, (size_t)used); return true; }
		v->used -= (size_t)used;
		memmove(v->in, v->in + used, v->used);
	}
	if (used < 0 || v->used == sizeof v->in || now - v->since >= ASK_MS) {
		v->told = true;
		v->since = now;
		put(v->fd, NULL, 1008);
	}
	return got > 0;
}

/* ---- the direct link ------------------------------------------------------- */

void web_direct_done(const char *words)
{
	if (!direct.link) return;
	if (words) zn_direct_last(direct.link, words, strlen(words));
	zn_direct_again(direct.link);
	direct.up = direct.seated = false;
}

/* Its key let it reach us, and it says it again inside, as at every door. True
 * when it moved. */
static bool direct_poll(long now)
{
	uint8_t said[64];
	unsigned op;
	size_t n;
	int got;

	if (!direct.link) return false;
	if (door_now() == DOOR_SHUT && !direct.seated) {
		zn_direct_close(direct.link);      /* nobody comes in any more */
		direct.link = NULL;
		return true;
	}
	zn_direct_run(direct.link, now);
	if (direct.seated) return false;
	if (zn_direct_failed(direct.link)) { web_direct_done(NULL); return true; }
	if (!zn_direct_ready(direct.link)) { direct.up = false; return false; }
	if (!direct.up) {
		direct.up = true;
		direct.since = now;
		if (door_now() == DOOR_ASKS) {
			if (zn_direct_send(direct.link, 1, ASK, strlen(ASK)) != 1) web_direct_done(NULL);
			return true;
		}
	} else {
		if (now - direct.since >= ASK_MS) { web_direct_done(NULL); return true; }
		got = zn_direct_recv(direct.link, &op, said, sizeof said, &n);
		if (!got) return false;
		if (got < 0) { web_direct_done(NULL); return true; }
		if (op != 2 || n < 2 || said[0] != 'N') return true;
		const char *no = knock(said + 1, n - 1);
		if (no) { web_direct_done(no); return true; }
	}
	direct.seated = web.seat_direct(direct.link);
	if (direct.seated) {
		zn_direct_hold(direct.link);
		settle(zn_direct_guest(direct.link));
	} else web_direct_done(TAKEN);
	return true;
}

/* A phone on the handheld's own hotspot with the page from zyperos.com
 * (site/play/direct.js). iOS takes a network that gives its check no yes for
 * one without the internet and keeps mobile data as the way out, and Safari
 * gives WebRTC the way out alone. A page's own address still goes over the
 * hotspot, so the page asks for this one as soon as it is on the phone to
 * stay. 204 leaves the browser on that page. From then on this phone's check
 * gets the yes, and the launcher lets it join again, as a phone checks when it
 * joins. Every other phone's check, and every other check, leads to the page
 * as before. On somebody else's network such a check is not ours to answer,
 * and with a guest in, nobody waits for another phone. */
static void kept(httpd_req *r, const char *mark)
{
	char want[9];
	const uint8_t *print = direct.link ? zn_direct_print(direct.link) : NULL;
	struct in_addr phone;

	httpd_reply(r, 204, "text/plain", "", 0, "Cache-Control: no-store\r\n");
	if (!web.hotspot || !print || web.taken() || inet_pton(AF_INET, httpd_peer(r), &phone) != 1) return;
	/* The certificate's first digits, which are no secret */
	snprintf(want, sizeof want, "%02x%02x%02x%02x", print[0], print[1], print[2], print[3]);
	if (strcmp(mark, want)) return;
	if (direct.kept.s_addr != phone.s_addr) direct.again = true;
	direct.kept = phone;
	httpd_set_tag(r, 1);
}

/* Once the phone has the answer, and only once: Safari can ask twice. Not when
 * a guest came in meanwhile. */
static void answered(httpd_req *r, bool whole, void *ctx)
{
	(void)ctx;
	if (!whole || httpd_tag(r) != 1 || !direct.again || web.taken()) return;
	direct.again = false;
	printf("KEPT %s\n", httpd_peer(r));
}

static bool has_internet(httpd_req *r)
{
	struct in_addr phone;

	if (strcasecmp(httpd_header(r, "Host"), CAPTIVE_APPLE_HOST) || strcmp(httpd_path(r), CAPTIVE_APPLE_PATH) ||
	    !direct.kept.s_addr) return false;
	const bool yes = inet_pton(AF_INET, httpd_peer(r), &phone) == 1 && phone.s_addr == direct.kept.s_addr;
	fprintf(stderr, "zypernet: a phone asks for the internet: %s\n", yes ? "yes" : "no");
	return yes;
}

/* ---- the page ------------------------------------------------------------ */

static const char *type_of(const char *name)
{
	static const struct { const char *end, *type; } types[] = {
		{ ".html", "text/html; charset=utf-8" }, { ".css", "text/css; charset=utf-8" },
		{ ".js", "text/javascript; charset=utf-8" }, { ".wasm", "application/wasm" },
		{ ".svg", "image/svg+xml" }, { ".png", "image/png" }, { ".ttf", "font/ttf" },
	};
	const char *dot = strrchr(name, '.');

	for (unsigned i = 0; dot && i < sizeof types / sizeof *types; i++)
		if (!strcmp(dot, types[i].end)) return types[i].type;
	return NULL;
}

/* A file of the page's own: one plain name, and a regular file, never a link.
 * Nothing else under the root is to be served. */
static bool file(httpd_req *r, const char *folder, const char *name)
{
	char path[1024];
	struct stat st;
	const char *type = type_of(name);
	const int n = snprintf(path, sizeof path, "%s/%s/%s", web.root, folder, name);

	if (!type || n < 0 || (size_t)n >= sizeof path || lstat(path, &st) || !S_ISREG(st.st_mode)) return false;
	httpd_reply_static(r, path, type);
	return true;
}

static void page(httpd_req *r, const char *path)
{
	const char *name = path[6] ? path + 6 : "index.html";

	if (*name == '.' || strlen(name) > 96 ||
	    name[strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-_")]) {
		httpd_reply_status(r, 404, "no");
	} else if (!strcmp(name, "host.js")) {
		/* What the handheld plays, before the page asks for anything */
		const char *say = web.ds ? "window.ZYPERNET = { ds: true };\n" : "window.ZYPERNET = { ds: false };\n";
		httpd_reply(r, 200, type_of(name), say, strlen(say), NULL);
	} else if (!strcmp(name, "theme.css")) {
		/* One file wherever the launcher writes it. With none the page
		 * wears its own colors. */
		if (!web.theme || access(web.theme, R_OK)) httpd_reply(r, 200, type_of(name), "", 0, NULL);
		else httpd_reply_static(r, web.theme, type_of(name));
	} else if (!file(r, "play", name) && !(web.ds && file(r, "ds", name)) && !(!strcmp(name, "zyper.svg") && file(r, ".", name))) {
		httpd_reply_status(r, 404, "no");
	}
}

/* The handshake (RFC 6455, 4.2). Every browser sends an Origin, so none is
 * not a browser on the page either. */
static void upgrade(httpd_req *r)
{
	const char *from = httpd_header(r, "Origin"), *up = httpd_header(r, "Upgrade");
	const char *key = httpd_header(r, "Sec-WebSocket-Key"), *ver = httpd_header(r, "Sec-WebSocket-Version");
	char accept[29], extra[160];

	if (!from || strcmp(from, origin)) { httpd_reply_status(r, 403, "only the page may open this"); return; }
	if (!up || strcasecmp(up, "websocket") || !ver || strcmp(ver, "13") ||
	    !key || strlen(key) != 24 || !ws_accept_key(key, accept)) {
		httpd_reply_status(r, 400, "not a WebSocket request");
		return;
	}
	snprintf(extra, sizeof extra, "Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n", accept);
	httpd_reply_upgrade(r, extra, on_taken, NULL);
}

/* A page whose browser is too slow for a DS of its own, before it joins: is
 * there another way? The page from the secure address is, where the link for it
 * is open. The launcher then shows the code for it. */
static void slow(httpd_req *r)
{
	const char *from = httpd_header(r, "Origin");

	if (!from || strcmp(from, origin)) { httpd_reply_status(r, 403, "only the page may ask this"); return; }
	if (direct.link && !direct.asked) {
		direct.asked = true;
		puts("SECURE");
	}
	httpd_reply(r, 200, "text/plain; charset=utf-8", direct.link ? "scan" : "slow", 4, "Cache-Control: no-store\r\n");
}

/* Whether that address is of the network it listens on */
static bool near(const char *peer)
{
	struct in_addr from;

	return peer && inet_pton(AF_INET, peer, &from) == 1 && !((from.s_addr ^ web.own.s_addr) & web.mask.s_addr);
}

static void request(httpd_req *r, bool done, void *ctx)
{
	const char *path = httpd_path(r), *peer = httpd_peer(r);
	char name[24];

	(void)ctx;
	if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
	if (!near(peer)) {
		httpd_reply_status(r, 403, "only this network may open this");
		return;
	}
	/* A name of the handheld's, or a phone that looks for the internet. The
	 * browser carries what is after "#" over to the page. */
	if (!captive_host_is(httpd_header(r, "Host"), inet_ntop(AF_INET, &web.own, name, sizeof name))) {
		char way[128];
		if (has_internet(r)) {
			httpd_reply(r, 200, "text/html", CAPTIVE_APPLE_YES, strlen(CAPTIVE_APPLE_YES), "Cache-Control: no-store\r\n");
			return;
		}
		captive_way(way, sizeof way, authority, "/play/");
		httpd_reply(r, 302, "text/plain; charset=utf-8", "", 0, way);
	} else if (web.ds && !strcmp(path, "/play/slow") && !strcmp(httpd_method(r), "POST")) {
		slow(r);
	} else if (strcmp(httpd_method(r), "GET")) {
		httpd_reply_status(r, 405, "GET only");
	} else if (!strcmp(path, "/") || !strcmp(path, "/play")) {
		httpd_reply(r, 302, "text/plain; charset=utf-8", "", 0, "Location: /play/\r\n");
	} else if (!strcmp(path, "/play/ws")) {
		upgrade(r);
	} else if (!strcmp(path, "/i18n.js")) {
		char words[24];
		snprintf(words, sizeof words, "%s.js", web.lang);
		if (!file(r, "i18n", words) && !file(r, "i18n", "en.js")) httpd_reply_status(r, 404, "no");
	} else if (!strncmp(path, KEPT, strlen(KEPT))) {
		kept(r, path + strlen(KEPT));
	} else if (!strncmp(path, "/play/", 6)) {
		page(r, path);
	} else {
		httpd_reply_status(r, 404, "no");
	}
}

/* ---- the loop's side ------------------------------------------------------ */

bool web_open(const web_page *page)
{
	static const int ports[] = { 80, 56396 };
	char ip[INET_ADDRSTRLEN], line[DOOR_LINE], key[DOOR_KEY + 1];

	web = *page;
	memset(&direct, 0, sizeof direct);
	for (int i = 0; i < WEB_NEWCOMERS; i++) door[i].fd = -1;
	/* A language is a name in a path */
	if (!web.lang || !*web.lang || strlen(web.lang) > 15 ||
	    web.lang[strspn(web.lang, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-")]) web.lang = "en";
	if (!inet_ntop(AF_INET, &web.own, ip, sizeof ip) ||
	    !httpd_start_on(ip, web.port < 0 ? ports : &web.port, web.port < 0 ? 2 : 1)) return false;
	captive_typed(authority, sizeof authority, ip, httpd_port());
	snprintf(origin, sizeof origin, "http://%s", authority);
	snprintf(policy, sizeof policy,
	         "Content-Security-Policy: default-src 'self'; connect-src 'self' ws://%s; "
	         "script-src 'self' 'wasm-unsafe-eval'; style-src 'self' 'unsafe-inline'; "
	         "img-src 'self' data:; worker-src 'self'; frame-ancestors 'none'; base-uri 'none'; "
	         "object-src 'none'\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n", authority);
	httpd_always(policy);
	printf("PORT %d\n", httpd_port());
	if (web.seat_direct && web.local && door_key(key)) direct.link = zn_direct_open(web.own, 0, key);
	if (direct.link) {
		const uint8_t *print = zn_direct_print(direct.link);

		printf("DIRECT %d ", zn_direct_port(direct.link));
		for (int i = 0; i < 32; i++) printf("%02x", print[i]);
		printf(" %s\n", key);
	}
	wipe(key, sizeof key);
	if (door_now() == DOOR_ASKS) {
		door_line(line);
		printf("DOOR %s\n", line);
		wipe(line, sizeof line);
	} else puts("OPEN");
	return true;
}

void web_close(void)
{
	for (int i = 0; i < WEB_NEWCOMERS; i++)
		if (door[i].fd >= 0) drop(&door[i]);
	zn_direct_close(direct.link);
	direct.link = NULL;
	httpd_stop();
}

bool web_poll(bool listener, long now)
{
	bool moved = (listener || httpd_conn_count()) && httpd_poll(request, answered, NULL) > 0;

	for (int i = 0; i < WEB_NEWCOMERS; i++)
		if (door[i].fd >= 0 && attend(&door[i], now)) moved = true;
	if (direct_poll(now)) moved = true;
	return moved;
}

int web_wait(struct pollfd *p)
{
	int n = 1;

	p[0] = (struct pollfd){ httpd_fd(), POLLIN, 0 };
	for (int i = 0; i < WEB_NEWCOMERS; i++)
		if (door[i].fd >= 0) p[n++] = (struct pollfd){ door[i].fd, POLLIN, 0 };
	if (direct.link) p[n++] = (struct pollfd){ zn_direct_fd(direct.link), zn_direct_events(direct.link), 0 };
	return n;
}

bool web_busy(void) { return httpd_conn_count() > 0; }
int web_tick(void) { return direct.link ? zn_direct_wait(direct.link) : INT_MAX; }

long web_due(void)
{
	long due = LONG_MAX;

	for (int i = 0; i < WEB_NEWCOMERS; i++) {
		if (door[i].fd < 0) continue;
		const long end = door[i].since + (door[i].told ? ANSWER_MS : ASK_MS);
		if (end < due) due = end;
	}
	return due;
}

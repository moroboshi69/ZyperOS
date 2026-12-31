/* SPDX-License-Identifier: MIT */
/* Network: one small text fetched from the internet, with every state on
 * the way said in full.
 *
 * The manifest asks for the internet with a reason (`asks internet`), and
 * the app asks zy_allowed before it opens a socket: a player who said no
 * is told so, and nothing is tried. A fetches the text at the address, B
 * stops a fetch, and X is Details, with Change Address in it.
 *
 * With no network nothing is tried either: the app says so, and the menu
 * over it has Turn On Wi-Fi (zy_net_wanted). Once there is one (ZY_EV_NET)
 * the fetch the player asked for starts.
 *
 * No frame waits for the network. libzyper has no call for a fetch, so this
 * one is the smallest honest thing the box allows: a thread of the app's
 * own, plain POSIX sockets that never block for longer than a tenth of a
 * second, a time-out of its own, and the result handed to the frame loop
 * through one flag. The loop draws every frame meanwhile: a ring that
 * turns, a line more once the answer is slow, and B to stop.
 *
 * It fetches over plain HTTP alone, so that every step of it can be read
 * here: an address that answers only over HTTPS is said as that. An app
 * that needs HTTPS uses libcurl, which every image has, with zy_ca_file's
 * certificates. README.md has the limits whole. */
#include <SDL.h>
#include <zyper/zyper.h>
#include <zyper/tokens.h>

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#define ADDRESS_NAME "address"
#define ADDRESS      "http://example.com/"
#define TEXT_MOST    1024      /* the bytes of the text that are kept and shown */
#define TIMEOUT_MS   10000     /* from A to the whole answer, by the clock */
#define SLOW_MS      3000      /* after this the wait is said in seconds */
#define PIECE_MS     100       /* the longest the thread sleeps before it looks whether it was left */

/* A send to a server that has gone is an error to read, never a signal
 * that ends the app: Linux says so a send, a Mac a socket */
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

/* Where the screen is. The thread's results are the ones from FETCHED on. */
enum { IDLE, NO_WIFI, WAITING, FETCHED, NOT_ALLOWED, NO_NETWORK, NOT_THERE, TIMED_OUT, HTTPS_ONLY, BAD_ADDRESS, BAD_ANSWER, STOPPED };

/* Whose a fetch is: the thread's while it runs; the app's once it is done,
 * to read and to free; or left, by an app that stopped caring, and then
 * the thread's to free at its end. The one thing both threads write, each
 * with one exchange, and the rule on both sides is the same: whoever gives
 * the fetch away with its exchange never touches it again, not to read a
 * field either, since the other side may free it in that moment. */
enum { RUNS, DONE, LEFT };

/* One fetch. The app fills the first three and starts the thread, which
 * alone touches the rest until it says DONE. The thread's handle is not in
 * here: it is the app's alone (struct state), so the app joins the thread
 * or lets it go with nothing of a fetch it has given away. */
struct fetch {
	char host[128], port[8], path[256];
	atomic_int owner;
	Uint32 began;          /* by SDL's clock: the time-out is real time */
	int  result;           /* the state it ended in */
	char text[TEXT_MOST + 1];
};

/* Wait for the socket to be readable or writable, a piece at a time: 0
 * once it is, or the state the fetch ends in */
static int ready(struct fetch *f, int fd, short what)
{
	struct pollfd p = { fd, what, 0 };

	for (;;) {
		if (atomic_load(&f->owner) == LEFT) return STOPPED;
		if (SDL_GetTicks() - f->began >= TIMEOUT_MS) return TIMED_OUT;
		if (poll(&p, 1, PIECE_MS) > 0) return 0;
	}
}

static int state_of(int err)
{
	if (err == EPERM || err == EACCES) return NOT_ALLOWED;   /* the box's own no to a socket */
	if (err == ECONNREFUSED) return NOT_THERE;
	if (err == ETIMEDOUT) return TIMED_OUT;
	return NO_NETWORK;
}

/* A socket connected to the server, or -1 with the state in *why */
static int connected(struct fetch *f, int *why)
{
	const struct addrinfo hints = { .ai_socktype = SOCK_STREAM };
	struct addrinfo *list = NULL, *a;
	int fd = -1;

	*why = NO_NETWORK;
	/* The one call here that cannot be hurried or stopped: the C library
	 * asks the name servers in its own time */
	if (getaddrinfo(f->host, f->port, &hints, &list) != 0) return -1;
	for (a = list; a && fd < 0 && *why != STOPPED; a = a->ai_next) {
		int err = 0;
		socklen_t n = sizeof err;

		if ((fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol)) < 0) {
			*why = state_of(errno);
			continue;
		}
		fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
		setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &(int){ 1 }, sizeof(int));
#endif
		if (connect(fd, a->ai_addr, a->ai_addrlen) != 0 && errno != EINPROGRESS) err = errno;
		else if ((*why = ready(f, fd, POLLOUT)) != 0) err = -1;
		else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &n) != 0) err = errno;
		if (err > 0) *why = state_of(err);
		if (err) {
			close(fd);
			fd = -1;
		}
	}
	freeaddrinfo(list);
	return fd;
}

/* The answer's text into f->text: what follows the header, to TEXT_MOST
 * bytes, with nothing in it that is not text */
static int answer(struct fetch *f, char *got)
{
	char *body = strstr(got, "\r\n\r\n"), *line;
	int status = 0;
	size_t k, n;

	if (sscanf(got, "HTTP/%*d.%*d %d", &status) != 1 || !body) return BAD_ANSWER;
	*body = '\0';
	if (status / 100 == 3) {
		/* Sent on to another address: to HTTPS, as most servers do now */
		for (line = got; (line = strstr(line, "\r\n")); )
			if (strncasecmp(line += 2, "location: https:", 16) == 0) return HTTPS_ONLY;
	}
	if (status != 200) return BAD_ANSWER;
	n = strlen(body += 4);
	if (n > TEXT_MOST) {
		/* A longer text is cut, at a whole character */
		for (n = TEXT_MOST; n && ((unsigned char)body[n] & 0xc0) == 0x80; n--) {}
	}
	memcpy(f->text, body, n);
	f->text[n] = '\0';
	for (k = 0; k < n; k++)
		if ((unsigned char)f->text[k] < ' ' && f->text[k] != '\n') f->text[k] = ' ';
	return FETCHED;
}

/* The fetch, on its own thread: HTTP 1.0, one request, the server closes */
static void *fetch_run(void *arg)
{
	struct fetch *f = arg;
	char ask[512], got[TEXT_MOST + 2048];
	size_t have = 0;
	int fd, why = 0, n;

	f->began = SDL_GetTicks();
	if ((fd = connected(f, &why)) >= 0) {
		n = snprintf(ask, sizeof ask, "GET %s HTTP/1.0\r\nHost: %s\r\nAccept: text/plain\r\nConnection: close\r\n\r\n", f->path, f->host);
		if ((why = ready(f, fd, POLLOUT)) == 0 && send(fd, ask, (size_t)n, MSG_NOSIGNAL) != n) why = NO_NETWORK;
		while (!why && have < sizeof got - 1 && (why = ready(f, fd, POLLIN)) == 0) {
			const ssize_t r = recv(fd, got + have, sizeof got - 1 - have, 0);

			if (r == 0) break;
			if (r < 0 && errno != EAGAIN && errno != EINTR) why = state_of(errno);
			if (r > 0) have += (size_t)r;
		}
		close(fd);
		got[have] = '\0';
		if (!why) why = answer(f, got);
	}
	f->result = why;
	/* Done, and the app's from this exchange on: nothing of it is touched
	 * here after it (the app joins this thread before it frees it). Where
	 * the app left it first the exchange fails, the fetch is this thread's
	 * own, and freeing it is all that is left. */
	if (!atomic_compare_exchange_strong(&f->owner, &(int){ RUNS }, DONE)) free(f);
	return NULL;
}

/* What the app keeps between frames */
struct state {
	int  at;                    /* IDLE, WAITING, or how the last fetch ended */
	char address[160];
	struct fetch *job;          /* the fetch at work; NULL for none */
	pthread_t thread;           /* and its thread, to join or to let go */
	unsigned since;             /* when the fetch began, by zy_time */
	char text[TEXT_MOST + 1];
	bool menu;                  /* the menu over the app turns Wi-Fi on (NO_WIFI) */
};

/* `address` into the thread's three parts; false for one this example does
 * not fetch. *tls: it names HTTPS. */
static bool parted(const char *address, struct fetch *f, bool *tls)
{
	char path[160] = "/";

	*tls = strncmp(address, "https://", 8) == 0;
	snprintf(f->port, sizeof f->port, "80");
	if (sscanf(address, "http://%127[^/:]:%7[0-9]%159s", f->host, f->port, path) < 2 &&
	    sscanf(address, "http://%127[^/:]%159s", f->host, path) < 1)
		return false;
	snprintf(f->path, sizeof f->path, "%s", path);
	return path[0] == '/';
}

static void fetch_start(zy_app *app, struct state *st)
{
	struct fetch *f;
	bool tls;

	/* The player's answer first: with a no, no socket is opened at all */
	if (!zy_allowed(app, "internet")) { st->at = NOT_ALLOWED; return; }
	/* No network: the menu over the app gets the system's row for one */
	if (zy_net(app) == ZY_NET_OFF || zy_net(app) == ZY_NET_DOWN) {
		st->at = NO_WIFI;
		st->menu = zy_net_wanted(app, true);
		return;
	}
	if (st->at == NO_WIFI) zy_net_wanted(app, false);
	if (st->job || !(f = calloc(1, sizeof *f))) return;
	if (!parted(st->address, f, &tls)) {
		st->at = tls ? HTTPS_ONLY : BAD_ADDRESS;
	} else if (pthread_create(&st->thread, NULL, fetch_run, f) == 0) {
		st->job = f;
		st->at = WAITING;
		st->since = zy_time(app);
		zy_sound(app, ZY_SOUND_ACCEPT);
		return;
	}
	free(f);
}

/* Once a frame: the result taken where the thread has one. It never waits. */
static void fetch_look(zy_app *app, struct state *st)
{
	struct fetch *f = st->job;

	if (!f || atomic_load(&f->owner) != DONE) return;
	pthread_join(st->thread, NULL);
	st->at = f->result;
	snprintf(st->text, sizeof st->text, "%s", f->text);
	free(f);
	st->job = NULL;
	zy_sound(app, st->at == FETCHED ? ZY_SOUND_REWARD : ZY_SOUND_DENY);
	/* For a script: `until fetched` waits for this, however long it took */
	zy_mark(app, "fetched");
}

/* B, or the app's end. The fetch is left to its thread, which sees it
 * within PIECE_MS (later while it still asks the name servers), ends and
 * frees it: nobody waits for it, and A can start another at once.
 *
 * Once the exchange has given the fetch away, `f` may be freed at any
 * moment, so nothing after it reads `f`: the thread is let go by the
 * handle the app keeps. A thread let go may have ended already; that is
 * allowed for one that was not joined. */
static void fetch_stop(struct state *st)
{
	struct fetch *f = st->job;

	if (!f) return;
	st->job = NULL;
	st->at = IDLE;
	if (atomic_compare_exchange_strong(&f->owner, &(int){ RUNS }, LEFT)) {
		pthread_detach(st->thread);
		return;
	}
	/* It was done in this very moment, and is the app's: taken as a
	 * result is, and not shown */
	pthread_join(st->thread, NULL);
	free(f);
}

static void draw(zy_app *app, const struct state *st)
{
	const zy_theme *t = zy_theme_of(app);
	const int w = zy_screen_of(app)->units_w, room = w - 2 * ZY_MARGIN;
	const zy_hint idle[] = { { ZY_A, zy_tr(app, "fetch") }, { ZY_X, zy_details_word(app) } };
	const zy_hint busy[] = { { ZY_B, zy_tr(app, "stop") } };
	const unsigned waited = zy_time(app) - st->since;
	const char *says;
	int tw, y = ZY_SPACE_5, foot;

	SDL_SetRenderDrawColor(zy_renderer(app), t->ground.r, t->ground.g, t->ground.b, 255);
	SDL_RenderClear(zy_renderer(app));
	zy_statusbar(app);
	zy_text_size(app, ZY_TEXT_TITLE, zy_tr(app, "title"), &tw, NULL);
	zy_text(app, ZY_TEXT_TITLE, (w - tw) / 2, y, t->text, zy_tr(app, "title"));
	y += ZY_LINE_TITLE + ZY_SECTION;
	/* The address is data: cut where it is longer than the screen */
	zy_text_fit(app, ZY_TEXT_META, ZY_MARGIN, y, room, t->text_dim, st->address, ZY_FIT_ELLIPSIS);
	y += ZY_LINE_META + ZY_SECTION;
	foot = st->at == WAITING ? zy_legend(app, busy, 1) : zy_legend(app, idle, 2);

	switch (st->at) {
	case WAITING:
		/* A ring that turns by the library's clock, so every frame is
		 * new; and a line more once the answer is slow */
		zy_ring(app, ZY_MARGIN + 28, y + 28, 28, 6, (float)(waited % 1000) * 0.36f, (float)(waited % 1000) * 0.36f + 270, t->accent_ink);
		zy_text(app, ZY_TEXT_MENU, ZY_MARGIN + 56 + ZY_SPACE_3, y + 28 - ZY_TYPE_MENU * 2 / 5, t->text, zy_tr(app, "waiting"));
		if (waited >= SLOW_MS)
			zy_text_box(app, ZY_TEXT_META, ZY_MARGIN, y + 56 + ZY_SECTION, room, ZY_TEXT_LEFT, t->text_soft, zy_tr(app, "slow"));
		return;
	case FETCHED:
		/* The text on a panel of its own, as many lines as there is room
		 * for over the legend, the last cut with the sign */
		zy_fill_round(app, ZY_MARGIN - ZY_SPACE_3, y, w - 2 * (ZY_MARGIN - ZY_SPACE_3), foot - ZY_FOOT_GAP - y, ZY_RADIUS_CARD, t->surface);
		zy_text_lines(app, ZY_TEXT_META, ZY_MARGIN, y + ZY_SPACE_3, room, (foot - ZY_FOOT_GAP - y - 2 * ZY_SPACE_3) / ZY_LINE_META,
		              ZY_TEXT_LEFT, t->text, st->text);
		return;
	case IDLE: says = zy_tr(app, "idle"); break;
	case NO_WIFI: says = st->menu ? zy_tr(app, "said.menu") : zy_tr(app, "said.wifi"); break;
	case NOT_ALLOWED: says = zy_tr(app, "said.denied"); break;
	case NO_NETWORK: says = zy_tr(app, "said.network"); break;
	case NOT_THERE: says = zy_tr(app, "said.nobody"); break;
	case TIMED_OUT: says = zy_tr(app, "said.late"); break;
	case HTTPS_ONLY: says = zy_tr(app, "said.https"); break;
	case BAD_ADDRESS: says = zy_tr(app, "said.address"); break;
	default: says = zy_tr(app, "said.answer"); break;
	}
	zy_text_box(app, ZY_TEXT_MENU, ZY_MARGIN, y, room, ZY_TEXT_LEFT, st->at == IDLE ? t->text_soft : t->text, says);
}

/* Details: the address, typed on the system's keyboard and kept */
static void details(zy_app *app, struct state *st)
{
	const char *const rows[] = { zy_tr(app, "address.heading") };
	const zy_details_menu menu = { .heading = zy_tr(app, "title"), .rows = rows, .n = 1 };
	const zy_typing typing = { .heading = rows[0], .text = st->address, .room = sizeof st->address, .start = st->address,
		                   .refuse = " ", .most = 120 };

	if (zy_details(app, &menu) != 0 || !zy_type(app, &typing)) return;
	zy_save(app, ADDRESS_NAME, st->address, strlen(st->address));
	if (st->at == NO_WIFI) zy_net_wanted(app, false);
	st->at = IDLE;
}

int main(int argc, char **argv)
{
	const zy_config config = { .api = 1, .title = "Network" };
	zy_app *app = zy_open(&config);
	struct state st = { .at = IDLE, .address = ADDRESS };
	bool running = true, asked_details = false;
	zy_event ev;
	size_t n;

	(void)argc;
	(void)argv;
	if (!app) return 1;
	/* The address the player typed the last time, where there is one */
	if (zy_load(app, ADDRESS_NAME, st.address, sizeof st.address - 1, &n) && n) st.address[n] = '\0';
	else snprintf(st.address, sizeof st.address, "%s", ADDRESS);

	while (running) {
		while (zy_poll(app, &ev)) {
			if (ev.type == ZY_EV_QUIT) running = false;
			if (ev.type == ZY_EV_NET && st.at == NO_WIFI) fetch_start(app, &st);
			if (ev.type != ZY_EV_DOWN) continue;
			if (st.at == WAITING) {
				if (ev.button == ZY_B) {
					fetch_stop(&st);
					zy_sound(app, ZY_SOUND_BACK);
				}
			} else if (ev.button == ZY_A) {
				fetch_start(app, &st);
			} else if (ev.button == ZY_X) {
				asked_details = true;
			}
		}
		fetch_look(app, &st);
		draw(app, &st);
		if (asked_details) {
			asked_details = false;
			details(app, &st);
			draw(app, &st);
		}
		zy_present(app);
	}
	/* A fetch at work is left and not waited for: the system gives an app
	 * 2 s to leave, and a thread ends with its program */
	fetch_stop(&st);
	zy_close(app);
	return 0;
}

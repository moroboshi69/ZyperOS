/* SPDX-License-Identifier: GPL-3.0-only */
/* p2d: NES player 2 in a browser.
 *
 * A friend on the Wi-Fi network the handheld has joined, on its hotspot, or
 * a laptop on its USB cable opens a page, and the page in their browser shows
 * the game and is player 2's pad. The launcher starts this for that, once
 * Diatom has made the share (src/zypernet/gameshare.h), and stops it with SIGTERM:
 *
 *     p2d --root DIR --share PATH --addr IP [--port N] [--dns] [--dns-port N]
 *         [--lang CODE] [--theme PATH] [--moves] [--pin DIGITS [--wrong PATH]]
 *
 * It serves DIR/play/ over plain HTTP, and DIR/i18n/CODE.js as /i18n.js, the
 * page's words in the handheld's language, and PATH as /play/theme.css, the
 * handheld's look (src/webtheme.h), read afresh at each request so a page
 * reload after a theme change has the new one; with no --theme, or no file,
 * that is a 404 and the page keeps its own tokens. One WebSocket on /p2ws per
 * browser: the frames out (codec.h; with --moves the frames with moves, for
 * a system whose picture scrolls or holds more than 256 colors), the acks
 * and the pad in (guest.h).
 *
 * The share says what the system gives a guest (gameshare.h): its buttons and
 * how many play at once, the NES's 0x01FD and 2. Up to players-1 browsers
 * play together, each on a port of its own and told so with its player's
 * number and the buttons: the first is player 2, a newcomer takes the lowest
 * free port, and one that comes when every port is in use is told it is
 * taken and closed. Each has its own pad, its own chain of frames (its own
 * encoder) and every rule here for itself. With --dns it is the hotspot's
 * DNS too, every name the Pixel's (captive.h), so a phone's internet check
 * lands here and is sent to the page. It listens on --addr alone: on the
 * cable the Pixel's Wi-Fi may still be on a home or public network, and a
 * client there is not to reach it at the Pixel's address on that network.
 * Its replies say the page is never to be drawn
 * inside another site's (frame-ancestors), so a site in another of the
 * laptop's tabs cannot hold player 2's place in a hidden frame.
 *
 * Its own process, so the network is on neither the game's thread nor the
 * launcher's frame loop; nice(5), so both come first. The video worker reads
 * and compresses one picture at a time. The socket loop never waits for
 * compression. It moves the HTTP server, the guests, the share and the
 * DNS socket along. Guest buttons wake poll() straight away. While a page
 * loads or media is wanted, check for work every 2 ms. No guest, or only
 * pads: wait for input, a connection, DNS or the next deadline.
 *
 * It ends by itself with the game: Diatom clears the share's magic and
 * removes the file when player 2 goes off or the game ends, so either one is
 * the game ending, however it ended, and the guests are told "ended". A
 * SIGTERM with the share still there is the handheld turning Player 2 off
 * while the game goes on, and they are told "stopped": the page keeps
 * trying, and comes back if it is turned on again.
 *
 * With --pin (the network the handheld has joined, where anyone on it could
 * open the page), a browser plays only once it has sent the game's PIN: the
 * door, below and in door.h, with the wrong PINs for that PIN counted in
 * --wrong's file across p2d's starts. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>

#include <zlib.h>

#include "../captive.h"
#include "../captivedns.h"
#include "../httpd.h"
#include "../monoclock.h"
#include "gameshare.h"
#include "codec.h"
#include "door.h"
#include "guest.h"
#include "sound.h"
#include "ws.h"
#include "video.h"

#define SOUND_SAID    6      /* the times a player's sound goes on or off in the log */
#define REFUSING      3      /* slots for newcomers being told every port is taken */
#define GUESTS        (ZN_SHARE_GUESTS + REFUSING)
#define SHARE_WAIT_MS 5000   /* the launcher sends SETPLAYER2 just before it starts p2d */
#define SHARE_LOOK_MS 100    /* how often the share is looked at for its end */
#define BEAT_MS       50     /* Diatom lets the pad go 500 ms after the last beat */
#define PAD_QUIET_MS  1000   /* the page repeats a held pad every 100 ms */
#define EXIT_MS       500    /* for the guests to hear "ended" before p2d goes */
#define IDLE_MS       2

static const char *g_root, *g_share_path, *g_addr, *g_lang = "en", *g_theme;
static bool g_moves;               /* --moves: the frames with moves (codec.h) */
static int g_port = 80, g_dns_port = 53;
static bool g_want_dns;

static zn_share_head *g_share;          /* mapped read-write: p2d writes the pad */
static int g_share_fd = -1;
static struct stat g_share_st;     /* the file it was, to tell it from a new one */

/* The system's, from the share once it is open */
static bool g_no_picture;
static uint32_t g_buttons;         /* the RetroPad bits a guest may press */
static int g_places;               /* players - 1: the guests' ports */
static long g_start_ms;            /* when p2d started, for the log's times */
/* The loop's pass before this one (ms, as now_ms()): a rule that fires in
 * this pass was not due then, so the log says both and each rule's time is
 * read from p2d's own clock however late a busy machine ran this pass */
static long g_pass_before;

static guest g_guest[GUESTS];
static int g_nguests;              /* slots in use: a guest a port, and REFUSING */

/* The door (--pin). A socket after its 101 is asked for the PIN,
 * S{"state":"pin"}, and plays once it has sent it ('N', guest.h): nothing
 * goes to it and nothing it sends is read before, the share's guests bit
 * included. The page sends the PIN its link carried after "#" or the one
 * typed on its gate, and closes its socket while the gate is up; one that
 * says nothing at the door for DOOR_MS is closed, so a few sockets that never
 * knock cannot hold every slot. Who comes in is door.h's: a wrong PIN is
 * told how many tries are left, S{"state":"wrong","left":N}; an address
 * that waits after DOOR_TRIES wrong ones in a row is S{"state":"locked"};
 * and after DOOR_MAX wrong ones in all for the PIN, S{"state":"closed"},
 * until the launcher makes a new one. Each is closed after it is told. The
 * count for the PIN goes into --wrong's file at each wrong one. No PIN is
 * ever in p2d's log. */
#define PIN_MAX    GUEST_PIN_MAX
#define DOOR_MS    5000L

static char g_pin[PIN_MAX + 1];    /* "" for no door */
static const char *g_wrong_path;   /* --wrong: the count for the PIN, kept */
static bool g_door[GUESTS];        /* the slot's socket is at the door */
static long g_door_ms[GUESTS];     /* since when */
static door_peer g_peer[GUESTS];   /* from which address, at the door or in */

/* A guest's place in the game: port k+1, pad[k] in the share, player k+2 to
 * the page. Each its own encoder, so its chain of deltas is the frames it
 * was sent and no other guest's. */
typedef struct {
	int      guest;                /* the slot playing it, -1 for none */
	zn_pic_enc *enc;
	uint64_t chain;                /* new seat, KEY or visibility change */
	uint32_t cost_us;              /* last read and encode time */
	uint32_t pad;                  /* what it holds, within g_buttons */
	long     pad_ms;               /* its last 'P' */
	/* What it was sent since `sent_ms`, for the log's line (RATE_MS) */
	long     sent_ms;
	unsigned sent_frames;
	unsigned long sent_bytes;
	uint32_t sent_from;            /* the game's frame number then */
	/* The game's sound, once it asked ('U'): its own place in the share's
	 * ring, and the packer's state */
	bool     sound;
	bool     sound_new;            /* the next piece is the first: the page queues afresh */
	uint32_t sound_at;
	unsigned sound_said;           /* the changes the log has: a page may change it without end */
	zn_snd    snd;
} place;

/* How often the log says what a player was sent: its frames, the frames the
 * game drew meanwhile and the bytes, which is what the link carried. One
 * line every ten seconds while frames go, and nothing of who it is. */
#define RATE_MS 10000

static place g_place[ZN_SHARE_GUESTS];

static int      g_encoding = -1, g_next;
static uint64_t g_chain;           /* seat and delta chain of that job */

static uint8_t g_ip[4];

static volatile sig_atomic_t g_term;

static void on_term(int sig)
{
	(void)sig;
	g_term = 1;
}

/* ---- the share ---------------------------------------------------------- */

/* The share, open and mapped once Diatom has made it whole; false until then */
static bool share_open(void)
{
	struct stat st;
	zn_share_head *hd;
	int fd = open(g_share_path, O_RDWR | O_CLOEXEC);

	if (fd < 0) return false;
	if (fstat(fd, &st) != 0 || st.st_size < (off_t)ZN_SHARE_SIZE) {
		close(fd);
		return false;
	}
	hd = mmap(NULL, ZN_SHARE_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (hd == MAP_FAILED) {
		close(fd);
		return false;
	}
	/* Diatom writes the magic last (gameshare.h), so with it the rest is there */
	if (__atomic_load_n(&hd->magic, __ATOMIC_ACQUIRE) != ZN_SHARE_MAGIC ||
	    hd->version != ZN_SHARE_VERSION) {
		munmap(hd, ZN_SHARE_SIZE);
		close(fd);
		return false;
	}
	g_share = hd;
	g_share_fd = fd;
	g_share_st = st;
	return true;
}

/* The game is over: the magic cleared, or the file gone from its name (a
 * file at that name now is another game's) */
static bool share_ended(void)
{
	struct stat st;

	if (__atomic_load_n(&g_share->magic, __ATOMIC_ACQUIRE) != ZN_SHARE_MAGIC) return true;
	if (fstat(g_share_fd, &st) != 0 || st.st_nlink == 0) return true;
	if (stat(g_share_path, &st) != 0) return true;
	return st.st_ino != g_share_st.st_ino || st.st_dev != g_share_st.st_dev;
}

/* Ask for pictures only after admission. The quickest visible receiver
 * sets the pace. With every receiver blocked, the GPU can skip new copies
 * entirely until the socket drains or a real ACK frees a slot. */
static void demand(void)
{
	uint32_t flags = ZN_SHARE_INPUT, interval = UINT32_MAX;
	for (int k = 0; k < g_places; k++) {
		const place *pl = &g_place[k];
		if (pl->guest < 0) continue;
		const guest *g = &g_guest[pl->guest];
		if (pl->sound) flags |= ZN_SHARE_AUDIO;
		if (!g->picture || g_no_picture || g->closing || g->dead) continue;
		flags |= ZN_SHARE_VIDEO;
		if (g->out_end || g->nflight >= GUEST_FLIGHT) continue;
		uint64_t us = (uint64_t)g->pace.rtt_ms * 1000u / GUEST_FLIGHT;
		if (us < pl->cost_us) us = pl->cost_us;
		if (us < interval) interval = (uint32_t)us;
	}
	if (!(flags & ZN_SHARE_VIDEO)) interval = 0;
	if (interval != __atomic_load_n(&g_share->video_interval_us, __ATOMIC_RELAXED))
		__atomic_store_n(&g_share->video_interval_us, interval, __ATOMIC_RELEASE);
	if (flags != __atomic_load_n(&g_share->demand, __ATOMIC_RELAXED))
		__atomic_store_n(&g_share->demand, flags, __ATOMIC_RELEASE);
}

/* guests: a bit for each port a browser plays */
static void guests_set(void)
{
	uint32_t bits = 0;

	for (int k = 0; k < g_places; k++)
		if (g_place[k].guest >= 0) bits |= 1u << k;
	__atomic_store_n(&g_share->guests, bits, __ATOMIC_RELAXED);
	demand();
}

/* Diatom reads the pad only while this moves, so a p2d that dies or hangs
 * never leaves player 2's buttons held */
static void beat(void)
{
	__atomic_store_n(&g_share->pad_beat, g_share->pad_beat + 1u, __ATOMIC_RELEASE);
}

/* ---- the guests --------------------------------------------------------- */

#define TAKEN "S{\"state\":\"taken\"}"

/* The port slot `i` plays, -1 for none */
static int place_of(int i)
{
	for (int k = 0; k < g_places; k++)
		if (g_place[k].guest == i) return k;
	return -1;
}

static void leave(int k)
{
	int i = g_place[k].guest;

	if (i < 0) return;
	g_place[k].guest = -1;
	g_place[k].pad = 0;
	g_place[k].pad_ms = 0;
	zn_share_pad_clear(g_share, (unsigned)k);
	guests_set();
	/* With why, and when (ms since p2d started), so a log of a guest that
	 * came and went says what took it; one that went for its silence with
	 * when that began, so the rule's own two times are in the line */
	fprintf(stderr, "p2d: player %d left at %ld ms (the pass before at %ld ms): %s", k + 2,
	        now_ms() - g_start_ms, g_pass_before - g_start_ms,
	        g_guest[i].why ? g_guest[i].why : "p2d is going");
	if (g_guest[i].quiet_ms) fprintf(stderr, ", since %ld ms", g_guest[i].quiet_ms - g_start_ms);
	fputc('\n', stderr);
}

/* The same status updates an existing seat after a capture failure.
 * Keep the connection, the held controls and the sound untouched. */
static void playing(guest *g, int k)
{
	char st[128];
	snprintf(st, sizeof st, "S{\"state\":\"playing\",\"player\":%d,\"buttons\":%u,\"sound\":1,\"zypernet\":1%s}",
	         k + 2, (unsigned)g_buttons, !g->n64 ? "" : g_no_picture
	         ? ",\"n64\":1,\"picture\":0" : ",\"n64\":1,\"picture\":1");
	if (!guest_text(g, st)) guest_close(g, 1001);
}

static void controls_only(void)
{
	if (g_no_picture) return;
	g_no_picture = true;
	for (int k = 0; k < g_places; k++) {
		place *pl = &g_place[k];
		if (pl->guest < 0) continue;
		guest *g = &g_guest[pl->guest];
		pl->chain++;
		g->picture = false;
		if (g->n64) playing(g, k);
	}
	demand();
}

/* The port a page asleep on the newcomer's own phone holds, free now; g_places
 * for none. A friend who reads the code with the camera and then goes on in
 * the browser has the page open twice: the first one joined, the phone
 * stopped it as the second took the screen, and the second would be told the
 * game is full until the first one's 5 s were over. By the address, so on
 * the hotspot and the cable only that phone's own page takes the place; two
 * friends behind one router share an address, and there it takes a page that
 * let a frame wait a whole second. The one that wakes tries again by itself
 * (play.js), so the page on the screen is the one that plays. */
static int place_asleep(const guest *g)
{
	const door_peer *who = &g_peer[g - g_guest];

	for (int k = 0; k < g_places; k++) {
		int i = g_place[k].guest;

		if (i < 0 || !who->n || memcmp(who, &g_peer[i], sizeof *who) != 0) continue;
		if (!guest_asleep(&g_guest[i], now_ms())) continue;
		g_guest[i].quiet_ms = guest_silent_since(&g_guest[i]);
		g_guest[i].why = "asleep, and its phone opened the page again";
		leave(k);
		guest_drop(&g_guest[i]);
		return k;
	}
	return g_places;
}

/* A guest in: the lowest free port if there is one, or the one its own phone
 * holds asleep, told which player it is and the buttons; else told every port
 * is taken */
static void seat(guest *g)
{
	int k;

	for (k = 0; k < g_places && g_place[k].guest >= 0; k++) ;
	if (k == g_places) k = place_asleep(g);
	if (k < g_places) {
		g_place[k].guest = (int)(g - g_guest);
		/* A ZyperNet URL waits for V1 after admission. N64 always
		 * needs that lossless codec, even without the URL option. */
		g->n64 = g_buttons == ZN_SHARE_N64;
		if (g->n64 || g_no_picture) g->picture = false;
		g->stream = !g->picture;
		g_place[k].chain++;
		g_place[k].cost_us = 0;
		g_place[k].sent_ms = 0;
		g_place[k].sound = false;
		g_place[k].sound_said = 0;
		playing(g, k);
		guests_set();
		/* When it came (in_ms: its open, or the poll that read its PIN),
		 * not a later read of the clock */
		fprintf(stderr, "p2d: player %d joined at %ld ms\n", k + 2, g->in_ms - g_start_ms);
	} else {
		guest_text(g, TAKEN);
		guest_close(g, 1000);
		fprintf(stderr, "p2d: full at %ld ms: a newcomer told it is taken\n", now_ms() - g_start_ms);
	}
}

/* httpd's socket after the 101: at the door with --pin, else seated */
static void on_taken(int fd, void *ctx)
{
	guest *g = NULL;
	int i;

	for (i = 0; i < g_nguests && !g; i++)
		if (g_guest[i].fd < 0) g = &g_guest[i];
	if (!g) {
		/* A burst of newcomers, more than REFUSING at once: each is still
		 * told, so its page says the game is full and tries again */
		guest_refuse(fd, TAKEN, 1000);
		fprintf(stderr, "p2d: no room for a newcomer: told it is taken\n");
		return;
	}
	guest_open(g, fd, now_ms());
	if (ctx) g->picture = false;
	i = (int)(g - g_guest);
	if (!door_peer_of(fd, &g_peer[i]))
		fprintf(stderr, "p2d: no address for a newcomer: %s\n", strerror(errno));
	g_door[i] = door_on();
	if (!g_door[i]) {
		seat(g);
		return;
	}
	g_door_ms[i] = now_ms();
	guest_text(g, "S{\"state\":\"pin\"}");
}

/* The PIN slot `i` sent at the door: in, or told why not and closed */
static void door(int i, const guest_news *news, long now)
{
	guest *g = &g_guest[i];
	int was = door_wrong(), left;
	door_says says = door_knock(&g_peer[i], news->pin, news->pin_len, now, &left);
	bool counted = door_wrong() != was;
	char st[48];

	if (counted && g_wrong_path && !door_keep(g_wrong_path))
		fprintf(stderr, "p2d: the wrong PINs' count not kept in %s: %s\n", g_wrong_path, strerror(errno));
	switch (says) {
	case DOOR_IN:
		g_door[i] = false;
		fprintf(stderr, "p2d: the right PIN at %ld ms\n", now - g_start_ms);
		seat(g);
		return;
	case DOOR_WRONG:
		snprintf(st, sizeof st, "S{\"state\":\"wrong\",\"left\":%d}", left);
		guest_text(g, st);
		fprintf(stderr, "p2d: a wrong PIN at %ld ms, %d in all, %d left\n", now - g_start_ms, door_wrong(), left);
		break;
	case DOOR_LOCKED:
		guest_text(g, "S{\"state\":\"locked\"}");
		if (counted)
			fprintf(stderr, "p2d: a wrong PIN at %ld ms, %d in all, %d in a row from its address: it waits 30 s\n",
			        now - g_start_ms, door_wrong(), DOOR_TRIES);
		else
			fprintf(stderr, "p2d: a PIN at %ld ms from an address that waits\n", now - g_start_ms);
		break;
	case DOOR_CLOSED:
		guest_text(g, "S{\"state\":\"closed\"}");
		if (counted)
			fprintf(stderr, "p2d: a wrong PIN at %ld ms, %d in all: no PIN taken until a new one\n",
			        now - g_start_ms, door_wrong());
		else
			fprintf(stderr, "p2d: a PIN at %ld ms with no PIN taken\n", now - g_start_ms);
		break;
	}
	guest_close(g, 1000);
}

/* An output area stays allocated for the socket slot's lifetime. No
 * other job can use it before this result comes back. A new occupant,
 * picture switch or KEY invalidates the result and resets on the next job. */
static void deliver(int k, const video_job *job)
{
	place *pl = &g_place[k];
	if (pl->guest < 0 || pl->chain != g_chain || !job->frame) return;
	guest *g = &g_guest[pl->guest];
	if (g->dead || g->closing || !g->picture) return;
	pl->cost_us = job->cost_us;
	if (job->bytes <= 0) {
		/* No change, or a legacy frame outside the palette. A lossless
		 * N64 frame fits the output area. An error means no video. */
		g->last_frame = job->frame;
		if (job->bytes < 0 && g->n64) {
			fprintf(stderr, "p2d: N64 picture encoding failed\n");
			controls_only();
		}
		return;
	}
	long now = now_ms();
	guest_frame_put(g, (size_t)job->bytes, job->frame, now);
	if (!pl->sent_ms) {
		pl->sent_ms = now;
		pl->sent_frames = 0;
		pl->sent_bytes = 0;
		pl->sent_from = job->frame;
	}
	pl->sent_frames++;
	pl->sent_bytes += (unsigned long)job->bytes;
	if (now - pl->sent_ms >= RATE_MS) {
		fprintf(stderr, "p2d: player %d: %u frames of the game's %u in %.1f s, %lu kB\n", k + 2,
		        pl->sent_frames, (unsigned)(job->frame - pl->sent_from) + 1u,
		        (double)(now - pl->sent_ms) / 1000.0, pl->sent_bytes / 1000ul);
		pl->sent_ms = 0;
	}
}

/* One job at a time, round robin. A slow guest cannot reserve the
 * worker. The worker samples the newest picture at the start of its turn. */
static bool send_frames(void)
{
	if (g_no_picture) return false;
	if (g_buttons == ZN_SHARE_N64 && (__atomic_load_n(&g_share->flags, __ATOMIC_ACQUIRE) & ZN_SHARE_NO_PICTURE)) {
		controls_only();
		return true;
	}
	if (g_encoding >= 0) {
		video_job job;
		int done = video_take(&job);
		if (!done) return false;
		if (done < 0) goto failed;
		deliver(g_encoding, &job);
		g_encoding = -1;
		return job.frame != 0;
	}
	uint32_t newest = __atomic_load_n(&g_share->frame, __ATOMIC_ACQUIRE);
	if (!newest) return false;
	for (int i = 0; i < g_places; i++) {
		int k = (g_next + i) % g_places;
		place *pl = &g_place[k];
		if (pl->guest < 0) continue;
		guest *g = &g_guest[pl->guest];
		if (!g->picture || newest == g->last_frame || !guest_ready(g)) continue;
		if (g->stream && !zn_stream_due(&g->pace, now_ms())) continue;
		video_job job = { .enc = pl->enc, .stream = g->stream, .reset = !g->last_frame };
		job.out = guest_frame_room(g, &job.cap);
		if (!video_post(job)) goto failed;
		g_encoding = k;
		g_chain = pl->chain;
		g_next = (k + 1) % g_places;
		break;
	}
	return false;
failed:
	fprintf(stderr, "p2d: video worker stopped\n");
	controls_only();
	return true;
}

/* The game's sound to each guest that asked: what the ring has since its
 * last piece, once that is a fiftieth of a second or more, so a piece is
 * small and the page's queue short. With the last piece still on its way
 * nothing is made: the samples wait in the ring, and a guest that falls
 * behind it is brought to now, and told so (zn_share_sound_read). A paused game
 * makes none, and none is sent. */
static bool send_sound(void)
{
	bool moved = false;

	for (int k = 0; k < g_places; k++) {
		place *pl = &g_place[k];
		int16_t pcm[ZN_SND_SAMPLES];
		uint32_t rate = __atomic_load_n(&g_share->sound_rate, __ATOMIC_RELAXED);
		uint32_t have = __atomic_load_n(&g_share->sound_at, __ATOMIC_ACQUIRE) - pl->sound_at;
		uint8_t *room;
		bool lost;
		size_t n;

		if (pl->guest < 0 || !pl->sound || !rate || rate > 0xFFFFu || have < rate / 50u) continue;
		if (!(room = guest_sound_room(&g_guest[pl->guest]))) continue;
		n = zn_share_sound_read(g_share, &pl->sound_at, pcm, ZN_SND_SAMPLES, &rate, &lost);
		/* Two samples a byte: an odd one waits for the next piece */
		if (n & 1u) { n--; pl->sound_at--; }
		if (lost) pl->sound_new = true;
		if (!n || !(n = zn_snd_pack(&pl->snd, pcm, n, rate, pl->sound_new, room))) continue;
		pl->sound_new = false;
		guest_sound_put(&g_guest[pl->guest], n);
		pl->sent_bytes += (unsigned long)n;
		moved = true;
	}
	return moved;
}

static bool guests_poll(long now)
{
	bool moved = false;

	for (int i = 0; i < g_nguests; i++) {
		guest *g = &g_guest[i];
		guest_news news;
		bool live;
		int k;

		if (g->fd < 0) continue;
		live = guest_poll(g, now, &news);
		if (news.moved) moved = true;
		/* At the door: its PIN, or its time up; nothing else it says, in
		 * this poll the PIN came in too */
		if (g_door[i]) {
			if (live && !g->closing) {
				if (news.pin_said) {
					door(i, &news, now);
				} else if (now - g_door_ms[i] >= DOOR_MS) {
					guest_close(g, 1000);
					fprintf(stderr, "p2d: silent at the door for 5 s at %ld ms\n", now - g_start_ms);
				}
			}
			if (!live) {
				g_door[i] = false;
				guest_drop(g);
			}
			continue;
		}
		k = place_of(i);
		if (k >= 0 && news.pad >= 0) {
			g_place[k].pad = (uint32_t)news.pad & g_buttons;
			if (g->n64) __atomic_store_n(&g_share->stick[k], news.stick, __ATOMIC_RELAXED);
			zn_share_pad_put(g_share, (unsigned)k, g_place[k].pad, news.seen & g_buttons);
			g_place[k].pad_ms = now;
		}
		/* A page opts into ZyperNet with V, after the PIN if any. Finish
		 * any in-flight frames. Resume with a fresh KEY even if the game
		 * is paused, or off and on came in a single socket read. */
		if (k >= 0 && !g_no_picture && (news.key || (news.video >= 0 &&
		    (!g->stream || news.video_off || g->picture != (bool)news.video)))) {
			if (news.video >= 0) {
				if (news.video && !g->picture) g->wait_ms = now;
				g->picture = news.video != 0;
			}
			if (news.video >= 0) g->stream = true;
			g_place[k].chain++;
			g_place[k].cost_us = 0;
			zn_stream_reset(&g->pace);
			g->last_frame = 0;
		}
		if (k >= 0 && news.sound >= 0 && g_place[k].sound != (news.sound == 1)) {
			place *pl = &g_place[k];

			pl->sound = news.sound == 1;
			pl->sound_new = true;
			pl->sound_at = __atomic_load_n(&g_share->sound_at, __ATOMIC_ACQUIRE);
			memset(&pl->snd, 0, sizeof pl->snd);
			demand();
			if (pl->sound_said < SOUND_SAID) {
				pl->sound_said++;
				fprintf(stderr, "p2d: player %d: sound %s at %ld ms\n", k + 2, pl->sound ? "on" : "off", now - g_start_ms);
			}
		}
		if (!live) guest_drop(g);
		/* A player the moment its close starts, not when it ends: its
		 * buttons go now, and the next browser may have its port */
		if (k >= 0 && (g->fd < 0 || g->closing)) leave(k);
	}
	return moved;
}

/* ---- the page ----------------------------------------------------------- */

static const char *mime_for(const char *name)
{
	const char *dot = strrchr(name, '.');

	if (!dot) return "application/octet-stream";
	if (!strcasecmp(dot, ".html")) return "text/html; charset=utf-8";
	if (!strcasecmp(dot, ".css"))  return "text/css; charset=utf-8";
	if (!strcasecmp(dot, ".js"))   return "text/javascript; charset=utf-8";
	if (!strcasecmp(dot, ".json")) return "application/json";
	if (!strcasecmp(dot, ".png"))  return "image/png";
	/* nosniff (httpd.c): a type this does not know is not drawn at all */
	if (!strcasecmp(dot, ".svg"))  return "image/svg+xml";
	if (!strcasecmp(dot, ".ttf"))  return "font/ttf";
	if (!strcasecmp(dot, ".woff2")) return "font/woff2";
	return "application/octet-stream";
}

/* A file of the page's own: one name, plain letters, no dot first. The page
 * is a few files beside each other; nothing else in DIR is to be served. */
static bool name_ok(const char *s)
{
	size_t n = 0;

	if (!*s || *s == '.') return false;
	for (; *s; s++, n++) {
		char c = *s;

		if (n >= 96) return false;
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		      c == '.' || c == '-' || c == '_'))
			return false;
	}
	return true;
}

/* The handheld's name for itself, --addr or zyperos.local (mDNS), with or
 * without the port */
static bool host_ours(const char *host)
{
	return captive_host_is(host, g_addr) || captive_host_is(host, "zyperos.local");
}

static void redirect(httpd_req *r, const char *to)
{
	char loc[160];

	snprintf(loc, sizeof loc, "Location: %s\r\nCache-Control: no-store\r\n", to);
	httpd_reply(r, 302, "text/plain; charset=utf-8", "", 0, loc);
}

/* Whether `origin` is "http://<host>" on p2d's own port: none or :80 when
 * that is 80, else :PORT. A scheme and a host have no case. */
static bool origin_is(const char *origin, const char *host)
{
	size_t k = strlen(host);
	char port[8];

	if (strncasecmp(origin, "http://", 7) || strncasecmp(origin + 7, host, k)) return false;
	origin += 7 + k;
	if (!*origin) return httpd_port() == 80;
	snprintf(port, sizeof port, ":%d", httpd_port());
	return !strcmp(origin, port);
}

/* GET /ws: the handshake (RFC 6455, 4.2), then the socket to on_taken */
static void upgrade(httpd_req *r)
{
	const char *up = httpd_header(r, "Upgrade");
	const char *key = httpd_header(r, "Sec-WebSocket-Key");
	const char *ver = httpd_header(r, "Sec-WebSocket-Version");
	const char *origin = httpd_header(r, "Origin");
	char accept[29], extra[160];

	if (!up || strcasecmp(up, "websocket") || !ver || strcmp(ver, "13") ||
	    !key || !*key || !ws_accept_key(key, accept)) {
		httpd_reply_status(r, 400, "not a WebSocket request");
		return;
	}
	/* The play page's own origin only. A browser lets any page open a
	 * WebSocket anywhere, and on the cable the laptop has the internet, so
	 * a site in another tab could open ws://zyperos.local/p2ws and take
	 * player 2 or watch the game. Every browser sends Origin, so none is
	 * not a browser on the page either. (Plan 2's HTTPS origin joins these.) */
	if (!origin || !(origin_is(origin, g_addr) || origin_is(origin, "zyperos.local"))) {
		httpd_reply_status(r, 403, "only the play page may open this");
		return;
	}
	snprintf(extra, sizeof extra,
	         "Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n", accept);
	static char negotiated;
	char version[8];
	bool stream = !strcmp(httpd_query(r, "zypernet", version, sizeof version), "1");
	httpd_reply_upgrade(r, extra, on_taken, stream ? &negotiated : NULL);
}

static void on_request(httpd_req *r, bool done, void *ctx)
{
	const char *path = httpd_path(r);
	char file[1024];

	(void)ctx;
	/* Every route answers on the first call, so a body is never wanted */
	if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);

	/* The hotspot names everything the Pixel (--dns), so a request for
	 * another host is a phone checking for the internet: the way to the
	 * page is the answer that opens its sign-in sheet (captive.h) */
	if (!host_ours(httpd_header(r, "Host"))) {
		char at[64], way[160];

		captive_typed(at, sizeof at, g_addr, httpd_port());
		captive_way(way, sizeof way, at, "/play/");
		httpd_reply(r, 302, "text/plain; charset=utf-8", "", 0, way);
		return;
	}
	if (strcmp(httpd_method(r), "GET")) {
		httpd_reply_status(r, 405, "GET only");
		return;
	}
	if (!strcmp(path, "/") || !strcmp(path, "/play")) {
		redirect(r, "/play/");
		return;
	}
	if (!strcmp(path, "/p2ws")) {
		upgrade(r);
		return;
	}
	/* The page's words, as File Transfer's (src/hare.c): one URL, the
	 * language's file, English's where it has none */
	if (!strcmp(path, "/i18n.js")) {
		struct stat st;
		int n = snprintf(file, sizeof file, "%s/i18n/%s.js", g_root, g_lang);

		if (n < 0 || n >= (int)sizeof file || stat(file, &st) != 0)
			n = snprintf(file, sizeof file, "%s/i18n/en.js", g_root);
		if (n < 0 || n >= (int)sizeof file) {
			httpd_reply_status(r, 404, "no");
			return;
		}
		httpd_reply_static(r, file, mime_for(file));
		return;
	}
	/* The handheld's theme is one file wherever the launcher writes it, not
	 * one in the page's folder; with no file the answer is httpd's 404 and
	 * the page wears its own tokens */
	if (!strcmp(path, "/play/theme.css")) {
		if (!g_theme) httpd_reply_status(r, 404, "no");
		else httpd_reply_static(r, g_theme, "text/css; charset=utf-8");
		return;
	}
	if (!strncmp(path, "/play/", 6)) {
		const char *name = path[6] ? path + 6 : "index.html";
		int n;

		if (!name_ok(name)) {
			httpd_reply_status(r, 404, "no");
			return;
		}
		n = snprintf(file, sizeof file, "%s/play/%s", g_root, name);
		if (n < 0 || n >= (int)sizeof file) {
			httpd_reply_status(r, 404, "no");
			return;
		}
		httpd_reply_static(r, file, mime_for(name));
		return;
	}
	httpd_reply_status(r, 404, "no");
}

/* ---- DNS ---------------------------------------------------------------- */

/* src/captivedns.c's, which File Transfer's and Share Screen's hotspot has too.
 * Not fatal: the page still works by its address, only a phone's sign-in sheet
 * does not open by itself */
static void dns_open(void)
{
	if (!captivedns_open(g_ip, g_dns_port)) {
		fprintf(stderr, "p2d: no DNS on %s port %d: %s\n", g_addr, g_dns_port, strerror(errno));
		return;
	}
	fprintf(stderr, "p2d: dns on port %d\n", captivedns_port());
}

/* ---- start and end ------------------------------------------------------ */

/* A button wakes the daemon immediately. The producers in shared memory
 * have no fd, so keep their 2 ms cadence when a guest wants media. Keep
 * it for HTTP requests, the PIN and pending closes too. With just pads
 * there is no need to wake between beats unless a deadline falls there. */
static void wait_for_input(long last_beat, long last_look)
{
	struct pollfd p[3 + GUESTS];
	nfds_t n = 0;
	long due = last_beat + BEAT_MS;
	bool active = httpd_conn_count() > 0;

	if (last_look + SHARE_LOOK_MS < due) due = last_look + SHARE_LOOK_MS;
	p[n++] = (struct pollfd){ .fd = httpd_fd(), .events = POLLIN };
	if (g_encoding >= 0 && !g_no_picture)
		p[n++] = (struct pollfd){ .fd = video_fd(), .events = POLLIN };
	if (captivedns_fd() >= 0)
		p[n++] = (struct pollfd){ .fd = captivedns_fd(), .events = POLLIN };
	for (int i = 0; i < g_nguests; i++) {
		const guest *g = &g_guest[i];
		if (g->fd < 0) continue;
		short events = POLLIN;
		if (g->out_end || g->snd_end || g->ctl_len) events |= POLLOUT;
		p[n++] = (struct pollfd){ .fd = g->fd, .events = events };
		/* The worker, socket and ACK all wake poll themselves. Only
		 * sample the shared picture when a free guest can accept it. */
		if (!g->stream || g->closing ||
		    (g->picture && g_encoding < 0 && !g->out_end && g->nflight < GUEST_FLIGHT)) active = true;
		else {
			long ping = (g->in_ms > g->ping_ms ? g->in_ms : g->ping_ms) + GUEST_PING_MS;
			if (ping < due) due = ping;
			if (g->in_ms + GUEST_QUIET_MS < due) due = g->in_ms + GUEST_QUIET_MS;
			if (g->picture && g->nflight && g->wait_ms + GUEST_QUIET_MS < due)
				due = g->wait_ms + GUEST_QUIET_MS;
		}
	}
	for (int k = 0; k < g_places; k++) {
		const place *pl = &g_place[k];
		if (pl->guest < 0) continue;
		if (pl->sound) active = true;
		if (pl->pad_ms && pl->pad_ms + PAD_QUIET_MS < due) due = pl->pad_ms + PAD_QUIET_MS;
	}
	long ms = due - now_ms();
	if (active && ms > IDLE_MS) ms = IDLE_MS;
	if (ms > 0) (void)poll(p, n, (int)ms);
}

/* Every guest told `state` and closed, every player's buttons let go: within
 * EXIT_MS, as the launcher sends SIGKILL a second after SIGTERM. "ended" for
 * the game's end, "stopped" for Player 2 turned off with the game going on. */
static int finish(int code, const char *state)
{
	long end = now_ms() + EXIT_MS;
	bool open = true;
	char st[48];

	snprintf(st, sizeof st, "S{\"state\":\"%s\"}", state);
	for (int i = 0; i < g_nguests; i++) {
		if (g_guest[i].fd < 0) continue;
		guest_text(&g_guest[i], st);
		guest_close(&g_guest[i], 1001);
	}
	for (int k = 0; k < g_places; k++) leave(k);
	while (open && now_ms() < end) {
		struct timespec ts = { 0, 1000000L };

		guests_poll(now_ms());
		open = false;
		for (int i = 0; i < g_nguests; i++)
			if (g_guest[i].fd >= 0) open = true;
		if (open) nanosleep(&ts, NULL);
	}
	for (int i = 0; i < g_nguests; i++) guest_drop(&g_guest[i]);
	for (unsigned k = 0; k < ZN_SHARE_GUESTS; k++) zn_share_pad_clear(g_share, k);
	__atomic_store_n(&g_share->guests, 0u, __ATOMIC_RELAXED);
	__atomic_store_n(&g_share->demand, 0u, __ATOMIC_RELEASE);
	httpd_stop();
	captivedns_close();
	video_close();
	/* When, as the other lines say it: check-zypernet-stream judges "within a second"
	 * by p2d's own clock, not by a loaded machine's wall around it */
	fprintf(stderr, "p2d: gone at %ld ms\n", now_ms() - g_start_ms);
	return code;
}

static void usage(void)
{
	fprintf(stderr, "usage: p2d --root DIR --share PATH --addr IP [--port N] [--dns]"
	                " [--dns-port N] [--lang CODE] [--theme PATH] [--moves] [--pin DIGITS [--wrong PATH]]\n");
	exit(2);
}

static int port_arg(const char *s)
{
	char *end;
	long v = strtol(s, &end, 10);

	if (!*s || *end || v < 0 || v > 65535) usage();
	return (int)v;
}

/* The PIN: 1 to PIN_MAX digits, as the launcher makes it (p2.h) */
static void pin_arg(const char *s)
{
	size_t n = strlen(s);

	if (!n || n > PIN_MAX || strspn(s, "0123456789") != n) usage();
	memcpy(g_pin, s, n + 1);
}

/* A language code goes into a path: letters, digits and dashes only, else
 * English */
static const char *lang_arg(const char *s)
{
	const char *p;

	for (p = s; *p; p++)
		if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
		      (*p >= '0' && *p <= '9') || *p == '-' || *p == '_'))
			return "en";
	return *s && p - s < 16 ? s : "en";
}

int main(int argc, char **argv)
{
	struct sigaction sa;
	long t0, now, last_beat, last_look;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--root") && i + 1 < argc) g_root = argv[++i];
		else if (!strcmp(argv[i], "--share") && i + 1 < argc) g_share_path = argv[++i];
		else if (!strcmp(argv[i], "--addr") && i + 1 < argc) g_addr = argv[++i];
		else if (!strcmp(argv[i], "--port") && i + 1 < argc) g_port = port_arg(argv[++i]);
		else if (!strcmp(argv[i], "--dns")) g_want_dns = true;
		else if (!strcmp(argv[i], "--dns-port") && i + 1 < argc) g_dns_port = port_arg(argv[++i]);
		else if (!strcmp(argv[i], "--lang") && i + 1 < argc) g_lang = lang_arg(argv[++i]);
		else if (!strcmp(argv[i], "--theme") && i + 1 < argc) g_theme = argv[++i];
		else if (!strcmp(argv[i], "--moves")) g_moves = true;
		else if (!strcmp(argv[i], "--pin") && i + 1 < argc) pin_arg(argv[++i]);
		else if (!strcmp(argv[i], "--wrong") && i + 1 < argc && *argv[i + 1]) g_wrong_path = argv[++i];
		else usage();
	}
	if (!g_root || !g_share_path || !g_addr || inet_pton(AF_INET, g_addr, g_ip) != 1) usage();
	if (g_wrong_path && !g_pin[0]) usage();
	/* The wrong PINs this PIN had in the p2d before, if any */
	door_init(g_pin, g_pin[0] && g_wrong_path ? door_read(g_wrong_path) : 0);
	if (door_wrong())
		fprintf(stderr, "p2d: %d wrong PINs already for this PIN%s\n", door_wrong(),
		        door_wrong() >= DOOR_MAX ? ": none taken" : "");

	/* The game and the launcher come first; no core is ours alone */
	errno = 0;
	if (nice(5) == -1 && errno) fprintf(stderr, "p2d: nice: %s\n", strerror(errno));
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_term;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	/* A guest that hangs up mid-frame is an EPIPE to handle, not a death */
	signal(SIGPIPE, SIG_IGN);

	g_start_ms = t0 = now_ms();
	while (!share_open()) {
		struct timespec ts = { 0, 20000000L };

		if (g_term) return 0;
		if (now_ms() - t0 >= SHARE_WAIT_MS) {
			fprintf(stderr, "p2d: no share at %s after %d s, at %ld ms\n", g_share_path, SHARE_WAIT_MS / 1000,
			        now_ms() - g_start_ms);
			return 1;
		}
		nanosleep(&ts, NULL);
	}

	/* What the system gives a guest, as Diatom wrote it from SETPLAYER2;
	 * read again by gameshare.h's rule, since the tables are sized by it */
	g_buttons = zn_share_buttons(g_share->buttons);
	g_no_picture = g_buttons == ZN_SHARE_N64 && (__atomic_load_n(&g_share->flags, __ATOMIC_ACQUIRE) & ZN_SHARE_NO_PICTURE);
	g_places = (int)zn_share_players((long)g_share->players) - 1;
	g_nguests = g_places + REFUSING;
	{
		/* A ZyperNet frame can use three bytes per pixel, even on NES. */
		size_t cap = ZN_PIC_HEAD + compressBound((uLong)ZN_SHARE_MAX_W * ZN_SHARE_MAX_H * 3u) + 1024;
		bool ok = true;
		for (int k = 0; k < g_places; k++) {
			g_place[k].guest = -1;
			if (!(g_place[k].enc = zn_pic_new())) ok = false;
			else if (g_moves) zn_pic_moves(g_place[k].enc);
		}
		for (int i = 0; i < g_nguests; i++)
			if (!guest_alloc(&g_guest[i], cap)) ok = false;
		if (!ok) {
			fprintf(stderr, "p2d: out of memory\n");
			return 1;
		}
	}
	if (!g_no_picture && !video_open(g_share)) {
		fprintf(stderr, "p2d: unable to start video worker\n");
		if (g_buttons != ZN_SHARE_N64) return 1;
		g_no_picture = true;
	}
	for (unsigned k = 0; k < ZN_SHARE_GUESTS; k++) zn_share_pad_clear(g_share, k);
	guests_set();
	beat();
	fprintf(stderr, "p2d: %d players at most, buttons 0x%04X\n", g_places + 1, (unsigned)g_buttons);
	/* A site in another of the laptop's tabs must not hold the page in a
	 * hidden frame: its socket would take player 2's place, and the friend
	 * would be told the game is full. Modern browsers read the first, older
	 * ones the second. */
	httpd_always("Content-Security-Policy: frame-ancestors 'none'\r\nX-Frame-Options: DENY\r\n");
	if (!httpd_start_on(g_addr, &g_port, 1)) {
		fprintf(stderr, "p2d: cannot listen on %s port %d: %s\n", g_addr, g_port, strerror(errno));
		return finish(1, "ended");
	}
	fprintf(stderr, "p2d: http on port %d\n", httpd_port());
	if (g_want_dns) dns_open();

	last_beat = last_look = now = now_ms();
	for (;;) {
		bool moved = false;

		if (g_term) {
			/* The share there still: Player 2 was turned off, and the game
			 * goes on */
			bool ended = share_ended();

			fprintf(stderr, "p2d: stopped at %ld ms%s\n", now_ms() - g_start_ms, ended ? ", the game over" : "");
			return finish(0, ended ? "ended" : "stopped");
		}
		if (httpd_poll(on_request, NULL, NULL) > 0) moved = true;
		g_pass_before = now;
		now = now_ms();
		if (guests_poll(now)) moved = true;
		if (send_sound()) moved = true;
		if (send_frames()) moved = true;
		demand();
		/* A phone that locked or walked out of range mid-press */
		for (int k = 0; k < g_places; k++)
			if (g_place[k].pad_ms && now - g_place[k].pad_ms >= PAD_QUIET_MS) {
				long last_pad = g_place[k].pad_ms;
				g_place[k].pad_ms = 0;
				zn_share_pad_clear(g_share, (unsigned)k);
				if (!g_place[k].pad) continue;
				g_place[k].pad = 0;
				fprintf(stderr, "p2d: player %d's pad let go at %ld ms, %ld ms after its last "
				        "(%ld at the pass before)\n", k + 2, now - g_start_ms, now - last_pad,
				        g_pass_before - last_pad);
			}
		if (now - last_beat >= BEAT_MS) {
			beat();
			last_beat = now;
		}
		if (now - last_look >= SHARE_LOOK_MS) {
			long before = last_look;     /* the last look, which found the game going */

			last_look = now;
			if (share_ended()) {
				fprintf(stderr, "p2d: the game ended at %ld ms, %ld ms after the look before\n",
				        now - g_start_ms, now - before);
				return finish(0, "ended");
			}
		}
		if (captivedns_poll()) moved = true;
		if (!moved) wait_for_input(last_beat, last_look);
	}
}

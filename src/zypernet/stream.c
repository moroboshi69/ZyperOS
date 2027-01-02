/* SPDX-License-Identifier: GPL-3.0-only */
#include "stream.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <poll.h>
#include <sys/mman.h>
#include <sys/stat.h>

#include <zlib.h>

#include "../monoclock.h"
#include "gameshare.h"
#include "codec.h"
#include "guest.h"
#include "sound.h"
#include "video.h"

#define SOUND_SAID    6      /* the times a player's sound goes on or off in the log */
#define LEAVING       3      /* slots for guests on their way out, their port free already */
#define GUESTS        (ZN_SHARE_GUESTS + LEAVING)
#define SHARE_WAIT_MS 5000   /* the launcher asks for the share just before it starts this */
#define SHARE_LOOK_MS 100    /* how often the share is looked at for its end */
#define BEAT_MS       50     /* Diatom lets the pad go 500 ms after the last beat */
#define PAD_QUIET_MS  1000   /* the page repeats a held pad every 100 ms */
#define EXIT_MS       500    /* for the guests to hear "ended" before this goes */
#define IDLE_MS       2

static const char *g_share_path, *g_session;
static zn_share_head *g_share;     /* mapped read-write: a guest's pad goes into it */
static int g_share_fd = -1;
static struct stat g_share_st;     /* the file it was, to tell it from a new one */

/* The system's, from the share once it is open */
static bool g_no_picture;
static uint32_t g_buttons;         /* the RetroPad bits a guest may press */
static int g_places;               /* players - 1: the guests' ports */
static long g_start_ms;            /* when this started, for the log's times */
/* The loop's pass before this one (ms, as now_ms()): a rule that fires in
 * this pass was not due then, so the log says both and each rule's time is
 * read from this program's own clock however late a busy machine ran this pass */
static long g_pass_before;

static guest g_guest[GUESTS];
static struct in_addr g_from[GUESTS];   /* each one's address */
static int g_nguests;              /* slots in use: a guest a port, and LEAVING */

/* A guest's place in the game: port k+1, input[k] in the share, player k+2 to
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

static volatile sig_atomic_t g_term;

static void on_term(int sig)
{
	(void)sig;
	g_term = 1;
}

/* ---- the share ---------------------------------------------------------- */

/* This session's share, open and mapped once Diatom has made it whole; false
 * until then */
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
	    hd->version != ZN_SHARE_VERSION || (g_session && memcmp(hd->id, g_session, sizeof hd->id))) {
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
	uint32_t flags = 0, interval = UINT32_MAX;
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

/* Diatom reads the pad only while this moves, so a program that dies or hangs
 * never leaves a guest's buttons held */
static void beat(void)
{
	__atomic_store_n(&g_share->beat, g_share->beat + 1u, __ATOMIC_RELEASE);
}

/* ---- the guests --------------------------------------------------------- */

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
	/* With why, and when (ms since this started), so a log of a guest that
	 * came and went says what took it; one that went for its silence with
	 * when that began, so the rule's own two times are in the line */
	fprintf(stderr, "zypernet: player %d left at %ld ms (the pass before at %ld ms): %s", k + 2,
	        now_ms() - g_start_ms, g_pass_before - g_start_ms,
	        g_guest[i].why ? g_guest[i].why : "ZyperNet is going");
	if (g_guest[i].quiet_ms) fprintf(stderr, ", since %ld ms", g_guest[i].quiet_ms - g_start_ms);
	fputc('\n', stderr);
}

/* The same status updates an existing seat after a capture failure.
 * Keep the connection, the held controls and the sound untouched. */
static void playing(guest *g, int k)
{
	char st[128];
	snprintf(st, sizeof st, "S{\"state\":\"playing\",\"player\":%d,\"buttons\":%u,\"sound\":1%s}",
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
static int place_asleep(struct in_addr who)
{
	for (int k = 0; k < g_places; k++) {
		int i = g_place[k].guest;

		if (i < 0 || who.s_addr != g_from[i].s_addr || !guest_asleep(&g_guest[i], now_ms())) continue;
		g_guest[i].quiet_ms = g_guest[i].in_ms;
		g_guest[i].why = "asleep, and its phone opened the page again";
		leave(k);
		guest_drop(&g_guest[i]);
		return k;
	}
	return g_places;
}

/* A guest in (web.h): on the lowest free port, or the one that its own phone
 * holds asleep, told which player it is and the buttons. False when every port
 * is taken. */
static bool seat(int fd, struct in_addr from, const uint8_t *sent, size_t n)
{
	guest *g = NULL;
	int k;

	for (k = 0; k < g_places && g_place[k].guest >= 0; k++) ;
	if (k == g_places) k = place_asleep(from);
	for (int i = 0; i < g_nguests && !g; i++)
		if (g_guest[i].fd < 0) g = &g_guest[i];
	if (k == g_places || !g) {
		fprintf(stderr, "zypernet: full at %ld ms: a newcomer told it is taken\n", now_ms() - g_start_ms);
		return false;
	}
	guest_open(g, fd, sent, n, now_ms());
	g_from[g - g_guest] = from;
	g->n64 = g_buttons == ZN_SHARE_N64;
	g_place[k].guest = (int)(g - g_guest);
	g_place[k].chain++;
	g_place[k].cost_us = 0;
	g_place[k].sent_ms = 0;
	g_place[k].sound = false;
	g_place[k].sound_said = 0;
	playing(g, k);
	guests_set();
	fprintf(stderr, "zypernet: player %d joined at %ld ms\n", k + 2, g->in_ms - g_start_ms);
	return true;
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
		/* No change. Every picture fits the output area, so an error means
		 * no video, and the N64 goes on with the pad alone. */
		g->last_frame = job->frame;
		if (job->bytes < 0 && g->n64) {
			fprintf(stderr, "zypernet: N64 picture encoding failed\n");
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
		fprintf(stderr, "zypernet: player %d: %u frames of the game's %u in %.1f s, %lu kB\n", k + 2,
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
		if (!zn_pace_due(&g->pace, now_ms())) continue;
		video_job job = { .enc = pl->enc, .reset = !g->last_frame };
		job.out = guest_frame_room(g, &job.cap);
		if (!video_post(job)) goto failed;
		g_encoding = k;
		g_chain = pl->chain;
		g_next = (k + 1) % g_places;
		break;
	}
	return false;
failed:
	fprintf(stderr, "zypernet: video worker stopped\n");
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
		k = place_of(i);
		if (k >= 0 && news.pad >= 0) {
			g_place[k].pad = (uint32_t)news.pad & g_buttons;
			if (g->n64) __atomic_store_n(&g_share->stick[k], news.stick, __ATOMIC_RELAXED);
			zn_share_pad_put(g_share, (unsigned)k, g_place[k].pad, news.seen & g_buttons);
			g_place[k].pad_ms = now;
		}
		/* Pictures on or off, or a KEY asked for. Finish any that is on its
		 * way. Go on with a fresh KEY even if the game is paused, or off and
		 * on came in a single socket read. */
		if (k >= 0 && !g_no_picture && (news.key || (news.video >= 0 &&
		    (news.video_off || g->picture != (bool)news.video)))) {
			if (news.video >= 0) {
				if (news.video && !g->picture) g->wait_ms = now;
				g->picture = news.video != 0;
			}
			g_place[k].chain++;
			g_place[k].cost_us = 0;
			zn_pace_reset(&g->pace);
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
				fprintf(stderr, "zypernet: player %d: sound %s at %ld ms\n", k + 2, pl->sound ? "on" : "off", now - g_start_ms);
			}
		}
		if (!live) guest_drop(g);
		/* A player the moment its close starts, not when it ends: its
		 * buttons go now, and the next browser may have its port */
		if (k >= 0 && (g->fd < 0 || g->closing)) leave(k);
	}
	return moved;
}

/* ---- start and end ------------------------------------------------------ */

/* A button wakes this immediately. The producers in shared memory have no fd,
 * so keep their 2 ms cadence when a guest wants media. Keep it for a page on
 * its way and for a close too. With just pads there is no need to wake between
 * beats unless a deadline falls there. The launcher gone ends it as SIGTERM
 * does. */
static void wait_for_input(long last_beat, long last_look)
{
	struct pollfd p[2 + WEB_FDS + GUESTS] = { { STDIN_FILENO, POLLIN, 0 } };
	nfds_t n = 1;
	long due = last_beat + BEAT_MS;
	bool active = web_busy();

	if (last_look + SHARE_LOOK_MS < due) due = last_look + SHARE_LOOK_MS;
	if (web_due() < due) due = web_due();
	n += (nfds_t)web_wait(p + n);
	if (g_encoding >= 0 && !g_no_picture)
		p[n++] = (struct pollfd){ .fd = video_fd(), .events = POLLIN };
	for (int i = 0; i < g_nguests; i++) {
		const guest *g = &g_guest[i];
		if (g->fd < 0) continue;
		short events = POLLIN;
		if (g->out_end || g->snd_end || g->ctl_len) events |= POLLOUT;
		p[n++] = (struct pollfd){ .fd = g->fd, .events = events };
		/* The worker, socket and ACK all wake poll themselves. Only
		 * sample the shared picture when a free guest can accept it. */
		if (g->closing ||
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
	if (ms > 0 && poll(p, n, (int)ms) > 0 && p[0].revents) {
		char b[16];
		if (read(STDIN_FILENO, b, sizeof b) <= 0) g_term = 1;
	}
}

/* Every guest told `state` and closed, every player's buttons let go: within
 * EXIT_MS, as the launcher sends SIGKILL a second after SIGTERM. "ended" for
 * the game's end, "stopped" for a guest turned off with the game going on. */
static const char *finish(const char *error, const char *state)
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
	web_close();
	video_close();
	/* When, as the other lines say it: the check judges "within a second" by
	 * this clock, not by a loaded machine's wall around it */
	fprintf(stderr, "zypernet: gone at %ld ms\n", now_ms() - g_start_ms);
	return error;
}

const char *stream_serve(web_page page, const char *share, const char *session)
{
	struct sigaction sa;
	long t0, now, last_beat, last_look;

	g_share_path = share;
	g_session = session;
	/* The game and the launcher come first; no core is ours alone */
	errno = 0;
	if (nice(5) == -1 && errno) fprintf(stderr, "zypernet: nice: %s\n", strerror(errno));
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_term;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);

	g_start_ms = t0 = now_ms();
	while (!share_open()) {
		struct timespec ts = { 0, 20000000L };

		if (g_term) return NULL;
		if (now_ms() - t0 >= SHARE_WAIT_MS) {
			fprintf(stderr, "zypernet: no share at %s after %d s, at %ld ms\n", g_share_path, SHARE_WAIT_MS / 1000,
			        now_ms() - g_start_ms);
			return "share";
		}
		nanosleep(&ts, NULL);
	}

	/* What the system gives a guest, as Diatom wrote it;
	 * read again by gameshare.h's rule, since the tables are sized by it */
	g_buttons = zn_share_buttons(g_share->buttons);
	g_no_picture = g_buttons == ZN_SHARE_N64 && (__atomic_load_n(&g_share->flags, __ATOMIC_ACQUIRE) & ZN_SHARE_NO_PICTURE);
	g_places = (int)zn_share_players((long)g_share->players) - 1;
	g_nguests = g_places + LEAVING;
	{
		/* A picture can use three bytes for a pixel, even on the NES. */
		size_t cap = ZN_PIC_HEAD + compressBound((uLong)ZN_SHARE_MAX_W * ZN_SHARE_MAX_H * 3u) + 1024;
		bool ok = true;
		for (int k = 0; k < g_places; k++) {
			g_place[k].guest = -1;
			if (!(g_place[k].enc = zn_pic_new())) ok = false;
		}
		for (int i = 0; i < g_nguests; i++)
			if (!guest_alloc(&g_guest[i], cap)) ok = false;
		if (!ok) {
			fprintf(stderr, "zypernet: out of memory\n");
			return "memory";
		}
	}
	if (!g_no_picture && !video_open(g_share)) {
		fprintf(stderr, "zypernet: unable to start video worker\n");
		if (g_buttons != ZN_SHARE_N64) return "memory";
		g_no_picture = true;
	}
	for (unsigned k = 0; k < ZN_SHARE_GUESTS; k++) zn_share_pad_clear(g_share, k);
	guests_set();
	beat();
	fprintf(stderr, "zypernet: %d players at most, buttons 0x%04X\n", g_places + 1, (unsigned)g_buttons);
	page.seat = seat;
	if (!web_open(&page)) {
		fprintf(stderr, "zypernet: cannot listen: %s\n", strerror(errno));
		return finish("network", "ended");
	}

	last_beat = last_look = now = now_ms();
	for (;;) {
		bool moved = false;

		if (g_term) {
			/* The share there still: the guest was turned off, and the game
			 * goes on */
			bool ended = share_ended();

			fprintf(stderr, "zypernet: stopped at %ld ms%s\n", now_ms() - g_start_ms, ended ? ", the game over" : "");
			return finish(NULL, ended ? "ended" : "stopped");
		}
		g_pass_before = now;
		now = now_ms();
		if (web_poll(true, now)) moved = true;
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
				fprintf(stderr, "zypernet: player %d's pad let go at %ld ms, %ld ms after its last "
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
				fprintf(stderr, "zypernet: the game ended at %ld ms, %ld ms after the look before\n",
				        now - g_start_ms, now - before);
				return finish(NULL, "ended");
			}
		}
		if (!moved) wait_for_input(last_beat, last_look);
	}
}

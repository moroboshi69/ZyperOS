/* SPDX-License-Identifier: GPL-3.0-only */
/* zycast: the handheld's picture and sound on a TV that is a Cast receiver.
 * The launcher finds the TVs (castfind.h) and starts this for the one the
 * player picked; it ends with SIGTERM, or by itself.
 *
 *     zycast --tv IP --port N [--if NAME] (--cap SOCKET | --cap-file FILE | --test)
 *            [--fps N] [--half] [--delay MS] [--sound-only-ok] [--state FILE]
 *            [--launcher-fd N]
 *
 * What it does, in order, and each step waits for the receiver's word:
 *
 *   1. The control channel (castlink.h): TLS to IP:N.
 *   2. CONNECT, and LAUNCH of the mirroring app that every receiver with a
 *      screen has. The receiver's status names the app's session.
 *   3. The source is opened (the capture, as Share Screen's sender has it:
 *      ../zystream/source.h) and its first picture gives the size.
 *   4. An OFFER of that size (caststream.h) on the app's conversation, with
 *      keys made here for this session alone. The ANSWER names a UDP port.
 *   5. Frames to that port (castsend.h), from the one encoder
 *      (../zystream/encoder.h): H.264 and Opus. What the receiver says back
 *      comes from that port and that address alone; anything else on our UDP
 *      socket is dropped unread.
 *   6. The end: STOP of the session, the conversations closed. Also when the
 *      receiver says nothing for CAST_SILENT_MS, when its channel closes,
 *      when the capture ends (the screen went off), when the launcher is
 *      gone, and at SIGTERM. A receiver that was asked for its app and has
 *      not named the session yet cannot be told to stop it: a program of
 *      its own waits for the name, LATE_MS at most, and tells it then
 *      (late_stop). So Stop is done at once here, and the TV does not stay
 *      on an app with no picture.
 *
 * A line each on stdout: "CONNECTED", "WATCHING w h" once frames go, "ENDED
 * why", where why is one word: stopped (SIGTERM), no-tv (no way to it),
 * closed (its channel closed or broke), cannot (it has no mirroring), refused
 * (it does not take this picture), sound-only (it takes no picture), taken
 * (somebody started something else on it), silent (it said nothing about
 * the stream for CAST_SILENT_MS), no-answer (a step got no answer in ten
 * seconds), net (the handheld is on another network, or on none), screen-off
 * (the capture ended), no-source (the capture did not answer, or found no
 * display to read), launcher (the launcher is gone), offer, say.
 *
 * It is one network's. --if names the interface the TV was found on (the
 * handheld's Wi-Fi): both sockets are held to it, so nothing of a share
 * leaves by another way when the routes change, and it does not start where
 * the system refuses that. And the handheld's own address at the start is
 * kept: when the interface no longer has it (another network, or none), the
 * share ends at once (why: net). The launcher looks for the same.
 *
 * A share lives no longer than the launcher that started it, which alone
 * shows on the handheld that the screen is shared. --launcher-fd is the read
 * end of a pipe whose other end only the launcher holds, for as long as it
 * lives: nothing is ever written there, and when the launcher is gone in any
 * way, a crash too, the pipe ends and the share with it (why: launcher).
 *
 * How it goes is told to the launcher in FILE (--state), whole at every
 * moment: "pid N", "state connecting|watching|ended", "why
 * WORD", "slow 0|1", "rtt MS", "waiting FRAMES", "sound 0|1", "beat N",
 * "capture 0|1".
 * After the end the file stays, for the launcher to read the why and remove.
 * A file that holds another zycast's pid is left as it is: this one was told
 * to end and a new share has begun, and its goodbye to the TV, up to half a
 * second long, must not write "ended" over it.
 *
 * "sound" and "beat" are for the handheld's speaker, which is silent only
 * while the TV really plays (../speakerquiet.h). "watching" does not say
 * that: a TV can take the picture and no sound, and a capture can have none
 * to give. So "sound" is 1 from the first piece of sound that went out, and
 * 0 again once none has for CAST_SOUND_MS: a piece with no room on the TV,
 * or a short pause of the source, changes nothing. "beat" goes up once a
 * second from the start to the end, so a zycast that lives and hangs is
 * told from one that works.
 *
 * "capture" is 1 from the moment the TV answered and the capture is read:
 * it ends by itself with no reader, a TV can take longer than that, and the
 * launcher, which starts it, starts it again at this word.
 *
 * "slow" is for one line on the handheld's screen: the TV is too far behind
 * to play on it. The receiver's own hold (--delay) is not counted: that is
 * always there. Slow is what comes on top (the four numbers at CAST_SLOW_*).
 *
 * A screen that is private is never mirrored: the
 * capture gives a card in its place, and this program has no say in it.
 *
 * The receiver holds each frame for --delay ms before it shows it (200
 * unless said: a browser's own value), so a TV is that far behind the
 * handheld at best. Sound and picture keep their one clock, the sound's. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <openssl/rand.h>

#include "../zypernet/rate.h"
#include "../zystream/encoder.h"
#include "../zystream/source.h"
#include "castctl.h"
#include "castlink.h"
#include "castsend.h"

#define APP             "0F5096E8"
#define NS_STREAM       "urn:x-cast:com.google.cast.webrtc"
#define CAST_SILENT_MS  15000
#define CAST_SOUND_MS   2000
#define CAST_BEAT_MS    1000
#define FRAME_MAX       (512 * 1024)
#define LATE_MS         8000             /* a TV that wakes names its session late; ten seconds is where we give up on one */
#define LOG_MS          10000            /* the measured values in the log */

/* When the TV is "slow". A home Wi-Fi's round trip is 2 to 20 ms, and the
 * receiver holds a frame for 200 ms: 150 ms more on the way nearly doubles
 * what the eye sees, and 12 pictures not acknowledged are 0.4 s of them at
 * 30 a second. Said after it lasted CAST_SLOW_FOR_MS, and taken back after
 * CAST_WELL_FOR_MS under the lower pair: two limits with a gap, and a time
 * on each side, so that the line does not flicker. First numbers, not yet
 * seen on a real TV: the log has the worst of each ten seconds. */
#define CAST_SLOW_FOR_MS    3000
#define CAST_WELL_FOR_MS    5000

typedef enum { S_SHAKE, S_LAUNCH, S_PICTURE, S_OFFER, S_STREAM } stage;

static castlink g_link;
static castsend g_video, g_sound;
static zn_rate g_rate;
static bool g_pending;                   /* a new source picture or a PLI awaits room */
static stage g_stage = S_SHAKE;
static char g_session[64], g_transport[64];
static int g_udp = -1, g_launcher = -1, g_fps = 30, g_delay = 200, g_request = 1, g_offer_seq;
static struct sockaddr_in g_tv, g_media;
static bool g_half, g_want_key = true, g_with_video, g_with_sound, g_sound_only_ok;
static src_kind g_kind;
static const char *g_where;
static src_picture g_first;
static int64_t g_heard_ms, g_ping_ms, g_report_ms, g_stage_ms;
static const char *g_why, *g_state, *g_if;
static uint8_t g_own[4];
static bool g_has_own;
static int64_t g_net_ms;
static bool g_slow;
static bool g_asked;                     /* a PING not answered yet (cast_pong_due) */
static int64_t g_slow_since, g_well_since, g_logged_ms, g_worst_waiting;
static int g_worst_rtt;
static bool g_sound_goes;                /* the state's "sound" */
static int64_t g_sound_ms, g_beat_ms;    /* the last piece of sound sent, 0 for none yet; the last beat */
static unsigned g_beat;
static volatile sig_atomic_t g_term;
static long g_pid;                       /* this share's, in the child of late_stop too */

static void on_term(int sig) { (void)sig; g_term = 1; }

static int64_t now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* The time as a report says it: seconds since 1900 and their fraction */
static uint64_t ntp_now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_REALTIME, &t);
	return (uint64_t)((uint32_t)t.tv_sec + 2208988800u) << 32 | (uint32_t)((uint64_t)t.tv_nsec * 4294967296ull / 1000000000ull);
}

/* The state's file is another zycast's now (the comment at the top). Asked from
 * the second write on: at the first, what is there is an older run's. */
static bool state_taken(void)
{
	static bool wrote;
	char text[64] = "", mine[32];
	FILE *f;

	if (!wrote) { wrote = true; return false; }
	if (!(f = fopen(g_state, "r"))) return false;
	if (!fgets(text, sizeof text, f)) text[0] = 0;
	fclose(f);
	snprintf(mine, sizeof mine, "pid %ld\n", g_pid);
	return text[0] && strcmp(text, mine);
}

/* The state's file, whole by a rename (the comment at the top) */
static void state_keep(const char *ended)
{
	char part[600];
	FILE *f;

	if (!g_state || snprintf(part, sizeof part, "%s.part", g_state) >= (int)sizeof part || state_taken()) return;
	if (!(f = fopen(part, "w"))) return;
	fprintf(f, "pid %ld\nstate %s\nwhy %s\nslow %d\nrtt %d\nwaiting %lld\nsound %d\nbeat %u\ncapture %d\n", (long)getpid(),
		ended ? "ended" : g_stage == S_STREAM ? "watching" : "connecting", ended ? ended : "-", g_slow,
		g_video.rtt_ms, (long long)(g_video.next - g_video.checkpoint - 1), !ended && g_sound_goes, g_beat,
		!ended && g_stage >= S_PICTURE);
	if (fclose(f) == 0) rename(part, g_state);
	else unlink(part);
}

/* The slow line's rule (CAST_SLOW_*), looked at once a turn */
static void slow_look(int64_t now)
{
	const int64_t waiting = g_video.next - g_video.checkpoint - 1;
	const bool bad = g_video.rtt_ms > CAST_SLOW_RTT_MS || waiting > CAST_SLOW_FRAMES;
	const bool well = g_video.rtt_ms < CAST_WELL_RTT_MS && waiting < CAST_WELL_FRAMES;

	if (!bad) g_slow_since = 0;
	else if (!g_slow_since) g_slow_since = now;
	if (!well) g_well_since = 0;
	else if (!g_well_since) g_well_since = now;
	if (!g_slow && g_slow_since && now - g_slow_since >= CAST_SLOW_FOR_MS) { g_slow = true; state_keep(NULL); }
	if (g_slow && g_well_since && now - g_well_since >= CAST_WELL_FOR_MS) { g_slow = false; state_keep(NULL); }
	if (g_video.rtt_ms > g_worst_rtt) g_worst_rtt = g_video.rtt_ms;
	if (waiting > g_worst_waiting) g_worst_waiting = waiting;
	if (now - g_logged_ms >= LOG_MS) {
		if (g_logged_ms) fprintf(stderr, "zycast: worst of 10 s: rtt_ms=%d waiting=%lld, slow=%d, pictures=%lld taken=%lld\n", g_worst_rtt,
			(long long)g_worst_waiting, g_slow, (long long)g_video.next, (long long)(g_video.checkpoint + 1));
		g_logged_ms = now;
		g_worst_rtt = 0;
		g_worst_waiting = 0;
	}
}

/* The state's beat, at every stage and for a stream of sound alone too; the
 * file's numbers are a second old at most by it */
static void beat(int64_t now)
{
	if (now - g_beat_ms < CAST_BEAT_MS) return;
	g_beat_ms = now;
	g_beat++;
	state_keep(NULL);
}

/* Whether sound goes out, looked at once a turn and kept when it changed */
static void sound_look(int64_t now)
{
	const bool goes = g_with_sound && g_sound_ms && now - g_sound_ms < CAST_SOUND_MS;

	if (goes == g_sound_goes) return;
	g_sound_goes = goes;
	fprintf(stderr, "zycast: sound %s\n", goes ? "goes to the TV" : "no longer goes to the TV");
	state_keep(NULL);
}

/* The handheld still has the address this share started with, on the
 * interface it started on (any, with none named) */
static bool own_still(void)
{
	struct ifaddrs *all, *a;
	bool ok = false;

	if (getifaddrs(&all) != 0) return true;         /* no answer is no news */
	for (a = all; a && !ok; a = a->ifa_next) {
		if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || !(a->ifa_flags & IFF_UP)) continue;
		if (g_if && strcmp(a->ifa_name, g_if)) continue;
		ok = !memcmp(&((struct sockaddr_in *)(void *)a->ifa_addr)->sin_addr, g_own, 4);
	}
	freeifaddrs(all);
	return ok;
}

static void line(const char *text)
{
	puts(text);
	fflush(stdout);
}

static const char *const STAGES[] = { "connect", "start its app", "read the screen", "agree on the stream", "play" };

/* Each step with how long the one before it took: what a report about a TV
 * nobody here has can be read by. No name and no address, in any line. */
static void to_stage(stage s)
{
	const int64_t now = now_ms();

	if (s != g_stage) fprintf(stderr, "zycast: %s: done in %lld ms\n", STAGES[g_stage], (long long)(now - g_stage_ms));
	g_stage = s;
	g_stage_ms = now;
	state_keep(NULL);
}

static void say(size_t n, const uint8_t *msg)
{
	if (!n || !castlink_send(&g_link, msg, n)) g_why = "say";
}

static void media_out(void *ctx, const uint8_t *pkt, size_t n)
{
	(void)ctx;
	sendto(g_udp, pkt, n, 0, (const struct sockaddr *)&g_media, sizeof g_media);
}

static uint32_t video_ts(int64_t at) { return (uint32_t)(at * 15 / 8); }

static bool offer(void)
{
	static char json[2048];
	static uint8_t msg[4096];
	cast_stream v = { 0 }, a = { 0 };
	uint16_t r[4];
	size_t n;

	if (RAND_bytes(v.key, 16) != 1 || RAND_bytes(v.mask, 16) != 1 || RAND_bytes(a.key, 16) != 1 || RAND_bytes(a.mask, 16) != 1 ||
	    RAND_bytes((uint8_t *)r, sizeof r) != 1) return false;
	/* The sound's number under the picture's: a receiver serves the lower first */
	a.ssrc = 1 + r[0] % 50000;
	v.ssrc = 50001 + r[1] % 50000;
	a.seq = r[2];
	v.seq = r[3];
	a.pt = CAST_PT_SOUND;
	v.pt = CAST_PT_VIDEO;
	castsend_start(&g_video, &v, g_delay);
	castsend_start(&g_sound, &a, g_delay);
	g_offer_seq = g_request++;
	n = cast_offer(json, sizeof json, g_offer_seq, &v, &a, g_first.w, g_first.h, g_fps, enc_kbps(g_first.w, g_first.h, g_fps), g_delay);
	if (!n) return false;
	say(cast_write(msg, sizeof msg, CAST_SENDER, g_transport, NS_STREAM, json), msg);
	return true;
}

static void answer(const cast_msg *m)
{
	cast_reply r;

	if (!cast_answer((const char *)m->data, m->len, g_offer_seq, &r)) { g_why = "refused"; return; }
	if (!r.video && !g_sound_only_ok) { g_why = "sound-only"; return; }
	zn_rate_reset(&g_rate, g_fps);
	g_with_video = r.video;
	g_with_sound = r.sound;
	g_video.s.theirs = r.video_theirs;
	g_sound.s.theirs = r.sound_theirs;
	g_media = g_tv;
	g_media.sin_port = htons(r.port);
	g_heard_ms = now_ms();
	g_want_key = true;
	to_stage(S_STREAM);
	fprintf(stderr, "zycast: the TV takes picture=%d sound=%d, %dx%d at %d, held %d ms\n", r.video, r.sound, g_first.w, g_first.h, g_fps, g_delay);
	printf("WATCHING %d %d\n", g_first.w, g_first.h);
	fflush(stdout);
}

static void on_msg(const cast_msg *m, void *ctx)
{
	uint8_t msg[512];
	cast_news news;

	(void)ctx;
	if (!strcmp(m->ns, NS_STREAM)) {
		/* Only the app we started, and only while its answer is waited for */
		if (g_stage == S_OFFER && !m->binary && !strcmp(m->source, g_transport)) answer(m);
		return;
	}
	cast_heard(m, APP, &news);
	if (news.kind == CAST_PING) g_asked = true;
	else if (news.kind == CAST_CLOSE) g_why = "closed";
	else if (news.kind == CAST_LAUNCH_ERROR) g_why = "cannot";
	else if (news.kind == CAST_STATUS) {
		if (g_stage == S_LAUNCH && news.runs) {
			snprintf(g_session, sizeof g_session, "%s", news.session);
			snprintf(g_transport, sizeof g_transport, "%s", news.transport);
			say(cast_say_connect(msg, sizeof msg, g_transport), msg);
			to_stage(S_PICTURE);
		} else if (g_stage > S_LAUNCH && !news.runs) g_why = "taken";       /* somebody used its remote */
	}
}

/* What the receiver says about the stream: from its address and port alone */
static void udp_in(void)
{
	for (int i = 0; i < 64; i++) {
		uint8_t d[2048];
		struct sockaddr_in from;
		socklen_t fl = sizeof from;
		const ssize_t n = recvfrom(g_udp, d, sizeof d, 0, (struct sockaddr *)&from, &fl);
		const uint32_t mid = (uint32_t)(ntp_now() >> 16);
		cast_feedback f;

		if (n < 0) return;
		if (g_stage != S_STREAM || from.sin_addr.s_addr != g_media.sin_addr.s_addr || from.sin_port != g_media.sin_port) continue;
		if (n < 8 || d[0] < 128 || d[0] >= 192 || d[1] < 192 || d[1] >= 224) continue;      /* RTCP (RFC 5761) */
		if (g_with_sound && cast_rtcp_read(d, (size_t)n, &g_sound.s, &f)) {
			g_heard_ms = now_ms();
			castsend_heard(&g_sound, &f, mid, g_heard_ms, media_out, NULL);
		}
		if (g_with_video && cast_rtcp_read(d, (size_t)n, &g_video.s, &f)) {
			int pressure;
			g_heard_ms = now_ms();
			if (castsend_heard(&g_video, &f, mid, g_heard_ms, media_out, NULL)) g_want_key = g_pending = true;
			if (castsend_pressure(&g_video, &f, mid, &pressure)) {
				const int before = zn_rate_fps(&g_rate);
				const int fps = zn_rate_update(&g_rate, g_heard_ms, pressure);
				if (before != fps) fprintf(stderr, "zycast: picture rate %d fps\n", fps);
			}
		}
	}
}

static void report(castsend *c, int rate)
{
	uint8_t pk[CAST_REPORT];
	uint32_t ts;
	int64_t sent;

	if (!castsend_last(c, &ts, &sent)) return;
	cast_report(&c->s, ntp_now(), ts + (uint32_t)((now_ms() - sent) * rate / 1000), pk);
	media_out(NULL, pk, sizeof pk);
}

/* Sound goes first, on its own clock. Bound a turn by one send window so
 * that even a source with a backlog yields to receiver feedback. */
static void pump_sound(void)
{
	static int16_t pcm[ENC_SOUND * 2];
	static int fill;
	static int64_t pcm_at;

	for (int i = 0; i < CASTSEND_FRAMES; i++) {
		int64_t at;
		const int n = src_sound(pcm + fill * 2, ENC_SOUND - fill, &at);
		uint8_t op[400];
		int len;

		if (n <= 0) break;
		if (fill && at != pcm_at + fill) {
			memmove(pcm, pcm + fill * 2, (size_t)n * 2 * sizeof pcm[0]);
			fill = 0;
		}
		if (!fill) pcm_at = at;
		fill += n;
		if (fill < ENC_SOUND) continue;
		fill = 0;
		/* Each piece stands alone. With no room, silence, as before. */
		if (!castsend_room(&g_sound)) continue;
		len = enc_sound(pcm, op, sizeof op);
		if (len > 0 &&
		    castsend_frame_out(&g_sound, op, (size_t)len, true, (uint32_t)pcm_at, now_ms(), media_out, NULL))
			g_sound_ms = now_ms();
	}
}

/* One new picture at most per turn. Read the source even when its picture
 * is not due: it applies the capture sign and privacy rules to sound too.
 * Keep the offer, encoder rate, dimensions and quality unchanged. */
static void pump(void)
{
	static uint8_t frame[FRAME_MAX];
	static int64_t last_at = -1;
	const uint8_t *au;
	size_t len;
	src_picture p;
	/* The offer described the picture then. A card or a new frame
	 * may have replaced it while the TV answered. */
	const bool have = src_next(&p);
	if (src_ended()) return;
	if (g_with_sound) pump_sound();
	if (!g_with_video) return;
	if (have) {
		g_pending = true;
		if (src_privacy_changed()) g_want_key = true;
	}
	if (!g_pending || !castsend_room(&g_video)) return;
	if (!g_want_key && !zn_rate_due(&g_rate, have ? p.at : src_now(), last_at)) return;
	/* A late checkpoint, a picture skipped just before a pause, or a
	 * request for a whole picture on a still screen: the source keeps
	 * the newest permitted picture. Never queue an old buffer pointer. */
	if (!have && !src_again(&p)) return;
	p.at = zn_video_stamp(p.at, last_at);
	const bool key = g_want_key || !g_video.next;
	/* Never continue a chain after an unsent reference picture. */
	if (!enc_picture(&p, g_fps, key, &au, &len) || len > sizeof frame) {
		g_why = "encode";
		return;
	}
	const bool whole = len > 4 && (au[4] & 0x1f) == 7;
	if (key && !whole) { g_why = "key"; return; }
	memcpy(frame, au, len);
	if (!cast_annexb(frame, len) ||
	    !castsend_frame_out(&g_video, frame, len, whole, video_ts(p.at), now_ms(), media_out, NULL)) {
		g_why = "video";
		return;
	}
	last_at = p.at;
	g_want_key = g_pending = false;
}

static void late_msg(const cast_msg *m, void *ctx)
{
	cast_news news;

	(void)ctx;
	if (!strcmp(m->ns, NS_STREAM)) return;
	cast_heard(m, APP, &news);
	if (news.kind == CAST_STATUS && news.runs) snprintf(g_session, sizeof g_session, "%s", news.session);
	else if (news.kind == CAST_LAUNCH_ERROR || news.kind == CAST_CLOSE) g_why = "closed";
}

/* The app was asked for and its session has no name yet. The one who waits
 * for it is a child with the channel alone, so this program ends now, as the
 * launcher waits for. It ends without a word where a newer share has begun:
 * the session named then is that one's. So it does too where the newer one is
 * to another TV: this one then stays on the empty app until somebody leaves it
 * there. True when the child has the channel. */
static bool late_stop(void)
{
	const int64_t t0 = now_ms();
	uint8_t msg[512];
	const pid_t pid = fork();

	if (pid) return pid > 0;
	g_term = 0;
	g_why = NULL;
	close(g_udp);
	while (!g_term && !g_why && !g_session[0] && now_ms() - t0 < LATE_MS) {
		struct pollfd p = { castlink_fd(&g_link), castlink_wants(&g_link), 0 };

		poll(&p, 1, castlink_more(&g_link) ? 0 : 100);
		if (!castlink_turn(&g_link, late_msg, NULL) || (g_state && state_taken())) break;
	}
	if (g_session[0] && !(g_state && state_taken())) {
		castlink_send(&g_link, msg, cast_say_stop(msg, sizeof msg, g_session, g_request++));
		castlink_send(&g_link, msg, cast_say_close(msg, sizeof msg, CAST_RECEIVER));
		for (int i = 0; i < 10 && g_link.waiting && castlink_turn(&g_link, NULL, NULL); i++) {
			struct pollfd p = { castlink_fd(&g_link), POLLOUT, 0 };

			poll(&p, 1, 50);
		}
		fprintf(stderr, "zycast: the TV's app is stopped, %lld ms after the end\n", (long long)(now_ms() - t0));
	}
	castlink_close(&g_link);
	_exit(0);
}

int main(int argc, char **argv)
{
	bool late = false;
	const char *tv = NULL;
	int port = 0, sources = 0;
	uint8_t addr[4], msg[512];
	struct sockaddr_in any = { 0 };

	for (int i = 1; i < argc; i++) {
		const char *v = i + 1 < argc ? argv[i + 1] : NULL;

		if (!strcmp(argv[i], "--tv") && v) tv = v, i++;
		else if (!strcmp(argv[i], "--port") && v) port = atoi(v), i++;
		else if (!strcmp(argv[i], "--fps") && v) g_fps = atoi(v), i++;
		else if (!strcmp(argv[i], "--delay") && v) g_delay = atoi(v), i++;
		else if (!strcmp(argv[i], "--cap") && v) g_kind = SRC_CAPTURE, g_where = v, sources++, i++;
		else if (!strcmp(argv[i], "--cap-file") && v) g_kind = SRC_FILE, g_where = v, sources++, i++;
		else if (!strcmp(argv[i], "--test")) g_kind = SRC_TEST, sources++;
		else if (!strcmp(argv[i], "--half")) g_half = true;
		else if (!strcmp(argv[i], "--sound-only-ok")) g_sound_only_ok = true;
		else if (!strcmp(argv[i], "--state") && v) g_state = v, i++;
		else if (!strcmp(argv[i], "--if") && v) g_if = v, i++;
		else if (!strcmp(argv[i], "--launcher-fd") && v && atoi(v) > 2) g_launcher = atoi(v), i++;
		else sources = 9, i = argc;
	}
	if (!tv || inet_pton(AF_INET, tv, addr) != 1 || port < 1 || port > 65535 || sources != 1 || g_fps < 1 || g_fps > 60 || g_delay < 0 || g_delay > 5000) {
		fprintf(stderr, "usage: zycast --tv IP --port N (--cap SOCKET | --cap-file FILE | --test) [--fps N] [--half] [--delay MS] [--state FILE] [--launcher-fd N]\n");
		return 2;
	}
	g_pid = (long)getpid();
	signal(SIGPIPE, SIG_IGN);
	signal(SIGTERM, on_term);
	signal(SIGINT, on_term);
	g_tv.sin_family = AF_INET;
	memcpy(&g_tv.sin_addr.s_addr, addr, 4);
	any.sin_family = AF_INET;
	g_udp = socket(AF_INET, SOCK_DGRAM, 0);
	if (g_udp < 0 || !castlink_hold(g_udp, g_if) || bind(g_udp, (struct sockaddr *)&any, sizeof any) || fcntl(g_udp, F_SETFL, O_NONBLOCK) ||
	    !castlink_open(&g_link, addr, (uint16_t)port, g_if)) {
		line("ENDED no-tv");
		state_keep("no-tv");
		return 1;
	}
	g_stage_ms = now_ms();
	to_stage(S_SHAKE);

	while (!g_term && !g_why) {
		struct pollfd p[4] = { { castlink_fd(&g_link), castlink_wants(&g_link), 0 }, { g_udp, POLLIN, 0 }, { -1, POLLIN, 0 }, { g_launcher, POLLIN, 0 } };
		const bool open = src_is_open();
		int64_t now;

		if (open) p[2].fd = src_fd();
		if (poll(p, 4, castlink_more(&g_link) ? 0 : open ? src_wait_ms() : 50) < 0) p[3].revents = 0;     /* a signal: nothing was looked at */
		/* The launcher writes nothing there, so any word on it is its end */
		if (p[3].revents) { g_why = "launcher"; break; }
		now = now_ms();
		beat(now);
		if (!castlink_turn(&g_link, on_msg, NULL)) { g_why = "closed"; break; }
		{
			const size_t n = cast_pong_due(msg, sizeof msg, &g_asked, g_link.waiting);

			if (n) say(n, msg);
		}
		udp_in();
		if (!g_has_own && castlink_ready(&g_link)) g_has_own = castlink_own(&g_link, g_own);
		if (g_has_own && now - g_net_ms >= 1000) {
			g_net_ms = now;
			if (!own_still()) { g_why = "net"; break; }
		}
		if (g_stage == S_SHAKE && castlink_ready(&g_link)) {
			say(cast_say_connect(msg, sizeof msg, CAST_RECEIVER), msg);
			say(cast_say_launch(msg, sizeof msg, APP, g_request++), msg);
			g_ping_ms = now;
			line("CONNECTED");
			to_stage(S_LAUNCH);
		}
		if (g_stage >= S_LAUNCH && now - g_ping_ms >= CAST_PING_MS) {
			say(cast_say_ping(msg, sizeof msg), msg);
			g_ping_ms = now;
		}
		if (g_stage == S_PICTURE) {
			if (!open && !src_open(g_kind, g_where, g_fps, g_half)) { g_why = "no-source"; break; }
			if (src_next(&g_first) || src_again(&g_first)) {
				g_pending = true;
				if (!offer()) { g_why = "offer"; break; }
				to_stage(S_OFFER);
			} else if (src_nothing(SRC_NOTHING_MS)) {
				g_why = "no-source";
				break;
			}
		}
		/* A receiver that does not answer a step in ten seconds will not */
		if (g_stage != S_STREAM && now - g_stage_ms > 10000) { g_why = "no-answer"; break; }
		if (g_stage != S_STREAM) continue;
		pump();
		sound_look(now);
		castsend_tick(&g_sound, now, media_out, NULL);
		castsend_tick(&g_video, now, media_out, NULL);
		if (now - g_report_ms >= CAST_REPORT_MS) {
			g_report_ms = now;
			if (g_with_video) report(&g_video, 90000);
			if (g_with_sound) report(&g_sound, 48000);
		}
		if (g_with_video) slow_look(now);
		if (src_ended()) { g_why = "screen-off"; break; }
		if (now - g_heard_ms > CAST_SILENT_MS) { g_why = "silent"; break; }
	}

	/* The end: the session stopped and the conversations closed, said in the
	 * half second the channel is given to take it */
	if (castlink_ready(&g_link)) {
		if (g_session[0]) castlink_send(&g_link, msg, cast_say_stop(msg, sizeof msg, g_session, g_request++));
		if (g_transport[0]) castlink_send(&g_link, msg, cast_say_close(msg, sizeof msg, g_transport));
		/* Not on a network that was left, and not where the TV said that it has no such app */
		late = g_stage == S_LAUNCH && (!g_why || !strcmp(g_why, "launcher") || !strcmp(g_why, "no-answer")) && late_stop();
		if (!late) castlink_send(&g_link, msg, cast_say_close(msg, sizeof msg, CAST_RECEIVER));
		for (int i = 0; i < 10 && !late && g_link.waiting && castlink_turn(&g_link, NULL, NULL); i++) {
			struct pollfd p = { castlink_fd(&g_link), POLLOUT, 0 };

			poll(&p, 1, 50);
		}
	}
	fprintf(stderr, "zycast: ended (%s) at: %s, after %lld ms of it\n", g_why ? g_why : "stopped", STAGES[g_stage], (long long)(now_ms() - g_stage_ms));
	fprintf(stderr, "zycast: frames picture=%lld sound=%lld, packets again picture=%ld sound=%ld\n",
		(long long)g_video.next, (long long)g_sound.next, g_video.again, g_sound.again);
	if (!late) castlink_close(&g_link);     /* a close says goodbye on the channel, which is the child's now */
	if (src_is_open()) src_close();
	enc_close();
	castsend_end(&g_video);
	castsend_end(&g_sound);
	state_keep(g_why ? g_why : "stopped");
	printf("ENDED %s\n", g_why ? g_why : "stopped");
	fflush(stdout);
	return 0;
}

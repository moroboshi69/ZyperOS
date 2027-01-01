/* SPDX-License-Identifier: GPL-3.0-only */
/* A slow picture encoder: each time it finishes, the capture already has
 * another picture and 40 ms of sound. Stop after three so a sender that
 * never yields fails the check instead of hanging it. No wall clock needed. */
#include <stdio.h>
#include <string.h>

#include "../src/zystream/encoder.h"
#include "../src/zystream/pixels.h"
#include "zycap-write.h"

static zcw capture;
static int pictures, sounds;
static bool inject = true;

static bool slow_picture(const src_picture *p, int fps, bool key, const uint8_t **au, size_t *len)
{
	static const int16_t pcm[2 * ENC_SOUND * 2];

	if (!enc_picture(p, fps, key, au, len)) {
		fputs("FAIL picture encoder\n", stderr);
		exit(1);
	}
	if (!inject) return true;
	zcw_sound(&capture, pcm, 2 * ENC_SOUND);
	if (++pictures < 3)
		zcw_picture(&capture, 16, 16, CAP_NV12, CAP_SIGNED, pictures * 2 * ENC_SOUND);
	return true;
}

static int count_sound(const int16_t *pcm, uint8_t *out, int cap)
{
	const int n = enc_sound(pcm, out, cap);

	if (n > 0) sounds++;
	return n;
}

/* A link of `rate` bytes a millisecond and 5 ms each way under the exact
 * pictures, on a clock that two_ways() moves: minutes of it in no time. Each
 * picture is in the link at once, as one fits in the channel's own room. */
static struct {
	int64_t ms, free_ms, back_ms;
	int rate, parts;
	size_t most;                    /* of what a trial has sent */
	uint32_t serial;
} way;

static int way_clock(clockid_t id, struct timespec *t)
{
	if (!way.ms) return clock_gettime(id, t);
	*t = (struct timespec){ .tv_sec = way.ms / 1000, .tv_nsec = way.ms % 1000 * 1000000 };
	return 0;
}

static bool way_ready(const zs_channel *ch) { return ch; }

static int way_send(zs_pixels *p, zs_channel *ch)
{
	(void)ch;
	if (!p->image) return 0;
	way.free_ms = (way.free_ms > way.ms ? way.free_ms : way.ms) + (int64_t)p->size / way.rate;
	way.back_ms = way.free_ms + 10;
	if (!p->whole) {
		way.parts++;
		if (p->size > way.most) way.most = p->size;
	}
	p->sent = p->size;
	p->waiting = ++way.serial;
	pixels_release(p->image);
	p->image = NULL;
	return 0;
}

#define enc_picture slow_picture
#define enc_sound count_sound
#define clock_gettime way_clock
#define channel_ready way_ready
#define pixels_send way_send
#define main zystream_main
#include "../src/zystream/main.c"
#undef main
#undef enc_sound
#undef enc_picture
#undef clock_gettime
#undef channel_ready
#undef pixels_send

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static void two_rates(void)
{
	viewer *a = &g_v[0], *b = &g_v[1];
	rtcp_asks bad = { .report = true, .loss = 10, .highest = 20 };
	const char token[] = "abcdefghijklmnopqrstuvwx";
	char body[64];

	a->used = a->ready = a->with_sound = true;
	g_rgb_source = true;
	a->channel = (zs_channel *)(void *)&way;
	a->way.exact = true;
	a->pixels.ack_ms = 71;
	REQUIRE(capture_fps() == 15);
	a->hidden = true;
	REQUIRE(capture_fps() == 3);
	a->hidden = false;
	a->pixels.ack_ms = 10;
	g_half = true;
	REQUIRE(capture_fps() == 15);
	g_half = false;
	REQUIRE(capture_fps() == 30);
	a->way.exact = false;                 /* its H.264 is as quick as any */
	a->pixels.ack_ms = 71;
	REQUIRE(capture_fps() == 30);
	g_rgb_source = false;
	a->channel = NULL;
	a->pixels.ack_ms = 0;
	b->used = b->ready = b->with_sound = true;
	a->video.packets = b->video.packets = 100;
	a->video.seq = b->video.seq = 110;
	zn_rate_reset(&a->rate, 30);
	zn_rate_reset(&b->rate, 30);
	memcpy(a->control, token, sizeof token);
	feedback(a, &(rtcp_asks){ .report = true, .highest = 9 }, 900);
	REQUIRE(!a->reported);
	feedback(a, &bad, 1000);              /* baseline */
	bad.highest++;
	feedback(a, &bad, 1500);
	feedback(a, &bad, 2600);              /* duplicate */
	REQUIRE(!a->rate.slow);
	bad.highest = 200;                    /* beyond the last packet */
	feedback(a, &bad, 2601);
	REQUIRE(!a->rate.slow && a->highest == 21);
	bad.highest = 22;
	feedback(a, &bad, 2700);
	REQUIRE(a->rate.slow && zn_rate_fps(&a->rate) == 15 && zn_rate_fps(&b->rate) == 30);
	REQUIRE(!zn_rate_due(&a->rate, 1600, 0) && zn_rate_due(&a->rate, 3200, 0));
	REQUIRE(zn_rate_due(&b->rate, 1600, 0));
	REQUIRE(!zn_rate_due(&a->rate, 3199, 3200) && zn_video_stamp(3199, 3200) > 3200);
	zn_rate isolated;
	zn_rate_reset(&isolated, 30);
	REQUIRE(zn_rate_update(&isolated, 100, 1) == 30);
	REQUIRE(zn_rate_update(&isolated, 30100, 1) == 30);
	REQUIRE(zn_rate_update(&isolated, 31100, 1) == 15);
	REQUIRE(zn_rate_update(&isolated, 32100, -1) == 15);
	REQUIRE(zn_rate_update(&isolated, 33200, 0) == 15);
	REQUIRE(zn_rate_update(&isolated, 35200, -1) == 15);
	REQUIRE(zn_rate_update(&isolated, 38200, -1) == 30);
	REQUIRE(a->need_key && !b->need_key);

	/* New viewers must not wait on the other group's video, and only
	 * one encode can run per pass through the control sockets. */
	inject = false;
	memset(g_lane, 0, sizeof g_lane);
	g_next_lane = 0;
	zcw_tick(&capture, 9600);
	zcw_picture(&capture, 16, 16, CAP_NV12, CAP_SIGNED, 9600);
	pump();
	REQUIRE(g_more && b->video.packets > 100 && a->video.packets == 100);
	uint32_t sent = b->video.packets;
	pump();
	REQUIRE(!g_more && a->video.packets > 100 && b->video.packets == sent);
	REQUIRE(!a->need_key && !g_half);
	REQUIRE(g_lane[0].active && g_lane[1].active);

	/* Sixty source frames on the capture clock. Each group sends
	 * complete prediction chains without reducing dimensions. */
	unsigned counts[2] = {0};
	enc_stat from, to;
	int64_t base = g_lane[1].at, now = now_ms();
	enc_stats(&from);
	for (int i = 1; i <= 60; i++) {
		const int64_t at = base + 1600 * i;
		src_picture p;
		zcw_picture(&capture, 16, 16, CAP_NV12, CAP_SIGNED, at);
		REQUIRE(src_next(&p));
		for (int j = 0; j < 2; j++) {
			if (!video_due(j, true, at, now)) continue;
			send_picture(j, &p, now);
			REQUIRE(!g_lane[j].pending && g_lane[j].at == at);
			counts[j]++;
		}
	}
	enc_stats(&to);
	REQUIRE(counts[0] == 60 && counts[1] == 30 && to.pictures == from.pictures + 90);
	REQUIRE(to.keys == from.keys);
	/* A private card must get through even before the next slow tick. */
	a->need_key = true;
	a->key_ms = now_ms();
	zcw_tick(&capture, base + 96100);
	zcw_picture(&capture, 16, 16, CAP_NV12, CAP_HIDDEN, base + 96100);
	uint32_t last = a->video.packets;
	pump();
	REQUIRE(g_more);
	pump();
	REQUIRE(a->video.packets > last && !a->need_key);
	REQUIRE(!g_half);
	for (int i = 0; i <= 3; i++) {
		rtcp_asks good = { .report = true, .highest = (uint32_t)(23 + i) };
		feedback(a, &good, 3000 + i * 1000);
		REQUIRE(a->rate.slow == (i < 3));
	}
	REQUIRE(a->need_key);
	strcpy(body, "abcdefghijklmnopqrstuvwx 2 0");
	REQUIRE(picture_request(body, strlen(body)) == 200 && a->hidden && !b->hidden);
	body[25] = '1';
	body[27] = '1';
	REQUIRE(picture_request(body, strlen(body)) == 200 && a->hidden);
	body[25] = '3';
	REQUIRE(picture_request(body, strlen(body)) == 200 && !a->hidden && a->need_key);
	feedback(a, &bad, 8000);
	REQUIRE(!a->reported); /* a pre-hide report */
	body[27] = '0';
	REQUIRE(picture_request(body, strlen(body)) == 200 && !a->hidden);
	body[0] = 'x';
	REQUIRE(picture_request(body, strlen(body)) == 403);
	strcpy(body, "abcdefghijklmnopqrstuvwx 4294967296 0");
	REQUIRE(picture_request(body, strlen(body)) == 400 && !a->hidden);
	strcpy(body, "abcdefghijklmnopqrstuvwx 4 0");
	REQUIRE(picture_request(body, strlen(body)) == 200);
	b->hidden = true;
	enc_stat before, after;
	enc_stats(&before);
	uint32_t audio = b->sound.packets;
	zcw_picture(&capture, 16, 16, CAP_NV12, CAP_SIGNED, base + 97700);
	zcw_sound(&capture, (int16_t[2 * ENC_SOUND]){0}, ENC_SOUND);
	pump();
	enc_stats(&after);
	REQUIRE(!enc_is_open() && before.pictures == after.pictures && b->sound.packets > audio);
	drop(a, "done");
	REQUIRE(picture_request(body, strlen(body)) == 403);
	drop(b, "done");
}

/* 48 KB that no packer makes smaller, a new one each time, or the card */
static void way_picture(uint32_t flags)
{
	static uint32_t x = 1;
	static int64_t at;
	uint32_t *out = (uint32_t *)(void *)zcw_pixels(&capture);

	for (int i = 0; i < 128 * 96; i++) {
		x = x * 1664525u + 1013904223u;
		out[i] = flags & CAP_HIDDEN ? 0 : x;
	}
	zcw_picture(&capture, 128, 96, CAP_XRGB8888, flags, at += 1600);
}

/* `ms` of a game on the link as it is. How often the way has changed. */
static int way_run(viewer *v, int ms)
{
	int changes = 0;

	for (const int64_t end = way.ms + ms; way.ms < end; ) {
		const bool was = on_exact(v);

		way.ms++;
		if (way.back_ms == way.ms) {
			const uint32_t id = way.serial;
			data_in(v, (const uint8_t[]){ (uint8_t)id, (uint8_t)(id >> 8), (uint8_t)(id >> 16), (uint8_t)(id >> 24) }, 4);
		}
		if (way.ms % 33 == 0) way_picture(CAP_SIGNED);
		if (way.ms % 3 == 0) pump();
		changes += was != on_exact(v);
	}
	return changes;
}

static void two_ways(void)
{
	enum { FAST = 8000, SLOW = 500 };     /* 64 and 4 Mbit/s: 16 and 106 ms a picture */
	viewer *v = &g_v[0];
	uint32_t sent;
	int64_t from;
	int changes = 0;

	way.ms = now_ms();
	way.rate = FAST;
	*v = (viewer){ .used = true, .ready = true, .data = true, .channel = (zs_channel *)(void *)&way };
	g_rgb_source = true;
	way_picture(CAP_SIGNED);
	way_reset(&v->way, g_fps);
	video_anew(v);

	/* H.264 at once, and on a good link exact pictures soon after, for good */
	pump();
	REQUIRE(!on_exact(v) && v->video.packets);
	REQUIRE(way_run(v, 300) == 1 && on_exact(v) && way.parts == 2);
	sent = v->video.packets;
	REQUIRE(way_run(v, 60000) == 0 && v->video.packets == sent);

	/* It gets slow: once the mean is, one second of that, and H.264 goes
	 * on. It stays, and what tries the link is small. */
	way.rate = SLOW;
	REQUIRE(way_run(v, 1000) == 0 && v->video.packets == sent);
	REQUIRE(way_run(v, 600) == 1 && !on_exact(v) && v->video.packets > sent);
	way.parts = 0;
	way.most = 0;
	REQUIRE(way_run(v, 90000) == 0 && !on_exact(v));
	REQUIRE(way.parts >= 3 && way.parts <= 8 && way.most <= 2 * WAY_PART);

	/* A private page comes at once in this way too, and what a trial had of
	 * the screen before it is no picture for anybody */
	for (int i = 0; i < 100000 && !pixels_busy(&v->pixels); i++) way_run(v, 1);
	REQUIRE(pixels_busy(&v->pixels) && v->way.part);
	sent = v->video.packets;
	const uint32_t before = v->pixels.waiting;
	way_picture(CAP_HIDDEN);
	pump();
	REQUIRE(src_privacy_changed() && v->video.packets > sent && v->pixels.waiting != before);

	/* Good again: back within the longest wait, and once */
	way.rate = FAST;
	from = way.ms;
	while (!on_exact(v) && way.ms - from < WAY_WAIT_MOST + 5000) way_run(v, 1);
	REQUIRE(on_exact(v) && way_run(v, 60000) == 0);
	sent = v->video.packets;
	way_picture(CAP_HIDDEN);
	pump();
	REQUIRE(pixels_busy(&v->pixels) && v->pixels.started == way.ms && v->video.packets == sent);

	/* Nobody looks: nothing of either way, and the same way again after it */
	v->hidden = true;
	pixels_cancel(&v->pixels);
	way_shown(&v->way);
	const uint32_t serial = way.serial;
	way_run(v, 5000);
	REQUIRE(way.serial == serial && on_exact(v) && v->video.packets == sent);
	v->hidden = false;
	way_shown(&v->way);
	REQUIRE(way_run(v, 1000) == 0 && way.serial > serial);

	/* Three pictures of four is not what the capture makes: H.264 has all */
	way.rate = 48 * 1024 / 34;
	REQUIRE(way_run(v, 3000) == 1 && !on_exact(v));
	way.rate = FAST;
	while (!on_exact(v)) way_run(v, 1);

	/* A link that is bad for three seconds of each ten does not change the
	 * picture each time: the wait grows */
	for (int i = 0; i < 60; i++) {
		way.rate = i % 10 < 3 ? SLOW : FAST;
		for (int j = 0; j < 10; j++) changes += way_run(v, 1000);
	}
	REQUIRE(changes >= 2 && changes <= 16);

	/* An acknowledgment that never comes: H.264 goes on without it */
	way.rate = FAST;
	while (!on_exact(v)) way_run(v, 1);
	way.rate = 1;
	REQUIRE(way_run(v, 1600) == 1 && !on_exact(v));
	REQUIRE(way_run(v, 20000) == 0 && !on_exact(v));

	v->channel = NULL;
	drop(v, "done");
	way.ms = 0;
}

int main(void)
{
	const char *path = "build-native/zystream-pump.cap";
	int16_t pcm[ENC_SOUND * 2];
	int64_t at;
	int failed = 0;

	/* No address, peer or socket. Only ready changes enter the history. */
	g_v[0].used = true;
	drop(&g_v[0], "incomplete");
	if (g_change || g_events[0] || watching()) return 1;
	for (int i = 0; i < 10; i++) {
		g_v[0].used = g_v[0].ready = true;
		viewer_changed(true);
		if (watching() != 1 || g_change != 2 * i + 1) return 1;
		drop(&g_v[0], "synthetic");
		if (watching() || g_change != -(2 * i + 2)) return 1;
	}
	if (strcmp(g_events, "+-+-+-+-+-+-+-+-")) return 1;
	g_change = 0;
	g_events[0] = 0;
	g_v[0].used = g_v[0].ready = true;
	zn_rate_reset(&g_v[0].rate, 30);
	if (!zcw_open(&capture, path) || !src_open(SRC_FILE, path, 30, false)) return 1;
	unlink(path);
	/* Start reading at the capture's present end before the first picture. */
	if (src_sound(pcm, ENC_SOUND, &at) != 0) return 1;
	zcw_picture(&capture, 16, 16, CAP_NV12, CAP_SIGNED, 0);
	for (int turn = 1; turn <= 3; turn++) {
		pump();
		if (pictures != turn || sounds != 2 * turn) {
			printf("FAIL turn %d: %d pictures, %d sound packets\n", turn, pictures, sounds);
			failed = 1;
			break;
		}
	}
	two_rates();
	enc_close();
	src_close();
	munmap(capture.base, CAP_SIZE);
	close(capture.fd);
	if (!zcw_open(&capture, path) || !src_open_rgb(SRC_FILE, path, 30, false, false, true)) return 1;
	unlink(path);
	two_ways();
	enc_close();
	src_close();
	munmap(capture.base, CAP_SIZE);
	close(capture.fd);
	if (!failed) puts("zystream-pump-check: ok");
	return failed;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zypernet/gameshare.h: Diatom's frames to ZyperNet, and ZyperNet's pads back. Runs the writer
 * and the reader against each other on one malloc'd block, and holds the
 * header's layout to the offsets the Python checks map it by. */
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../../src/zypernet/gameshare.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void *fresh(void)
{
	void *b = calloc(1, ZN_SHARE_SIZE);
	zn_share_head *h = b;

	h->magic = ZN_SHARE_MAGIC;
	h->version = ZN_SHARE_VERSION;
	return b;
}

static void write_then_read(void)
{
	void *b = fresh();
	static uint32_t src[256 * 240], got[256 * 240];
	unsigned w = 0, h = 0;
	uint32_t frame = 0;

	for (int i = 0; i < 256 * 240; i++) src[i] = 0x00010203u * (uint32_t)(i & 0x3f) + (uint32_t)i;
	zn_share_write(b, src, 256, 240, 256 * 4, 1);
	CHECK(zn_share_read(b, (uint8_t *)got, sizeof got, &w, &h, &frame));
	CHECK(w == 256 && h == 240 && frame == 1);
	CHECK(memcmp(src, got, sizeof src) == 0);
	free(b);
}

static void n64_video(void)
{
	zn_share_head *hd = fresh();
	static uint32_t src[480][648], out[480][640];
	unsigned w, h;
	uint32_t frame;
	for (unsigned y = 0; y < 480; y++)
		for (unsigned x = 0; x < 640; x++) src[y][x] = (y << 16) | x;
	hd->buttons = ZN_SHARE_N64;
	zn_share_write(hd, src, 640, 480, sizeof src[0], 1);
	CHECK(zn_share_read(hd, (uint8_t *)out, sizeof out, &w, &h, &frame));
	CHECK(w == 640 && h == 480);
	for (unsigned y = 0; y < h; y++) CHECK(!memcmp(src[y], out[y], sizeof out[y]));
	zn_share_write(hd, src, 640, 480, 1, 1);
	CHECK(hd->frame == 1); /* refuse a short pitch */
	zn_share_write(hd, src, 641, 480, sizeof src[0], 1);
	CHECK(hd->frame == 1 && hd->flags == ZN_SHARE_NO_PICTURE);
	hd->stick[0] = 0x7fff8100u;
	zn_share_pad_clear(hd, 0);
	CHECK(!hd->stick[0]);
	free(hd);
}

static void pitch_wider_than_row(void)
{
	void *b = fresh();
	static uint32_t src[8 * 300], got[4 * 2];
	unsigned w, h;
	uint32_t frame;

	for (int y = 0; y < 2; y++)
		for (int x = 0; x < 8; x++) src[y * 8 + x] = (uint32_t)(y * 100 + x);
	zn_share_write(b, src, 4, 2, 8 * 4, 1);
	CHECK(zn_share_read(b, (uint8_t *)got, sizeof got, &w, &h, &frame));
	CHECK(got[0] == 0 && got[3] == 3 && got[4] == 100 && got[7] == 103);
	free(b);
}

static void convert(int fmt, uint16_t v, uint32_t want)
{
	void *b = fresh();
	uint16_t px[2 * 2] = { v, v, v, v };
	uint32_t got[4];
	unsigned w, h;
	uint32_t frame;

	zn_share_write(b, px, 2, 2, 2 * 2, fmt);
	CHECK(zn_share_read(b, (uint8_t *)got, sizeof got, &w, &h, &frame));
	CHECK(got[0] == want && got[3] == want);
	if (got[0] != want) printf("  fmt %d 0x%04x -> 0x%08x, want 0x%08x\n", fmt, v, got[0], want);
	free(b);
}

static void rgb565_converts(void)
{
	convert(2, 0xF800, 0x00FF0000u);
	convert(2, 0x07E0, 0x0000FF00u);
	convert(2, 0x001F, 0x000000FFu);
	convert(2, 0xFFFF, 0x00FFFFFFu);
	convert(0, 0x7C00, 0x00FF0000u);
	convert(0, 0x03E0, 0x0000FF00u);
	convert(0, 0x001F, 0x000000FFu);
	convert(0, 0x7FFF, 0x00FFFFFFu);
}

static void torn_slot_skipped(void)
{
	void *b = fresh();
	zn_share_head *hd = b;
	static uint32_t px[16 * 16], got[16 * 16];
	unsigned w, h;
	uint32_t frame;

	zn_share_write(b, px, 16, 16, 16 * 4, 1);
	CHECK(zn_share_read(b, (uint8_t *)got, sizeof got, &w, &h, &frame));
	hd->slot[hd->latest].seq |= 1u;
	CHECK(!zn_share_read(b, (uint8_t *)got, sizeof got, &w, &h, &frame));
	hd->slot[hd->latest].seq++;
	CHECK(zn_share_read(b, (uint8_t *)got, sizeof got, &w, &h, &frame));
	free(b);
}

static void not_ready_or_small_buffer(void)
{
	void *b = calloc(1, ZN_SHARE_SIZE);
	static uint32_t px[16 * 16], got[16 * 16];
	unsigned w, h;
	uint32_t frame;

	/* no magic yet: Diatom writes it last */
	CHECK(!zn_share_read(b, (uint8_t *)got, sizeof got, &w, &h, &frame));
	((zn_share_head *)b)->magic = ZN_SHARE_MAGIC;
	((zn_share_head *)b)->version = ZN_SHARE_VERSION;
	/* no frame yet */
	CHECK(!zn_share_read(b, (uint8_t *)got, sizeof got, &w, &h, &frame));
	zn_share_write(b, px, 16, 16, 16 * 4, 1);
	CHECK(!zn_share_read(b, (uint8_t *)got, 16 * 16 * 4 - 1, &w, &h, &frame));
	CHECK(zn_share_read(b, (uint8_t *)got, 16 * 16 * 4, &w, &h, &frame));
	free(b);
}

static void three_slots_rotate(void)
{
	void *b = fresh();
	zn_share_head *hd = b;
	static uint32_t px[16 * 16];
	const uint32_t want[4] = { 0, 1, 2, 0 };

	hd->latest = 2;	/* so the first write lands in slot 0 */
	for (int i = 0; i < 4; i++) {
		zn_share_write(b, px, 16, 16, 16 * 4, 1);
		CHECK(hd->latest == want[i]);
	}
	CHECK(hd->frame == 4);
	CHECK(hd->slot[0].frame == 4 && hd->slot[1].frame == 2);
	free(b);
}

static void too_big_refused(void)
{
	void *b = fresh();
	zn_share_head *hd = b;
	static uint32_t px[ZN_SHARE_MAX_W * ZN_SHARE_MAX_H];

	zn_share_write(b, px, ZN_SHARE_MAX_W + 1, 240, (ZN_SHARE_MAX_W + 1) * 4, 1);
	CHECK(hd->frame == 0);
	zn_share_write(b, px, 256, ZN_SHARE_MAX_H + 1, 256 * 4, 1);
	CHECK(hd->frame == 0);
	zn_share_write(b, px, 0, 240, 0, 1);
	zn_share_write(b, px, 256, 0, 256 * 4, 1);
	CHECK(hd->frame == 0);
	zn_share_write(b, px, ZN_SHARE_MAX_W, ZN_SHARE_MAX_H, ZN_SHARE_MAX_W * 4, 1);
	CHECK(hd->frame == 1);
	free(b);
}

/* diatom/test/guest.py, tools/zypernet/stream-check.py and tools/play-check.py map the
 * file and read it by these offsets */
static void layout(void)
{
	CHECK(sizeof(zn_share_head) <= ZN_SHARE_HEAD);
	CHECK(ZN_SHARE_SLOT_BYTES == 640u * 480u * 4u);
	CHECK(ZN_SHARE_GUESTS == 3 && ZN_SHARE_PLAYERS_MAX == 4);
	CHECK(offsetof(zn_share_head, id) == 8 && sizeof ((zn_share_head *)0)->id == ZN_SHARE_ID);
	CHECK(offsetof(zn_share_head, latest) == 24 && offsetof(zn_share_head, frame) == 28);
	CHECK(offsetof(zn_share_head, players) == 32);
	CHECK(offsetof(zn_share_head, buttons) == 36);
	CHECK(offsetof(zn_share_head, beat) == 40);
	CHECK(offsetof(zn_share_head, guests) == 44);
	CHECK(offsetof(zn_share_head, slot) == 48);
	CHECK(offsetof(zn_share_head, sound_rate) == 96 && offsetof(zn_share_head, sound_at) == 100);
	CHECK(offsetof(zn_share_head, demand) == 104 && offsetof(zn_share_head, input) == 108);
	CHECK(offsetof(zn_share_head, stick) == 120 && offsetof(zn_share_head, flags) == 132);
	CHECK(offsetof(zn_share_head, video_interval_us) == 136);
}

static void pad_edges(void)
{
	zn_share_head *hd = fresh();

	zn_share_pad_put(hd, 0, 0, 1);       /* press and release in one read */
	CHECK((hd->input[0] & 0xffffu) == 0 && zn_share_pad_take(hd, 0) == 1 && !zn_share_pad_take(hd, 0));
	zn_share_pad_put(hd, 0, 8, 8);
	zn_share_pad_put(hd, 0, 1, 1);
	CHECK(zn_share_pad_take(hd, 0) == 9 && zn_share_pad_take(hd, 0) == 1);
	zn_share_pad_put(hd, 0, 1, 1);       /* held repeat followed by release */
	zn_share_pad_put(hd, 0, 0, 0);
	CHECK(!zn_share_pad_take(hd, 0));
	zn_share_pad_put(hd, 0, 1, 1);
	zn_share_pad_put(hd, 1, 8, 8);
	zn_share_pad_clear(hd, 0);
	CHECK(!hd->input[0] && !zn_share_pad_take(hd, 0) && zn_share_pad_take(hd, 1) == 8);
	free(hd);
}

/* The rule for what SETGUEST asks, which Diatom applies and ZyperNet and the
 * feed apply again to what they read */
static void buttons_and_players(void)
{
	CHECK(zn_share_buttons(ZN_SHARE_N64) == 0xfdfbu);
	CHECK(offsetof(zn_share_head, stick) == 120 && offsetof(zn_share_head, flags) == 132);
	CHECK(ZN_SHARE_PAD_MASK == 0x01FDu && ZN_SHARE_PAD_CEILING == 0x0FFFu);
	CHECK((ZN_SHARE_PAD_MASK & ~ZN_SHARE_PAD_CEILING) == 0);
	CHECK(zn_share_buttons(0) == ZN_SHARE_PAD_MASK);
	CHECK(zn_share_buttons(0x0FFFu) == 0x0FFFu);
	CHECK(zn_share_buttons(0xFFFFu) == 0x0FFFu);            /* never L2 R2 L3 R3 */
	CHECK(zn_share_buttons(0x0F03u) == 0x0F03u);
	CHECK(zn_share_buttons(0xF000u) == ZN_SHARE_PAD_MASK);       /* nothing left: the NES's */
	CHECK(zn_share_players(0) == 2 && zn_share_players(1) == 2 && zn_share_players(-3) == 2);
	CHECK(zn_share_players(2) == 2 && zn_share_players(3) == 3 && zn_share_players(4) == 4);
	CHECK(zn_share_players(5) == 2 && zn_share_players(1000) == 2);
}

/* A reader that is slow costs the writer nothing: the game writes its frames
 * and never looks at who reads them. Here the game writes 3000 frames, each
 * filled with its own number, one after another with no pause, while a
 * reader takes 2 ms over each one it reads (an encoder with a heavy frame).
 * The writer writes every one; the reader skips to the newest each time,
 * never goes back, and never gets a frame that is part one and part
 * another. */
#define SLOW_FRAMES 3000u
#define SLOW_W 256u
#define SLOW_H 224u

static struct {
	void *base;
	unsigned read, torn, back;
	int done;
} g_slow;

static void *slow_reader(void *arg)
{
	static uint32_t got[SLOW_W * SLOW_H];
	uint32_t last = 0;

	(void)arg;
	for (;;) {
		int done = __atomic_load_n(&g_slow.done, __ATOMIC_ACQUIRE);
		unsigned w, h;
		uint32_t frame;

		if (zn_share_read(g_slow.base, (uint8_t *)got, sizeof got, &w, &h, &frame)) {
			if (frame < last) g_slow.back++;
			if (frame != last) g_slow.read++;
			last = frame;
			for (unsigned i = 0; i < SLOW_W * SLOW_H; i++)
				if (got[i] != frame) { g_slow.torn++; break; }
		}
		if (done) break;
		usleep(2000);
	}
	return NULL;
}

static void slow_reader_costs_nothing(void)
{
	static uint32_t px[SLOW_W * SLOW_H];
	zn_share_head *hd;
	pthread_t t;

	g_slow.base = fresh();
	hd = g_slow.base;
	g_slow.read = g_slow.torn = g_slow.back = 0;
	g_slow.done = 0;
	CHECK(pthread_create(&t, NULL, slow_reader, NULL) == 0);
	for (uint32_t f = 1; f <= SLOW_FRAMES; f++) {
		for (unsigned i = 0; i < SLOW_W * SLOW_H; i++) px[i] = f;
		zn_share_write(g_slow.base, px, SLOW_W, SLOW_H, SLOW_W * 4, 1);
	}
	__atomic_store_n(&g_slow.done, 1, __ATOMIC_RELEASE);
	pthread_join(t, NULL);
	/* Every frame written, whatever the reader did */
	CHECK(hd->frame == SLOW_FRAMES);
	/* The reader took some, skipped most, and each one whole and newer */
	CHECK(g_slow.read >= 1 && g_slow.read < SLOW_FRAMES);
	CHECK(g_slow.torn == 0 && g_slow.back == 0);
	free(g_slow.base);
}

/* The sound's ring: what Diatom writes is what ZyperNet reads, as mono, in
 * order, across the ring's end; a reader that is late skips to now and says
 * so; and the writer never waits for one */
static void sound_ring(void)
{
	void *b = fresh();
	zn_share_head *hd = b;
	static int16_t in[2 * 40000], out[40000];
	uint32_t at = 0, rate = 0;
	bool lost = true;
	size_t n;

	hd->version = ZN_SHARE_VERSION;
	hd->magic = ZN_SHARE_MAGIC;
	CHECK(ZN_SHARE_SIZE == ZN_SHARE_SOUND_AT + ZN_SHARE_SOUND * 2u && (ZN_SHARE_SOUND & (ZN_SHARE_SOUND - 1u)) == 0);
	/* nothing written: nothing to read, no rate */
	CHECK(zn_share_sound_read(b, &at, out, 40000, &rate, &lost) == 0 && !lost);
	/* stereo in, its two sides' mean out */
	for (int i = 0; i < 1000; i++) { in[2 * i] = (int16_t)(i * 2); in[2 * i + 1] = (int16_t)(i * 4); }
	zn_share_sound_write(b, in, 1000, 48000);
	n = zn_share_sound_read(b, &at, out, 40000, &rate, &lost);
	CHECK(n == 1000 && rate == 48000 && !lost && at == 1000);
	CHECK(out[0] == 0 && out[1] == 3 && out[999] == 999 * 3);
	CHECK(zn_share_sound_read(b, &at, out, 40000, &rate, &lost) == 0);
	/* a small buffer takes its part, and the rest the next time */
	zn_share_sound_write(b, in, 300, 48000);
	CHECK(zn_share_sound_read(b, &at, out, 100, &rate, &lost) == 100 && out[99] == 99 * 3 && at == 1100);
	CHECK(zn_share_sound_read(b, &at, out, 40000, &rate, &lost) == 200 && out[0] == 100 * 3 && at == 1300);
	/* across the ring's end, many times round, in order */
	for (int round = 0; round < 40; round++) {
		for (int i = 0; i < 997; i++) in[2 * i] = in[2 * i + 1] = (int16_t)((round * 997 + i) & 0x7fff);
		zn_share_sound_write(b, in, 997, 48000);
		n = zn_share_sound_read(b, &at, out, 40000, &rate, &lost);
		CHECK(n == 997 && !lost && out[0] == (int16_t)((round * 997) & 0x7fff) && out[996] == (int16_t)((round * 997 + 996) & 0x7fff));
	}
	/* a reader that stood still while the ring went round: it skips to a
	 * little before now, says it lost its place, and goes on from there */
	for (int i = 0; i < 30000; i++) in[2 * i] = in[2 * i + 1] = (int16_t)(i & 0x7fff);
	zn_share_sound_write(b, in, 30000, 48000);
	n = zn_share_sound_read(b, &at, out, 40000, &rate, &lost);
	CHECK(lost && n == ZN_SHARE_SOUND / 32u && at == hd->sound_at && out[n - 1] == (int16_t)(29999 & 0x7fff));
	CHECK(zn_share_sound_read(b, &at, out, 40000, &rate, &lost) == 0 && !lost);
	/* the count goes round at 2^32 and nothing is lost by it */
	hd->sound_at = 0xffffff00u;
	at = 0xffffff00u;
	for (int i = 0; i < 1000; i++) in[2 * i] = in[2 * i + 1] = (int16_t)i;
	zn_share_sound_write(b, in, 1000, 44100);
	n = zn_share_sound_read(b, &at, out, 40000, &rate, &lost);
	CHECK(n == 1000 && !lost && rate == 44100 && out[0] == 0 && out[999] == 999 && at == 0xffffff00u + 1000u);
	/* no rate, no frames, no data: nothing written */
	zn_share_sound_write(b, in, 10, 0);
	zn_share_sound_write(b, in, 0, 48000);
	zn_share_sound_write(b, NULL, 10, 48000);
	CHECK(zn_share_sound_read(b, &at, out, 40000, &rate, &lost) == 0);
	/* a file that is not a game's any more gives nothing */
	zn_share_sound_write(b, in, 10, 48000);
	hd->magic = 0;
	CHECK(zn_share_sound_read(b, &at, out, 40000, &rate, &lost) == 0);
	free(b);
}

int main(void)
{
	write_then_read();
	pitch_wider_than_row();
	n64_video();
	rgb565_converts();
	torn_slot_skipped();
	not_ready_or_small_buffer();
	three_slots_rotate();
	too_big_refused();
	layout();
	pad_edges();
	buttons_and_players();
	slow_reader_costs_nothing();
	sound_ring();
	if (fails) return 1;
	printf("share: ok\n");
	return 0;
}

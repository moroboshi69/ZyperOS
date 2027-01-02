/* SPDX-License-Identifier: GPL-3.0-only */
/* A scripted peer and a small deterministic core. No sockets or game files. */
#include "zypernet.h"
#include "compare.h"
#include "framepace.h"
#include "capture.h"
#include "cableid.h"
#include "zypernet/launcher/browser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
enum { RATE = 60098800, TICKS = 2 * ZN_INTERVAL + 7 };
static const uint8_t rom[] = { 1, 2, 3, 4 };
static uint8_t rx[2048], tx[2048], sha[32];
static size_t size, read_at, sent;
static bool early, mixed, accept_rom, fail_save, fail_load;
static unsigned approvals, replays, depth;
static zn_config cfg;
static zn_session *session;

static bool transmit(const void *p, size_t n)
{
	TEST(n <= sizeof tx - sent);
	memcpy(tx + sent, p, n);
	sent += n;
	return true;
}

static bool receive_bytes(void *p, size_t n)
{
	if (n > size - read_at) return false;
	memcpy(p, rx + read_at, n);
	read_at += n;
	return true;
}

static bool readable(size_t n)
{
	/* Alternate bursts of early and late inputs across both checksum frames. */
	return (early || (mixed && (sent % 13 < 5))) && n <= size - read_at;
}

static bool approve(bool sending, size_t n, const uint8_t hash[32])
{
	TEST(sending == cfg.host && n == sizeof rom && !memcmp(hash, sha, 32));
	approvals++;
	return accept_rom;
}

typedef struct { uint32_t tick, value; } machine;
static machine live;

static void advance(machine *m, uint16_t a, uint16_t b)
{
	m->tick++;
	m->value = m->value * 65599u + ((uint32_t)a << 16) + b;
}

static bool run(const zn_pad pads[2], bool replay)
{
	if (replay) replays++;
	advance(&live, pads[0].buttons, pads[1].buttons);
	return true;
}

static bool save(void *p, size_t n)
{
	TEST(n == sizeof live);
	memcpy(p, &live, n);
	return !fail_save;
}

static bool load(const void *p, size_t n)
{
	unsigned before = live.tick;
	TEST(n == sizeof live);
	memcpy(&live, p, n);
	TEST(before > live.tick && before - live.tick <= ZN_WINDOW);
	if (before - live.tick > depth) depth = before - live.tick;
	return !fail_load;
}

static bool digest(uint8_t out[32]) { cableid_sha256(&live, sizeof live, out); return true; }
static const zn_link link_ops = { transmit, receive_bytes, readable, approve };
static const zn_core core = { run, digest, sizeof live, save, load };

static void fresh(bool host, enum zn_mode mode)
{
	zn_close(session);
	session = NULL;
	live = (machine){0};
	read_at = sent = approvals = replays = depth = 0;
	mixed = early = fail_save = fail_load = false;
	accept_rom = true;
	cfg = (zn_config){ .host = host, .system = host ? ZN_NES : ZN_SNES, .mode = mode };
	memset(rx, 0, sizeof rx);
	uint8_t hello[] = { 'Z', 'N', 1, host, cfg.system, mode, 2, 2 };
	memcpy(rx, hello, sizeof hello);
	size = 72;
	if (host) {
		rx[size++] = 1; /* HAVE */
		rx[size++] = 6; /* VERIFIED */
	} else {
		size += 4;
		rx[size - 1] = sizeof rom;
	}
	memcpy(rx + size, sha, 32);
	size += 32;
}

static void open_game(bool missing, enum zn_result expected)
{
	zn_rom local = missing ? (zn_rom){0} : (zn_rom){rom, sizeof rom}, game;
	TEST(zn_open(&session, &link_ops, &cfg, local, &game) == expected);
	if (expected == ZN_OK) {
		TEST(session && game.size == sizeof rom && !memcmp(game.data, rom, sizeof rom));
	} else TEST(!session && !game.data && !game.size);
}

static void number(uint8_t *p, uint32_t x)
{
	p[0] = x >> 24; p[1] = x >> 16; p[2] = x >> 8; p[3] = x;
}

static void checkpoint(uint8_t kind, uint32_t v, machine ref)
{
	rx[size] = kind;
	number(rx + size + 1, v);
	cableid_sha256(&ref, sizeof ref, rx + size + 5);
	size += 37;
}

static uint16_t pad(unsigned port, unsigned tick)
{
	return port ? (tick % 2 ? 0x80 : 0x40) : (tick % 3 ? 0x100 : 4);
}

static void input(unsigned port, unsigned tick, unsigned delay)
{
	uint16_t mask = pad(port, tick);
	rx[size] = 'I';
	rx[size + 1] = port;
	number(rx + size + 2, tick + delay);
	rx[size + 6] = mask >> 8;
	rx[size + 7] = mask;
	size += 8;
}

/* Compute peer digests independently from the ideal, fully known input history.
 * The last seven frames exercise the final drain outside a periodic check. */
static void timeline(bool host, enum zn_mode mode, unsigned delivery)
{
	unsigned mine = !host, delay = mode == ZN_DELAY ? 2 : 0;
	machine ref = {0}, saved = {0};
	fresh(host, mode);
	early = delivery == 1;
	mixed = delivery == 2;
	open_game(false, ZN_OK);
	TEST(!approvals);
	checkpoint('R', RATE, ref);
	TEST(zn_ready(session, &core, RATE) == ZN_OK);
	for (unsigned i = 0; i < TICKS; i++) {
		size_t start = sent;
		input(1 - mine, i, delay);
		uint16_t a = i < delay ? 0 : pad(0, i - delay);
		uint16_t b = i < delay ? 0 : pad(1, i - delay);
		advance(&ref, a, b);
		if ((i + 1) % ZN_INTERVAL == 0) saved = ref;
		bool check = (i + delay) >= 62 && (i + delay) % ZN_INTERVAL == 2;
		if (check) {
			cableid_sha256(&saved, sizeof saved, rx + size);
			size += 32;
		}
		TEST(zn_step(session, pad(mine, i)) == ZN_OK);
		TEST(sent == start + 8 + (check ? 32 : 0));
		TEST(tx[start] == 'I' && tx[start + 1] == mine && tx[start + 5] == i + delay);
		TEST((tx[start + 6] * 256 + tx[start + 7]) == pad(mine, i));
		if (check) TEST(!memcmp(tx + start + 8, rx + size - 32, 32));
		if (delay || early) TEST(!memcmp(&live, &ref, sizeof live));
	}
	checkpoint('F', TICKS, ref);
	TEST(zn_finish(session) == ZN_OK && read_at == size && !memcmp(&live, &ref, sizeof live));
	TEST(zn_finish(session) == ZN_INVALID && zn_step(session, 0) == ZN_INVALID);
	if (delay || early) TEST(!replays && !zn_corrections(session));
	else TEST(depth == 2 && replays > 0 && zn_corrections(session) > 0);
}

static void profiles(void)
{
	const zn_seats *nes = zn_seats_of("fceumm"), *snes = zn_seats_of("snes9x2010");
	TEST(nes && nes->buttons == zn_buttons(ZN_NES) && nes->players == ZN_PORTS);
	TEST(snes && snes->buttons == zn_buttons(ZN_SNES) && snes->players == ZN_PORTS);
	TEST(zn_buttons(ZN_GBA) == 0x0dfd && ZN_ROM_MAX == 32 * 1024 * 1024);
	fresh(true, ZN_ROLLBACK);
	cfg.system = ZN_GBA;
	open_game(false, ZN_INCOMPATIBLE);
	TEST(!sent);
	fresh(true, ZN_DELAY);
	cfg.system = ZN_GBA;
	rx[4] = ZN_GBA;
	open_game(false, ZN_OK);
	for (int i = ZN_GB; i <= ZN_GBC; i++) {
		TEST(zn_buttons(i) == 0x01fd);
		fresh(true, ZN_ROLLBACK);
		cfg.system = i;
		open_game(false, ZN_INCOMPATIBLE);
		fresh(true, ZN_DELAY);
		cfg.system = i;
		rx[4] = i;
		open_game(false, ZN_OK);
	}
	TEST(!zn_buttons(0));
}

/* Every N64 axis is sent in network order and belongs to exactly the
 * same tick as its buttons. Include a digest boundary. */
static bool sticks(const zn_pad pad[2], bool replay)
{
	TEST(!replay);
	if (live.tick >= ZN_WINDOW) {
		int n = live.tick - ZN_WINDOW;
		TEST(pad[0].buttons == 1 && pad[0].x == -32767 && pad[0].y == 32767);
		TEST(pad[0].rx == -n && pad[0].ry == n);
		TEST(pad[1].buttons == 0x80 && pad[1].x == -1 && pad[1].y == n &&
		     pad[1].rx == -32767 && pad[1].ry == 32767);
	} else for (int i = 0; i < 2; i++)
		TEST(!pad[i].buttons && !pad[i].x && !pad[i].y && !pad[i].rx && !pad[i].ry);
	live.tick++;
	return true;
}

/* The sum of two consoles' memories, whole and a part a frame: any bit of it
 * shows, wherever it is and however long the memory */
static void compare(void)
{
	static const size_t sizes[] = { 1, 31, 32, 33, 128, 256, 2047, 2048, 8192 };
	static uint8_t ram[8192];
	for (size_t i = 0; i < sizeof ram; i++) ram[i] = (uint8_t)(i * 7 + (i >> 8));
	for (size_t k = 0; k < sizeof sizes / sizeof *sizes; k++) {
		const size_t n = sizes[k];
		zn_sum whole = {0}, parts = {0};
		zn_sum_add(&whole, ram, n);
		for (unsigned p = 0; p < ZN_INTERVAL; p++) zn_sum_part(&parts, ram, n, p, ZN_INTERVAL);
		TEST(!memcmp(&whole, &parts, sizeof whole)); /* every byte, once, in order */
		for (size_t i = 0; i < n; i++) {
			zn_sum other = {0};
			ram[i] ^= 1u << (i % 8);
			zn_sum_add(&other, ram, n);
			ram[i] ^= 1u << (i % 8);
			TEST(memcmp(&whole, &other, sizeof whole));
		}
		/* A difference that is gone again by the next look is still one */
		zn_sum gone = {0};
		ram[n - 1] ^= 0x80;
		zn_sum_add(&gone, ram, n);
		ram[n - 1] ^= 0x80;
		zn_sum_add(&gone, ram, n);
		zn_sum_add(&whole, ram, n);
		TEST(memcmp(&whole, &gone, sizeof whole));
	}
}

static void n64(void)
{
	TEST(zn_rom_limit(ZN_N64) == 64u * 1024u * 1024u && zn_rom_limit(ZN_SNES) == ZN_ROM_MAX);
	fresh(true, ZN_ROLLBACK);
	cfg.system = ZN_N64;
	open_game(false, ZN_INCOMPATIBLE);
	zn_core op = core;
	op.run = sticks;
	for (int bad = 0; bad < 3; ++bad) {
		fresh(true, ZN_DELAY);
		cfg.system = rx[4] = ZN_N64;
		open_game(false, ZN_OK);
		checkpoint('R', RATE, live);
		TEST(zn_ready(session, &op, RATE) == ZN_OK);
		for (int i = 0; i < 66; i++) {
			size_t at = sent;
			input(1, i, ZN_WINDOW);
			rx[size-1] = 0x80;
			uint8_t axes[] = { 0xff, 0xff, 0, i, 0x80, 1, 0x7f, 0xff };
			if (!i && bad == 1) axes[5] = 0;
			if (!i && bad == 2) rx[size-1] |= 4;
			memcpy(rx + size, axes, 8);
			size += 8;
			if (i == ZN_INTERVAL) {
				cableid_sha256(&live, sizeof live, rx + size);
				size += 32;
			}
			enum zn_result result = zn_step_pad(session, (zn_pad){1, INT16_MIN, 32767, -i, i});
			if (bad && i == ZN_WINDOW) { TEST(result == ZN_BAD_INPUT); break; }
			TEST(result == ZN_OK && sent - at == (i == ZN_INTERVAL ? 48 : 16));
			TEST(tx[at+8] == 0x80 && tx[at+9] == 1 && tx[at+10] == 0x7f && tx[at+11] == 0xff);
		}
		if (!bad) {
			checkpoint('F', live.tick, live);
			TEST(zn_finish(session) == ZN_OK);
		}
	}
	fresh(true, ZN_DELAY);
	open_game(false, ZN_OK);
	checkpoint('R', RATE, live);
	TEST(zn_ready(session, &core, RATE) == ZN_OK);
	TEST(zn_step_pad(session, (zn_pad){.x = 1}) == ZN_BAD_INPUT);
}

static void start(void);

/* What arrives in bursts and in parts, up to the last byte of `here`. */
static size_t here;
static bool arrived(size_t n) { return n <= here - read_at; }

/* A frame in its three calls: what is here is taken in any pieces, and the
 * frame runs with exactly the samples of its own tick. */
static void parts(bool host)
{
	const zn_link live_link = { transmit, receive_bytes, arrived, approve };
	unsigned mine = !host, waits = 0;
	machine ref = {0}, saved = {0};
	zn_rom game;
	fresh(host, ZN_DELAY);
	TEST(zn_open(&session, &live_link, &cfg, (zn_rom){rom, sizeof rom}, &game) == ZN_OK);
	TEST(zn_offer(session, (zn_pad){0}) == ZN_INVALID && zn_say(session, true) == ZN_INVALID);
	checkpoint('R', RATE, ref);
	TEST(zn_ready(session, &core, RATE) == ZN_OK);
	here = read_at;
	TEST(zn_frame(session) == ZN_INVALID);
	for (unsigned i = 0; i < TICKS; i++) {
		size_t start = sent;
		uint16_t a = i < 2 ? 0 : pad(0, i - 2), b = i < 2 ? 0 : pad(1, i - 2);
		advance(&ref, a, b);
		if ((i + 1) % ZN_INTERVAL == 0) saved = ref;
		TEST(zn_offer(session, (zn_pad){ .buttons = pad(mine, i) }) == ZN_OK);
		TEST(zn_offer(session, (zn_pad){0}) == ZN_INVALID && zn_step(session, 0) == ZN_INVALID);
		bool sum = i + 2 >= 62 && (i + 2) % ZN_INTERVAL == 2;
		TEST(sent == start + (sum ? 40 : 8));
		if (i >= 2) {
			/* Nothing, then a pause there and its end, then the input in
			 * two parts. The input of tick i was sent at tick i - 2. */
			TEST(zn_turn(session) == ZN_WAITING && zn_frame(session) == ZN_INVALID);
			rx[size++] = 'P'; here = size;
			TEST(zn_turn(session) == ZN_AWAY && zn_frame(session) == ZN_INVALID);
			if (i % 2) { rx[size++] = 'P'; rx[size++] = 'G'; here = size; }
			TEST(zn_turn(session) == (i % 2 ? ZN_WAITING : ZN_AWAY));
			if (!(i % 2)) rx[size++] = 'G';
			input(1 - mine, i - 2, 2);
			if (i >= 62 && i % ZN_INTERVAL == 2) {
				cableid_sha256(&saved, sizeof saved, rx + size);
				size += 32;
			}
			here = size - 1;
			TEST(zn_turn(session) == ZN_WAITING);
			here = size;
			waits++;
		}
		TEST(zn_turn(session) == ZN_OK && zn_turn(session) == ZN_OK);
		TEST(zn_frame(session) == ZN_OK && !memcmp(&live, &ref, sizeof live));
		TEST(zn_frame(session) == ZN_INVALID);
	}
	TEST(waits == TICKS - 2 && read_at == size);
	/* The two inputs that no frame has run yet, then the last check, whose
	 * first byte is taken by a look that comes before zn_finish */
	input(1 - mine, TICKS - 2, 2);
	input(1 - mine, TICKS - 1, 2);
	checkpoint('F', TICKS, ref);
	here = size;
	TEST(zn_turn(session) == ZN_OK && zn_finish(session) == ZN_OK && read_at == size);
	TEST(zn_turn(session) == ZN_INVALID);
}

/* The other end runs as far as this one's input lets it, pauses, and this one
 * is paused too: all of it waits here, and the frames before the pause run. */
static void ahead(void)
{
	const zn_link live_link = { transmit, receive_bytes, arrived, approve };
	for (int more = 0; more < 3; more++) {
		zn_rom game;
		size_t at;
		fresh(true, ZN_DELAY);
		TEST(zn_open(&session, &live_link, &cfg, (zn_rom){rom, sizeof rom}, &game) == ZN_OK);
		checkpoint('R', RATE, live);
		TEST(zn_ready(session, &core, RATE) == ZN_OK);
		here = read_at;
		TEST(zn_offer(session, (zn_pad){0}) == ZN_OK && zn_turn(session) == ZN_OK && zn_frame(session) == ZN_OK);
		TEST(zn_offer(session, (zn_pad){0}) == ZN_OK && zn_turn(session) == ZN_OK && zn_frame(session) == ZN_OK);
		TEST(zn_offer(session, (zn_pad){0}) == ZN_OK && zn_turn(session) == ZN_WAITING);
		at = sent;
		TEST(zn_say(session, true) == ZN_OK && zn_say(session, false) == ZN_OK);
		TEST(sent == at + 2 && tx[at] == 'P' && tx[at + 1] == 'G');
		/* This end stands at frame 2 with its input sent for 4: the other
		 * one stands at 5, with its own sent for 7. */
		for (unsigned i = 0; i < (more ? 7u : 6u); i++) input(1, i, 2);
		if (more == 2) rx[size - 8] = 'X';
		rx[size++] = 'P';
		here = size;
		if (more) {
			TEST(zn_turn(session) == ZN_BAD_INPUT && zn_turn(session) == ZN_INVALID);
			continue;
		}
		TEST(zn_turn(session) == ZN_OK && read_at == size);
		for (unsigned i = 2; i < 8; i++) {
			TEST(zn_turn(session) == ZN_OK && zn_frame(session) == ZN_OK);
			TEST(live.tick == i + 1 && zn_offer(session, (zn_pad){0}) == ZN_OK);
		}
		TEST(zn_turn(session) == ZN_AWAY);
		input(1, 6, 2);
		rx[size - 1] ^= 2;                        /* a button no NES has */
		here = size;
		TEST(zn_turn(session) == ZN_BAD_INPUT && zn_say(session, true) == ZN_INVALID);
	}
	/* A rolled back match has no such frame, and a link that cannot say what
	 * is here none either */
	start();
	TEST(zn_offer(session, (zn_pad){0}) == ZN_INVALID && zn_turn(session) == ZN_INVALID);
}

static void negotiation(void)
{
	for (unsigned i = 0; i < 72; i++) {
		fresh(true, ZN_DELAY);
		rx[i] ^= 1;
		open_game(false, ZN_INCOMPATIBLE);
		TEST(sent == 72 && !approvals);
	}
	fresh(true, ZN_DELAY); rx[72] = 99; open_game(false, ZN_INVALID);
	fresh(true, ZN_DELAY); rx[74] ^= 1; open_game(false, ZN_BAD_ROM);
	fresh(true, ZN_DELAY); rx[72] = 2; accept_rom = false; open_game(false, ZN_DECLINED);
	TEST(approvals == 1 && sent == 109 && tx[108] == 5);
	fresh(true, ZN_DELAY); rx[72] = 2; rx[73] = 5; open_game(false, ZN_DECLINED);
	TEST(approvals == 1 && sent == 109 && tx[108] == 3);
	fresh(false, ZN_DELAY); number(rx + 72, ZN_ROM_MAX + 1); open_game(true, ZN_BAD_ROM);
	TEST(sent == 72 && !approvals);
	for (int bad = 0; bad < 4; bad++) {
		fresh(false, ZN_DELAY);
		rx[size++] = 3; /* OFFER */
		memcpy(rx + size, rom, sizeof rom);
		size += sizeof rom;
		if (bad == 1) rx[size - 1] ^= 1;
		if (bad == 2) size--;
		if (bad == 3) accept_rom = false;
		const enum zn_result expected[] = { ZN_OK, ZN_BAD_ROM, ZN_IO, ZN_DECLINED };
		open_game(true, expected[bad]);
		TEST(approvals == 1 && tx[72] == 2 && tx[73] == (bad == 3 ? 5 : 4));
		TEST(sent == (bad ? 74u : 107u));
	}
}

static void start(void)
{
	fresh(true, ZN_ROLLBACK);
	open_game(false, ZN_OK);
	checkpoint('R', RATE, live);
	TEST(zn_ready(session, &core, RATE) == ZN_OK);
}

static void pacing(void)
{
	zn_pace s = {0}, fast = {0};
	TEST(zn_pace_due(&s, 0));
	/* Continuous 80 ms round trips, then a link that clears. */
	for (int i = 0; i < 32; i++) {
		zn_pace_sent(&s, i, 100 * i);
		zn_pace_ack(&s, i, 100 * i + 80);
	}
	zn_pace_sent(&s, UINT32_MAX, 3200);
	TEST(!zn_pace_due(&s, 3217) && zn_pace_due(&s, 3240));
	zn_pace_sent(&s, 0, 3240);
	zn_pace_ack(&s, 0, 3244);
	TEST(!s.count && zn_pace_due(&fast, 3244));
	/* Stale, unknown and duplicate replies must not change pacing. */
	unsigned previous = s.rtt_ms;
	zn_pace_ack(&s, UINT32_MAX, 3500);
	zn_pace_ack(&s, 0, 3550);
	TEST(s.rtt_ms == previous);
	zn_pace_sent(&s, 1, 3600);
	zn_pace_ack(&s, 1, 3604);
	TEST(zn_pace_due(&s, 3616));
	zn_pace_reset(&s);
	TEST(zn_pace_due(&s, 3600) && !s.count && !s.rtt_ms);
}

static void capture(void)
{
	zn_capture ring = {0};
	TEST(zn_capture_take(&ring) == -1);
	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) {
		TEST(zn_capture_free(&ring) == i);
		zn_capture_submit(&ring, i, 12);
		TEST(zn_capture_pending(&ring, i));
	}
	TEST(zn_capture_free(&ring) == -1);
	zn_capture_ready(&ring, 2);
	zn_capture_ready(&ring, 1);
	TEST(zn_capture_take(&ring) == 2 && zn_capture_time(&ring, 2) == 12);
	TEST(zn_capture_pending(&ring, 0) && zn_capture_free(&ring) == 1);
	ring.slot[1].borrowed = true;
	TEST(zn_capture_free(&ring) == 2);
	ring.slot[1].borrowed = false;
	zn_capture_ready(&ring, 0);
	TEST(zn_capture_take(&ring) == -1); /* old picture arrived late */
	zn_capture_submit(&ring, 0, 14);
	zn_capture_clear(&ring);
	TEST(!zn_capture_pending(&ring, 0) && zn_capture_free(&ring) == 0);
}

int main(void)
{
	capture();
	pacing();
	cableid_sha256(rom, sizeof rom, sha);
	profiles();
	compare();
	n64();
	negotiation();
	fresh(true, ZN_DELAY); open_game(false, ZN_OK); TEST(zn_step(session, 0) == ZN_INVALID);
	timeline(true, ZN_DELAY, false);
	timeline(false, ZN_DELAY, false);
	parts(true);
	parts(false);
	ahead();
	timeline(true, ZN_ROLLBACK, false);
	timeline(false, ZN_ROLLBACK, false);
	timeline(false, ZN_ROLLBACK, true);
	timeline(false, ZN_ROLLBACK, 2);
	fresh(true, ZN_DELAY); open_game(false, ZN_OK); checkpoint('R', RATE, live);
	TEST(zn_ready(session, &core, RATE + 1) == ZN_INCOMPATIBLE);
	start(); TEST(zn_step(session, 2) == ZN_BAD_INPUT); /* NES has no Y */
	for (int i = 0; i < 8; i++) {
		start(); early = true; input(1, 0, 0);
		rx[read_at + i] ^= i >= 6 ? 2 : 1; /* bad tag, port, tick or NES mask */
		TEST(zn_step(session, 0) == ZN_BAD_INPUT && !live.tick);
		TEST(zn_step(session, 0) == ZN_INVALID);
	}
	start();
	TEST(zn_step(session, 0) == ZN_OK && zn_step(session, 0) == ZN_OK);
	TEST(zn_step(session, 0) == ZN_IO);
	start(); fail_save = true; TEST(zn_step(session, 0) == ZN_CORE_ERROR);
	start(); fail_load = true; input(1, 0, 0);
	TEST(zn_step(session, 0) == ZN_OK && zn_finish(session) == ZN_CORE_ERROR);
	start(); early = true;
	for (unsigned tick = 0; tick <= ZN_INTERVAL + ZN_WINDOW; tick++) {
		input(1, tick, 0);
		bool last = tick == ZN_INTERVAL + ZN_WINDOW;
		if (last) size += 32; /* wrong state */
		TEST(zn_step(session, 0) == (last ? ZN_DESYNC : ZN_OK));
	}
	TEST(zn_finish(session) == ZN_INVALID);
	zn_close(session);
	puts("ZyperNet negotiation, transfers, delay, rollback and failure cases passed");
	return 0;
}

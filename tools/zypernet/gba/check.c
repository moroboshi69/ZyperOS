/* SPDX-License-Identifier: GPL-3.0-only */
/* Run once per seat and way, and compare the checkpoint logs: they hold the
 * memory of both boards. Each console must observe both serial replies,
 * including its peer's keys.
 *
 * check ROM SEAT FRAMES WAY [KEYS]
 * WAY  match   two handhelds: the other board has no picture
 *      noise   the same, and busy threads take the CPUs at random
 *      onecpu  the same, and both boards share one CPU
 *      both    a browser or a USB player: both pictures, and seats change
 * KEYS a real game: lines "FROM TO PLAYERS BUTTON", frames and 1, 2 or 3 for
 *      both players, and random buttons for both after its line "FROM random" */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "libretro.h"

extern const void *retro_zypernet_screen(unsigned port, unsigned *w, unsigned *h, size_t *pitch);
extern void retro_zypernet_listen(unsigned port);
extern void retro_zypernet_audio(void (*cb)(const int16_t *, size_t));

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "link tick %u line %d: %s\n", tick, __LINE__, #x); exit(1); } } while (0)

enum { HOLD = 12 };
static unsigned tick, pictures, polls, samples, guest_samples, seat, bytes;
static bool gb, color, heavy, match, different;
static uint16_t pixel;
static const uint16_t masks[] = { 256, 1, 4, 8, 128, 64, 16, 32, 2048, 1024, 0 };
static struct { unsigned from, to, players, mask; } keys[256];
static unsigned key_lines, random_from;

/* Busy for a part of a millisecond, away for another, on any CPU */
static void *noise(void *arg)
{
	unsigned seed = (unsigned)(uintptr_t)arg;
	for (;;) {
		struct timespec a, b;
		long busy = rand_r(&seed) % 700000;
		clock_gettime(CLOCK_MONOTONIC, &a);
		do clock_gettime(CLOCK_MONOTONIC, &b);
		while ((b.tv_sec - a.tv_sec) * 1000000000L + b.tv_nsec - a.tv_nsec < busy);
		usleep((useconds_t)(rand_r(&seed) % 500));
	}
	return NULL;
}

static void schedule(const char *way)
{
	if (!strcmp(way, "onecpu")) {
		cpu_set_t one;
		CPU_ZERO(&one);
		CPU_SET(sched_getcpu(), &one);
		CHECK(!sched_setaffinity(0, sizeof one, &one));
	}
	if (!strcmp(way, "noise")) {
		pthread_t t;
		for (long i = 2 * sysconf(_SC_NPROCESSORS_ONLN); i > 0; i--) CHECK(!pthread_create(&t, NULL, noise, (void *)(uintptr_t)i));
	}
}

static void read_keys(const char *path)
{
	static const char *const names[] = { "B", "Y", "SELECT", "START", "UP", "DOWN", "LEFT", "RIGHT", "A", "X", "L", "R" };
	char line[128], name[16];
	FILE *f = fopen(path, "r");
	CHECK(f);
	while (fgets(line, sizeof line, f)) {
		unsigned from, to, players, id = 0;
		if (sscanf(line, "%u %15s", &from, name) == 2 && !strcmp(name, "random")) random_from = from;
		if (sscanf(line, "%u %u %u %15s", &from, &to, &players, name) != 4) continue;
		while (id < 12 && strcmp(name, names[id])) id++;
		CHECK(id < 12 && key_lines < 256);
		keys[key_lines].from = from;
		keys[key_lines].to = to;
		keys[key_lines].players = players;
		keys[key_lines++].mask = 1u << id;
	}
	fclose(f);
}

/* A, B, L, R and the directions, held for nine frames */
static unsigned played(unsigned player)
{
	unsigned mask = 0;
	for (unsigned i = 0; i < key_lines; i++)
		if (tick >= keys[i].from && tick < keys[i].to && keys[i].players >> player & 1) mask |= keys[i].mask;
	if (random_from && tick >= random_from) {
		uint32_t x = (tick / 9 * 2 + player + 1) * 2654435761u;
		for (int i = 0; i < 4; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; }
		mask |= x & 0xdf1;
	}
	return mask;
}

static bool environment(unsigned cmd, void *data)
{
	CHECK(cmd != RETRO_ENVIRONMENT_SHUTDOWN);
	return cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT && *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
}

static void poll_pad(void) { polls++; }

static unsigned key(unsigned player) { return (tick / HOLD + player) % 11; }

static int16_t button(unsigned port, unsigned device, unsigned index, unsigned id)
{
	CHECK(port < 2 && device == RETRO_DEVICE_JOYPAD && !index && id < 16);
	if (key_lines) return played(port) >> id & 1;
	/* Start the GB probe from one port only. It exchanges the serial
	 * clock every 32 transfers, without changing input or screen seats. */
	if (gb) return port == (unsigned)color && id == RETRO_DEVICE_ID_JOYPAD_START && tick >= 10 && tick < 40;
	return !!(masks[key(port)] & (1u << id));
}

static size_t audio(const int16_t *pcm, size_t n)
{
	CHECK(pcm && n <= 2048);
	samples += (unsigned)n;
	return n;
}

static void guest(const int16_t *pcm, size_t n)
{
	CHECK(pcm && n <= 2048);
	guest_samples += (unsigned)n;
}

static void video(const void *pixels, unsigned w, unsigned h, size_t pitch)
{
	unsigned sw, sh;
	size_t stride;
	const void *cur = retro_zypernet_screen(seat, &sw, &sh, &stride);
	const void *other = retro_zypernet_screen(1 - seat, NULL, NULL, NULL);
	CHECK(pixels && w == (gb ? 160u : 240u) && h == (gb ? 144u : 160u) && pitch == 2 * w);
	CHECK(cur == pixels && other != cur && sw == w && sh == h && stride == pitch && !other == match);
	if (other && !different && memcmp(cur, other, h * pitch)) different = true;
	memcpy(&pixel, pixels, 2);
	pictures++;
}

static uint32_t word32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t word(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t digest(const uint8_t *ram)
{
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < 2 * bytes; i++) h = (h ^ ram[i]) * 16777619u;
	return h;
}

int main(int argc, char **argv)
{
	static uint8_t rom[32 << 20];
	uint32_t sums[2][2] = {{0}};
	unsigned same = 0;
	CHECK(argc == 5 || argc == 6);
	seat = (unsigned)atoi(argv[2]);
	unsigned frames = (unsigned)atoi(argv[3]);
	CHECK(seat < 2 && frames >= 240);
	match = strcmp(argv[4], "both");
	heavy = strstr(argv[1], "heavy.gba") != NULL;
	if (argc == 6) read_keys(argv[5]);
	schedule(argv[4]);
	color = !strcmp(strrchr(argv[1], '.'), ".gbc");
	gb = color || !strcmp(strrchr(argv[1], '.'), ".gb");
	bytes = gb ? 0x8000 : 0x48000;
	FILE *f = fopen(argv[1], "rb");
	size_t size = f ? fread(rom, 1, sizeof rom, f) : 0;
	CHECK(size >= 0x4000 && fclose(f) == 0);
	struct retro_game_info game = { .path = argv[1], .data = rom, .size = size, .meta = !match ? NULL : seat ? "zypernet:2" : "zypernet:1" };
	retro_set_environment(environment);
	retro_set_input_poll(poll_pad);
	retro_set_input_state(button);
	retro_set_video_refresh(video);
	retro_set_audio_sample_batch(audio);
	retro_init();
	CHECK(!retro_load_game(&(struct retro_game_info){ .data = rom, .size = 1 }));
	CHECK(retro_load_game(&game));
	CHECK(!retro_serialize_size() && !retro_get_memory_size(RETRO_MEMORY_SAVE_RAM));
	CHECK(retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == 2 * bytes);
	CHECK(!retro_zypernet_screen(2, NULL, NULL, NULL));
	retro_zypernet_audio(guest);
	uint32_t cold = digest(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
	for (tick = 0; tick < frames; tick++) {
		if (!match && (tick == 60 || tick == 120)) {
			seat = 1 - seat;
			retro_zypernet_listen(seat);
		}
		retro_run();
		CHECK(pictures == tick + 1 && polls == tick + 1);
		if (tick % HOLD != HOLD - 1) continue;
		const uint8_t *ram = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
		unsigned expected[2] = { (1u << key(0)) & 1023, (1u << key(1)) & 1023 };
		for (unsigned i = 0; i < 2; i++) {
			const uint8_t *m = ram + bytes * i;
			if (key_lines) continue;
			if (heavy) {
				/* Nine transfers a picture once its memory is filled, and one sum
				 * on both boards */
				CHECK(tick < 20 || (uint16_t)(tick + 1 - word(m + 8)) <= 20);
				if (tick > 60) CHECK(word32(m + 0x1c) >= 9 * (tick - 20));
				if (i && word32(m + 0x1c) == word32(ram + 0x1c)) {
					CHECK(word32(m + 0x18) == word32(ram + 0x18));
					same++;
				}
				sums[i][1] = sums[i][0];
				sums[i][0] = word32(m + 0x18);
				CHECK(tick < 60 || sums[i][1] != sums[i][0]);
				continue;
			}
			if (gb) {
				/* tools/gblink-rom.py: BAD, internal and external OK. */
				CHECK(word(m + 0x10) == 0);
				if (tick >= 180) CHECK(word(m + 0xa) >= 16 && word(m + 0xe) >= 16);
				continue;
			}
			CHECK(word(m) == expected[i] && word(m + 6) == i);
			CHECK(word(m + 2) == expected[0] && word(m + 4) == expected[1]);
			CHECK((uint16_t)(tick + 1 - word(m + 8)) <= 1);
		}
		if (!gb && !heavy && !key_lines) CHECK((pixel & 0x10) == (seat << 4));
		printf("%u %08x\n", tick + 1, digest(ram));
	}
	CHECK((different || match) && (!heavy || same) && samples > frames * 1090 && samples < frames * 1100);
	CHECK(guest_samples > frames * 1090 && guest_samples < frames * 1100);
	retro_zypernet_audio(NULL);
	retro_unload_game();
	CHECK(!retro_zypernet_screen(0, NULL, NULL, NULL));
	CHECK(!retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM));
	CHECK(retro_load_game(&game));
	CHECK(cold == digest(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM)));
	retro_unload_game();
	retro_deinit();
	return 0;
}
